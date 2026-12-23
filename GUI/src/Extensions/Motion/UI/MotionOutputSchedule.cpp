#include "MotionOutputSchedule.h"
#include "NativeOutputSchedule.h"
#include "NativePhysicalInput.h"
#include "mFramelessDialog.h"
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QVBoxLayout>

namespace MxMotionExt {
QString outputScheduleLabel(const QJsonObject& scenario)
{
    const int size=scenario.value("outputChanges").toArray().size()+1;
    QString text=size==1?QStringLiteral("等间隔"):QStringLiteral("%1 段").arg(size);
    if (scenario.contains("maxInternalStep"))
        text+=QStringLiteral(" · ≤ %1 s").arg(scenario.value("maxInternalStep").toDouble(),0,'g',5);
    return text+QStringLiteral("…");
}

bool editOutputSchedule(QWidget* owner,const QJsonObject& scenario,QJsonObject& patch)
{
    using namespace MotionOcc;
    MechMainWindow::mFramelessDialog dialog(owner);
    dialog.setObjectName("mxOutputSchedule");
    dialog.setWindowTitle("分段输出与积分步长");
    dialog.setMinimumSize(515,345);
    dialog.resize(638,407);
    const auto end=scenario.value("endTime").toDouble();
    const auto first=scenario.value("stepSize").toDouble();
    const auto dynamic=scenario.value("analysisType").toString("Dynamic").contains("Dynamic");
    const auto number=[](double value){return QString::number(value,'g',15);};
    auto* main=new QVBoxLayout;
    main->setContentsMargins(16,14,16,14);
    main->setSpacing(9);
    auto* tools=new QHBoxLayout;
    auto* split=new QPushButton("拆分此段");
    auto* merge=new QPushButton("合并到上一段");
    auto* reset=new QPushButton("恢复等间隔");
    split->setObjectName("mxAddInterval");
    merge->setObjectName("mxRemoveInterval");
    reset->setObjectName("mxResetIntervals");
    tools->addWidget(split);tools->addWidget(merge);tools->addStretch();tools->addWidget(reset);
    main->addLayout(tools);
    auto* table=new QTableWidget(0,4);
    table->setObjectName("mxOutputSegments");
    table->setHorizontalHeaderLabels({"起始时刻 (s)","终止时刻 (s)","输出间隔 (s)","输出区间数"});
    table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    table->verticalHeader()->setVisible(false);
    table->verticalHeader()->setDefaultSectionSize(qMax(30,table->fontMetrics().height()+12));
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setSelectionBehavior(QAbstractItemView::SelectItems);
    table->setEditTriggers(QAbstractItemView::DoubleClicked|QAbstractItemView::EditKeyPressed|QAbstractItemView::AnyKeyPressed);
    table->setAlternatingRowColors(true);
    main->addWidget(table,1);
    auto* note=new QLabel("首段间隔和总时长沿用求解方案。各段在全局时间上连续求解。");
    note->setWordWrap(true);
    main->addWidget(note);
    auto* line=new QHBoxLayout;
    auto* limit=new QCheckBox("限制动力学步长");
    limit->setChecked(scenario.contains("maxInternalStep"));
    limit->setObjectName("mxLimitDynamicsStep");
    auto* cap=new QLineEdit(number(scenario.value("maxInternalStep").toDouble(first)));
    cap->setObjectName("mxMaximumDynamicsStep");
    cap->setToolTip("限制每次积分的时间间隔。输入可带时间单位，例如 0.05 ms。");
    cap->setMaximumWidth(155);
    auto* unit=new QLabel("s");
    unit->setMinimumWidth(unit->fontMetrics().horizontalAdvance("= 9.123456e-123 s")+8);
    cap->setEnabled(limit->isChecked());
    const bool offerStep=dynamic && !scenario.contains("mnfMaxInternalStep");
    for (auto* w:QList<QWidget*>{limit,cap,unit}) {w->setVisible(offerStep);line->addWidget(w);}
    line->addStretch();
    main->addLayout(line);
    auto* feedback=new QLabel;
    feedback->setObjectName("mxOutputCheck");
    feedback->setWordWrap(true);
    feedback->setTextFormat(Qt::PlainText);
    feedback->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
    main->addWidget(feedback);
    auto* buttons=new QDialogButtonBox;
    auto* save=buttons->addButton("确定",QDialogButtonBox::AcceptRole);
    auto* cancel=buttons->addButton("取消",QDialogButtonBox::RejectRole);
    save->setObjectName("mxOutputApply");cancel->setObjectName("mxOutputCancel");
    main->addWidget(buttons);
    dialog.setExternalLayout(main,true);

    auto insert=[&](int row,double start,double step) {
        const QSignalBlocker guard(table);
        table->insertRow(row);
        for (int c=0;c<4;++c) {
            auto* cell=new QTableWidgetItem(c==0?number(start):c==2?number(step):QString{});
            cell->setTextAlignment(Qt::AlignVCenter|Qt::AlignRight);
            if ((c!=0 && c!=2) || row==0) {
                cell->setFlags(cell->flags() & ~Qt::ItemIsEditable);
                cell->setForeground(table->palette().color(QPalette::Disabled,QPalette::Text));
                cell->setToolTip(row==0 && c==2?"首段间隔在求解方案中设置":"由方案和分界时刻计算");
            } else cell->setToolTip("双击修改，支持带单位的时间，如 2 ms");
            table->setItem(row,c,cell);
        }
    };
    insert(0,0,first);
    for (const auto& value:scenario.value("outputChanges").toArray()) {
        const auto row=value.toObject();
        insert(table->rowCount(),row.value("time").toDouble(),row.value("stepSize").toDouble());
    }
    table->setCurrentCell(table->rowCount()>1?1:0,2);
    auto quantity=[](const QString& s) {
        double x=0.;
        QString error;
        return parsePhysicalValue(s,"s",x,error) && std::isfinite(x)?x:-1.;
    };
    const auto value=[&](int row,int col) {
        return row?quantity(table->item(row,col)->text()):col==0?0.:first;
    };
    const auto validate=[&]{
        const QSignalBlocker guard(table);
        QJsonArray changes;
        QString error;
        int total=0;
        const auto n=table->rowCount();
        for (int i=0;i<n;++i) {
            const double start=value(i,0),dt=value(i,2),stop=i+1<n?value(i+1,0):end;
            if (i) changes.append(QJsonObject{{"time",start},{"stepSize",dt}});
            if ((start<0. || dt<=0.) && error.isEmpty()) error=QStringLiteral("第 %1 段请输入有效的时间和正的输出间隔").arg(i+1);
            table->item(i,1)->setText(stop<0.?"—":number(stop));
            const double intervals=dt>0.?(stop-start)/dt:-1.;
            const bool valid=intervals>=1.-1.e-10 && intervals<1000001.;
            const int count=valid?std::max(1,int(std::ceil(intervals-1.e-10))):0;
            table->item(i,3)->setText(count?QString::number(count):QStringLiteral("—"));
            if (total<=1000000) total+=count;
        }
        auto trial=scenario;
        trial["outputChanges"]=changes;
        if (offerStep) {
            bool plain=false;
            cap->text().trimmed().toDouble(&plain);
            const double step=quantity(cap->text());
            unit->setText(plain?QStringLiteral("s"):step>0?QStringLiteral("= %1 s").arg(step,0,'g',7):QString());
            if (limit->isChecked()) trial["maxInternalStep"]=step;
            else trial.remove("maxInternalStep");
        }
        NativeOutputSchedule schedule;
        const bool ok=error.isEmpty() && schedule.read(trial,end,first,error,false);
        save->setEnabled(ok);
        split->setEnabled(ok && n<10000);
        merge->setEnabled(table->currentRow()>0);
        reset->setEnabled(n>1);
        if (ok) {
            patch=QJsonObject{{"outputChanges",changes.isEmpty()?QJsonValue(QJsonValue::Null):QJsonValue(changes)}};
            if (offerStep) patch["maxInternalStep"]=limit->isChecked()?trial.value("maxInternalStep"):QJsonValue(QJsonValue::Null);
        }
        feedback->setText(ok?QStringLiteral("共 %1 帧，含初始帧。分界时刻只输出一次。").arg(total+1):error);
        return ok;
    };
    QObject::connect(table,&QTableWidget::cellChanged,&dialog,validate);
    QObject::connect(table,&QTableWidget::currentCellChanged,&dialog,[&]{merge->setEnabled(table->currentRow()>0);});
    QObject::connect(limit,&QCheckBox::toggled,cap,&QLineEdit::setEnabled);
    QObject::connect(limit,&QCheckBox::toggled,&dialog,validate);
    QObject::connect(cap,&QLineEdit::textChanged,&dialog,validate);
    QObject::connect(split,&QPushButton::clicked,&dialog,[&]{
        if (!validate()) return;
        const int row=std::max(0,table->currentRow());
        const double start=value(row,0),dt=value(row,2);
        const double stop=row+1<table->rowCount()?value(row+1,0):end;
        if (stop-start<=dt+1.e-12) {feedback->setText("本段仅有一个输出区间，请先减小间隔。");return;}
        const double time=start+std::max(1.,std::floor((stop-start)/dt*.5))*dt;
        insert(row+1,time,std::min(dt,stop-time));
        table->setCurrentCell(row+1,0);
        validate();
    });
    QObject::connect(merge,&QPushButton::clicked,&dialog,[&]{
        const int row=table->currentRow();
        if (row<=0) return;
        {const QSignalBlocker guard(table);table->removeRow(row);}
        table->setCurrentCell(row-1,2);
        validate();
    });
    QObject::connect(reset,&QPushButton::clicked,&dialog,[&]{
        {const QSignalBlocker guard(table);table->setRowCount(1);}
        table->setCurrentCell(0,2);validate();
    });
    QObject::connect(buttons,&QDialogButtonBox::accepted,&dialog,[&]{if (validate()) dialog.accept();});
    QObject::connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    validate();
    return dialog.exec()==QDialog::Accepted;
}
} // namespace MxMotionExt
