#pragma once
#pragma execution_character_set("utf-8")
#include "MotionCurveTable.h"
#include "MotionCableControls.h"
#include "NativeWinchCurve.h"
#include <QApplication>
#include <QJsonObject>
#include <QFile>
#include <QCheckBox>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>
#include <QClipboard>
#include <QFileDialog>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLocale>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QToolTip>
#include <QVBoxLayout>
#include <functional>

namespace MxMotionExt {

// 等布局完成再调整参数栏，只滚动显示新展开的一组，不抢占表格的焦点和滚轮。
inline void revealCableGroup(QWidget* group, bool fitTable=true) {
    if (!group || !group->isVisible()) return;
    QTimer::singleShot(0,group,[group,fitTable] {
        if (!group->isVisible()) return;
        for (auto* p=group->parentWidget();p;p=p->parentWidget()) {
            auto* area=qobject_cast<QScrollArea*>(p);
            if (!area || !area->widget() || !area->widget()->isAncestorOf(group)) continue;
            const int top=group->mapTo(area->viewport(),QPoint(0,0)).y();
            const int limit=area->viewport()->height()-4;
            auto* table=group->findChild<QTableWidget*>("native_winchPayout");
            if (!table) table=group->findChild<QTableWidget*>("native_endWinchPayout");
            const bool payout=table && table->isVisible();
            if (payout && fitTable) {
                // 依参数栏实际高度为插值和极值留位。缩小表格时保留当前行，不改数据。
                const int h=qMax(24,table->fontMetrics().height()+6);
                table->verticalHeader()->setMinimumSectionSize(h);
                table->verticalHeader()->setDefaultSectionSize(h);
                const int head=table->horizontalHeader()->height()+2*table->frameWidth()+2;
                const int space=limit-4-(group->height()-table->height());
                const int rows=qBound(2,(space-head)/h,5);
                const int height=head+rows*h;
                if (height!=table->height()) {
                    table->setFixedHeight(height);
                    table->updateGeometry();
                    group->updateGeometry();
                    if (table->currentIndex().isValid())table->scrollTo(table->currentIndex());
                    revealCableGroup(group,false);
                    return;
                }
            }
            int offset=top<4 || group->height()+4>limit ?
                top-4 : std::max(0,top+group->height()-limit);
            if (payout && group->height()+4>limit) {
                const int begin=table->mapTo(area->viewport(),QPoint(0,0)).y();
                offset=qMin(begin-2,top+group->height()-limit);
            }
            if (auto* bar=area->verticalScrollBar()) bar->setValue(bar->value()+offset);
            break;
        }
    });
}


// 表内增删、逐格输入和整批替换都先校验再提交，关闭收放只停用时间表。
class MotionWinchTable final : public QWidget {
public:
    using Change=std::function<void(bool,const QJsonArray&)>;
    MotionWinchTable(QWidget* parent,const QJsonObject& row,Change callback,std::function<QString()> law,const QString& prefix)
        : QWidget(parent),saved(row.value(prefix+"Payout").toArray()),changed(std::move(callback)),interpolation(std::move(law)) {
        setMinimumWidth(0);
        setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        auto* box=new QVBoxLayout(this);
        box->setContentsMargins(0,0,0,0);
        box->setSpacing(4);
        enabled=new QCheckBox(prefix=="winch"?QStringLiteral("首端按时间收放"):QStringLiteral("末端按时间收放"),this);
        enabled->setObjectName("native_"+prefix+"PayoutEnabled");
        enabled->setToolTip(QStringLiteral("按全局时间改变初始自由长度。正值放绳，负值收绳。取消后保留表格并按定长计算。"));
        enabled->setChecked(row.value(prefix+"PayoutEnabled").toBool(!saved.isEmpty()));
        box->addWidget(enabled);
        editor=new QWidget(this);
        auto* body=new QVBoxLayout(editor);
        body->setContentsMargins(0,0,0,0);
        body->setSpacing(4);
        table=new QTableWidget(0,2,editor);
        table->setObjectName("native_"+prefix+"Payout");
        table->setSelectionMode(QAbstractItemView::SingleSelection);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        table->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        table->setMinimumWidth(0);
        setCurveHeaders(table,"时间 / s","放绳量 / mm");
        table->setToolTip(QStringLiteral("每行填写累计放绳量。首行固定为零，末行以后保持。可粘贴时间和长度两列数据。"));
        table->horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
        const int h=std::max(24,table->fontMetrics().height()+8);
        table->verticalHeader()->setDefaultSectionSize(h);
        table->verticalHeader()->setVisible(false);
        table->setFixedHeight(h*5+table->horizontalHeader()->sizeHint().height()+4);
        table->installEventFilter(this);
        body->addWidget(table);
        auto* tools=new QHBoxLayout;
        tools->setSpacing(4);
        tools->setContentsMargins(0,0,0,0);
        const auto button=[&](const QString& key,const QString& label,const QString& hint) {
            auto* b=new QPushButton(label,editor);
            b->setObjectName("native_"+prefix+key);
            b->setToolTip(hint);
            styleCableRowAction(b);
            tools->addWidget(b,1);
            return b;
        };
        add=button("Insert","插入","在所选时刻后增加一行。末行以后沿用上一个时间间隔。");
        remove=button("Remove","删除","删除当前行，首行不可删除。");
        auto* open=button("Import","导入","从两列数据文件读取时间和放绳量。检查单位后替换整表。");
        auto* save=button("Export","导出","将时间和累计放绳量导出为带单位的表格。");
        body->addLayout(tools);
        box->addWidget(editor);
        editor->setVisible(enabled->isChecked());
        populate(0);
        connect(enabled,&QCheckBox::toggled,this,[this](bool on){
            if (on && saved.isEmpty()) {
                saved=QJsonArray{QJsonArray{0.,0.},QJsonArray{1.,0.}};
                populate(1);
            }
            editor->setVisible(on);
            updateGeometry();
            changed(on,saved);
        });
        connect(table,&QTableWidget::currentCellChanged,this,[this](int,int,int,int){buttons();});
        connect(table,&QTableWidget::cellChanged,this,[this](int i,int col){
            QString error;
            auto* cell=table->item(i,col);
            if (!cell || i<0 || i>=saved.size()) return;
            double number=0.;
            if (!curveCellValue(cell->text(),col?"mm":"s",number))
                error=col?QStringLiteral("请输入长度，例如 -2 mm。"):QStringLiteral("请输入时间，例如 0.15 s。");
            QJsonArray next=saved;
            auto pair=next.at(i).toArray();
            if (pair.size()!=2) return;
            if (error.isEmpty()) {
                pair[col]=number;
                next[i]=pair;
                error=MotionOcc::NativeWinchCurve{}.read(next,interpolation());
            }
            const bool commit=error.isEmpty() && next!=saved;
            if (commit) saved=next;
            {
                const QSignalBlocker guard(table);
                const auto text=shown(saved.at(i).toArray().at(col).toDouble());
                cell->setText(text);
                cell->setToolTip(text+(col?" mm":" s"));
            }
            if (!error.isEmpty()) showError(error);
            if (commit) changed(true,saved);
        });
        connect(add,&QPushButton::clicked,this,[this] {
            const int i=table->currentRow()<0?saved.size()-1:table->currentRow();
            if (saved.size()<2 || saved.size()>=32768 || i>=saved.size()) return;
            const double t=saved.at(i).toArray().at(0).toDouble();
            const double x=i+1<saved.size()?t+.5*(saved.at(i+1).toArray().at(0).toDouble()-t)
                                           :t+(t-saved.at(i-1).toArray().at(0).toDouble());
            MotionOcc::NativeWinchCurve curve;
            // 由面板读取当前插值，切换插值后插入的点应落在新曲线上。
            const auto error=curve.read(saved,interpolation());
            if (!error.isEmpty()) {showError(error);return;}
            auto next=saved;
            next.insert(i+1,QJsonArray{x,curve.at(x).payoutMm});
            replace(next,i+1);
        });
        connect(remove,&QPushButton::clicked,this,[this] {
            const int i=table->currentRow();
            if (i<1 || i>=saved.size() || saved.size()<=2) return;
            auto next=saved;next.removeAt(i);
            replace(next,std::min(i,int(next.size())-1));
        });
        connect(open,&QPushButton::clicked,this,[this] {
            const auto path=QFileDialog::getOpenFileName(this,"导入收放曲线",{}, "数据表 (*.csv *.txt *.tsv)");
            if (path.isEmpty()) return;
            QFile f(path);
            if (!f.open(QIODevice::ReadOnly)) {showError(f.errorString());return;}
            if (f.size()>4*1024*1024) {showError("文件超过 4 MB。请减少采样点后导入。");return;}
            importText(QString::fromUtf8(f.readAll()),true);
        });
        connect(save,&QPushButton::clicked,this,[this] {
            auto path=QFileDialog::getSaveFileName(this,"导出收放曲线","收放曲线.csv","CSV (*.csv)");
            if (path.isEmpty()) return;
            if (!path.endsWith(".csv",Qt::CaseInsensitive)) path+=".csv";
            QString issue;
            if (!saveCurveText(table,path,issue)) showError(issue);
        });
    }

protected:
    bool eventFilter(QObject* o,QEvent* e) override {
        if (o==table && (e->type()==QEvent::ShortcutOverride || e->type()==QEvent::KeyPress)) {
            auto* key=static_cast<QKeyEvent*>(e);
            const bool editRow=(key->key()==Qt::Key_Delete || key->key()==Qt::Key_Insert)
                && !(key->modifiers() & ~Qt::KeypadModifier);
            if (key->matches(QKeySequence::Paste) || editRow) {
                e->accept();
                if (e->type()==QEvent::KeyPress && !key->isAutoRepeat()) {
                    if (key->matches(QKeySequence::Paste)) importText(QApplication::clipboard()->text(),false);
                    else if (key->key()==Qt::Key_Delete) remove->click();
                    else add->click();
                }
                return true;
            }
        }
        return QWidget::eventFilter(o,e);
    }

private:
    QJsonArray saved;
    Change changed;
    std::function<QString()> interpolation;
    QCheckBox* enabled=nullptr;
    QTableWidget* table=nullptr;
    QPushButton *add=nullptr,*remove=nullptr;
    QWidget* editor=nullptr;
    QString shown(double value) const {return QString::number(value,'g',QLocale::FloatingPointShortest);}
    void showError(const QString& error) {
        if (!error.isEmpty()) QToolTip::showText(table->mapToGlobal(table->rect().center()),error,table);
    }
    void buttons() {
        remove->setEnabled(saved.size()>2 && table->currentRow()>0);
        add->setEnabled(saved.size()>=2 && saved.size()<32768);
    }
    void populate(int select) {
        const QSignalBlocker guard(table);
        table->setRowCount(0);
        table->setRowCount(saved.size());
        for (int i=0;i<saved.size();++i) for(int c=0;c<2;++c) {
            const auto text=shown(saved.at(i).toArray().at(c).toDouble());
            auto* item=new QTableWidgetItem(text);
            item->setTextAlignment(Qt::AlignRight|Qt::AlignVCenter);
            item->setToolTip(i?text+(c?" mm":" s"):QStringLiteral("起点固定为 0 s、0 mm。"));
            if (!i) item->setFlags(item->flags() & ~Qt::ItemIsEditable);
            table->setItem(i,c,item);
        }
        if (select>=0 && select<saved.size()) table->setCurrentCell(select,1);
        buttons();
    }
    void replace(const QJsonArray& next,int select) {
        const auto issue=MotionOcc::NativeWinchCurve{}.read(next,interpolation());
        if (!issue.isEmpty()) {populate(table->currentRow()); showError(issue); return;}
        const bool commit=saved!=next;
        saved=next;
        populate(select);
        if (commit) changed(true,saved);
    }
    void importText(const QString& text,bool all) {
        const int row=all?0:std::max(0,table->currentRow());
        QString issue;
        if (!importCurveText(table,text,all,issue)) {showError(issue);return;}
        QVector<double> time,payout;
        if (!readCurveCells(table,time,payout,issue)) {populate(row);showError(issue);return;}
        QJsonArray next;
        for (int i=0;i<time.size();++i) next.append(QJsonArray{time[i],payout[i]});
        replace(next,row);
    }
};
} // namespace MxMotionExt
