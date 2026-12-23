#include "MotionReferenceDialog.h"
#include "Import/MotionReference.h"
#include "MotionTrial.h"
#include "MotionJsonBridge.h"
#include "MotionModelStore.h"
#include "BaseMotionPrepare.h"
#include "mFramelessDialog.h"
#include "mFramelessMessageBox.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHeaderView>
#include <QJsonDocument>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QSaveFile>
#include <QSplitter>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QtConcurrent/QtConcurrentRun>
#include <algorithm>
#include <cmath>

namespace MxMotionExt::Migration {
namespace {
using Dialog=MechMainWindow::mFramelessDialog;
using Notice=MechMainWindow::mFramelessMessageBox;
using Run=MotionModelRecord::Run;

QString valueText(double x)
{
    return QString::number(x,'g',6);
}

class Lines final:public QWidget {
    const Comparison* data=nullptr;
    int row=-1;
    bool difference=false;
public:
    Lines() {setMinimumHeight(135);}
    void show(const Comparison& table,int index,bool delta)
    {
        data=&table;
        row=index;
        difference=delta;
        update();
    }
protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter pen(this);
        const auto ink=palette().text().color();
        pen.fillRect(rect(),palette().base());
        if (!data || row<0 || row>=data->signalsList.size() || data->seconds.size()<2) {
            pen.setPen(ink);
            pen.drawText(rect(),Qt::AlignCenter,QStringLiteral("请选择要查看的时程"));
            return;
        }
        const auto& s=data->signalsList[row];
        const auto& t=data->seconds;
        if (s.values.size()!=t.size() || t.last()<=t.first()) return;
        const bool overlay=s.status=="已对照" && s.reference.size()==t.size();
        const auto& fm=fontMetrics();
        const int h=fm.height();
        auto values=s.values;
        if (overlay && difference) {
            for (int i=0;i<values.size();++i) values[i]-=s.reference[i];
        }
        double lo=values.first(),hi=lo;
        auto bounds=[&](const QVector<double>& v){
            for (double x:v) {lo=std::min(lo,x);hi=std::max(hi,x);}
        };
        bounds(values);
        if (overlay && !difference) bounds(s.reference);
        const auto border=hi==lo?std::max(std::abs(hi)*.08,1.e-9):(hi-lo)*.06;
        lo-=border;hi+=border;
        if (!std::isfinite(hi-lo) || hi<=lo) return;
        const int margin=std::max({fm.horizontalAdvance(valueText(lo)),fm.horizontalAdvance(valueText(hi)),
                                   fm.horizontalAdvance(QStringLiteral("时间 (s)"))})+34;
        const QRectF area(margin,h+16,width()-margin-32,height()-h*2-35);
        if (area.width()<100 || area.height()<25) return;
        const auto local=QColor(26,103,180);
        const auto foreign=QColor(201,93,10);
        pen.setPen(ink);
        const auto heading=s.label+" ("+s.unit+")";
        pen.drawText(QRectF(10,4,width()-218,h+1),Qt::AlignLeft|Qt::AlignVCenter,
                     fm.elidedText(heading,Qt::ElideMiddle,width()-218));
        auto legend=[&](int x,QColor c,QString text,Qt::PenStyle style) {
            pen.setPen(QPen(c,2,style));pen.drawLine(x,4+h/2,x+26,4+h/2);
            pen.setPen(ink); pen.drawText(QRect(x+31,4,61,h+1),Qt::AlignVCenter,text);
        };
        if (overlay && difference) legend(width()-112,local,"差值",Qt::SolidLine);
        else {
            legend(width()-(overlay?185:91),local,s.original.isEmpty()?"复算":"按日志",Qt::SolidLine);
            if (overlay) legend(width()-91,foreign,"参考",Qt::DashLine);
        }
        const int count=area.height()<95.?2:4;
        for (int i=0;i<=count;++i) {
            const double y=area.bottom()-area.height()*i/count;
            pen.setPen(palette().midlight().color());
            pen.drawLine(QPointF(area.left(),y),QPointF(area.right(),y));
            pen.setPen(ink);
            pen.drawText(QRectF(0,y-h/2,area.left()-8,h+1),Qt::AlignVCenter|Qt::AlignRight,
                         QString::number(lo+(hi-lo)*i/count,'g',5));
        }
        for (int i=0;i<=4;++i) {
            const double x=area.left()+area.width()*i/4.;
            const auto text=QString::number(t.first()+(t.last()-t.first())*i/4.,'g',5);
            const int w=fm.horizontalAdvance(text);
            pen.drawText(QRectF(std::min(x-w*.5,width()-w-8.),area.bottom()+6,w+2,h+1),Qt::AlignCenter,text);
        }
        pen.drawText(QRectF(0,area.bottom()+6,area.left()-18,h+1),Qt::AlignLeft|Qt::AlignVCenter,"时间 (s)");
        pen.setRenderHint(QPainter::Antialiasing);
        auto draw=[&](const QVector<double>& v,QColor color,Qt::PenStyle style){
            QPainterPath path;
            auto append=[&](int i){
                const double x=area.left()+(t[i]-t.first())/(t.last()-t.first())*area.width();
                const double y=area.bottom()-(v[i]-lo)/(hi-lo)*area.height();
                if (!i) path.moveTo(x,y);else path.lineTo(x,y);
            };
            // 按区段先后绘制极值，不允许缩窄窗口后吞掉冲击峰。
            int step=std::max(1,int(v.size()/area.width()));
            for (int i=0;i<v.size();i+=step) {
                if (step==1) {append(i);continue;}
                const int end=std::min(i+step,v.size());
                int minIndex=i,maxIndex=i;
                for (int j=i;j<end;++j) {
                    if (v[j]<v[minIndex]) minIndex=j;
                    if (v[j]>v[maxIndex]) maxIndex=j;
                }
                if (i==0) append(0);
                append(std::min(minIndex,maxIndex));
                if (minIndex!=maxIndex) append(std::max(minIndex,maxIndex));
                if (end==v.size()) append(end-1);
            }
            pen.setPen(QPen(color,1.7,style));
            pen.drawPath(path);
        };
        draw(values,local,Qt::SolidLine);
        if (overlay && !difference) draw(s.reference,foreign,Qt::DashLine);
    }
};

class ComparisonDialog final:public Dialog {
    QVector<Run> available;
    QComboBox* jobs=new QComboBox;
    QComboBox* mode=new QComboBox;
    QPushButton* browse=new QPushButton("选择参考文件…");
    QPushButton* clear=new QPushButton("清除参考");
    QPushButton* release=new QPushButton("按日志核对反力");
    QString chosenLog;
    int previousRow=0;
    QLabel* notice=new QLabel;
    QTableWidget* table=new QTableWidget(0,6);
    Lines* plot=new Lines;
    QPushButton* save=nullptr;
    QPushButton* summary=nullptr;
    QFutureWatcher<Comparison> worker;
    Comparison data;
    void draw()
    {
        const auto row=table->currentRow();
        const auto enable=row>=0 && row<data.signalsList.size() && data.signalsList[row].status=="已对照";
        mode->setEnabled(enable);
        plot->show(data,row,mode->currentIndex()==1 && enable);
    }
    void busy(bool flag)
    {
        jobs->setEnabled(!flag);
        browse->setEnabled(!flag);
        clear->setEnabled(!flag && !data.referencePath.isEmpty());
        const bool reaction=std::any_of(data.signalsList.cbegin(),data.signalsList.cend(),
            [](const Signal& signal){return signal.hinge>=0 && signal.status=="已对照";});
        release->setEnabled(!flag && (!chosenLog.isEmpty() || (data.hasReference && reaction)));
        release->setText(chosenLog.isEmpty()?QStringLiteral("按日志核对反力"):QStringLiteral("恢复原始反力"));
        save->setEnabled(!flag && data.errors.isEmpty() && !data.signalsList.isEmpty());
        summary->setEnabled(!flag && data.hasReference);
    }
    void read(QString path,QString log={})
    {
        if (worker.isRunning() || jobs->currentIndex()<0) return;
        const auto run=available.at(jobs->currentIndex());
        if (data.referencePath!=path || path.isEmpty()) previousRow=0;
        else if (table->currentRow()>=0) previousRow=table->currentRow();
        chosenLog=log;
        data={};
        details->hide();
        table->setRowCount(0);
        draw();
        busy(true);
        notice->setText(QStringLiteral("正在核对通道和采样时刻…"));
        worker.setFuture(QtConcurrent::run([path,run,log]{
            try {return compareResults(run.input->document,*run.result,path,log);}
            catch (...) {Comparison out;out.errors << QStringLiteral("读取未完成，请检查格式和文件大小");return out;}
        }));
    }
    void populate()
    {
        data=worker.result();
        busy(false);
        if (!data.errors.isEmpty()) {
            notice->setText(data.errors.first());
            notice->setToolTip(data.errors.join("\n").toHtmlEscaped());
            draw();
            return;
        }
        table->setRowCount(data.signalsList.size());
        for (int i=0;i<table->rowCount();++i) {
            const auto& signal=data.signalsList[i];
            const bool paired=signal.status=="已对照";
            const QString unavailable=QStringLiteral("—");
            const QStringList items{signal.label,signal.unit,paired?valueText(signal.maxDeviation):unavailable,
                paired?valueText(signal.worstTime):unavailable,
                paired && signal.relativeRms>=0.?valueText(100.*signal.relativeRms)+" %":unavailable,
                !signal.original.isEmpty() && paired?QStringLiteral("按日志分配"):
                signal.status.isEmpty()?QStringLiteral("本地结果"):signal.status};
            for (int k=0;k<items.size();++k) {
                auto item=new QTableWidgetItem(items[k]);
                if (k==0) item->setToolTip((items[k]+(signal.frame=="load"?QStringLiteral("  ·  载荷坐标系"):QStringLiteral("  ·  全局坐标系"))).toHtmlEscaped());
                else if (k==4 && paired) item->setToolTip(QStringLiteral("均方根差 %1 %3\n参考均方根 %2 %3\n参考接近零时请核对绝对差")
                    .arg(valueText(signal.absoluteRms),valueText(signal.referenceRms),signal.unit).toHtmlEscaped());
                else item->setToolTip(items[k].toHtmlEscaped());
                if (k>1 && k<5) item->setTextAlignment(Qt::AlignRight|Qt::AlignVCenter);
                table->setItem(i,k,item);
            }
        }
        auto label=data.localStride>1
            ?QStringLiteral("对照 %1 帧　原始 %2 帧").arg(data.seconds.size()).arg(data.localFrames)
            :QStringLiteral("%1 帧　%2 个分量").arg(data.seconds.size()).arg(table->rowCount());
        save->setText(data.localStride>1?QStringLiteral("导出对照帧…"):QStringLiteral("导出时程…"));
        if (data.hasReference)
            label+=QStringLiteral("　已对照 %1 个　%2").arg(data.compared()).arg(QFileInfo(data.referencePath).fileName());
        if (!data.differences.isEmpty())
            label+=QStringLiteral("　%1 项说明").arg(data.differences.size());
        if (!data.releaseReport.isEmpty()) label+=QStringLiteral("　反力按 %1 分配").arg(QFileInfo(chosenLog).fileName());
        notice->setText(label);
        notice->setToolTip(data.differences.join("\n").toHtmlEscaped());
        details->setVisible(!data.differences.isEmpty());
        table->selectRow(std::clamp(previousRow,0,std::max(0,table->rowCount()-1)));
        draw();
    }
    QPushButton* details=new QPushButton("查看差异…");
    void exportFile(bool report)
    {
        const auto dest=QFileDialog::getSaveFileName(this,"导出结果",report?"结果差异.json":"结果时程.csv",
            report?"对照报告 (*.json)":"时程表 (*.csv)");
        if (dest.isEmpty()) return;
        QString error;
        if ((!data.referencePath.isEmpty() && QFileInfo(data.referencePath)==QFileInfo(dest)) ||
            (!chosenLog.isEmpty() && QFileInfo(chosenLog)==QFileInfo(dest)))
            error=QStringLiteral("不能覆盖参考结果，请使用新文件名");
        else if (report) {
            QSaveFile file(dest);
            const auto bytes=QJsonDocument(data.report()).toJson(QJsonDocument::Indented);
            if (!file.open(QIODevice::WriteOnly) || file.write(bytes)!=bytes.size() || !file.commit())
                error=file.errorString();
        } else if (!data.saveCsv(dest,error) && error.isEmpty()) error="文件写入失败";
        if (error.isEmpty()) notice->setText(QStringLiteral("已保存到 ")+QFileInfo(dest).fileName());
        else Notice::warning(this,"导出结果",error);
    }
public:
    ComparisonDialog(QWidget* parent,const QVector<Run>& runs,const QString& initial):
        Dialog(parent),available(runs)
    {
        setObjectName("mxMigrationResults");
        setWindowTitle("外部结果对照");
        setMinimumSize(675,490);
        resize(935,650);
        auto layout=new QVBoxLayout;
        layout->setContentsMargins(15,12,15,12);
        auto header=new QHBoxLayout;
        header->addWidget(new QLabel("求解方案"));
        for (const auto& run:runs) jobs->addItem(run.input->scenario.name.isEmpty()?
            run.input->document.entity("scenarios",run.result->scenarioId)["name"].toString():run.input->scenario.name);
        header->addWidget(jobs,1);
        header->addWidget(browse);
        release->setObjectName("mxComparisonRelease");
        release->setToolTip("按同名求解日志列出的旋转副停用方程核对反力。导出保留原始结果。");
        header->addWidget(release);
        header->addWidget(clear);
        layout->addLayout(header);
        auto splitter=new QSplitter(Qt::Vertical);
        splitter->setChildrenCollapsible(false);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->setSelectionMode(QAbstractItemView::SingleSelection);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setHorizontalScrollMode(QAbstractItemView::ScrollPerPixel);
        table->setWordWrap(false);
        table->setObjectName("mxComparisonTable");
        table->verticalHeader()->hide();
        table->verticalHeader()->setDefaultSectionSize(27);
        table->setHorizontalHeaderLabels({"通道（全局）","单位","最大绝对差","对应时间 (s)","归一化均方根","对照状态"});
        table->horizontalHeader()->setStretchLastSection(true);
        table->setColumnWidth(0,185);table->setColumnWidth(1,59);
        table->setColumnWidth(2,96);table->setColumnWidth(3,101);
        table->setColumnWidth(4,108);table->setColumnWidth(5,83);
        table->setVerticalScrollMode(QAbstractItemView::ScrollPerItem);
        splitter->addWidget(table);
        splitter->addWidget(plot);
        splitter->setSizes({245,245});
        layout->addWidget(splitter,1);
        auto footer=new QHBoxLayout;
        notice->setTextFormat(Qt::PlainText);
        notice->setWordWrap(true);
        notice->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
        notice->setObjectName("mxComparisonStatus");
        footer->addWidget(notice,1);
        details->hide();
        footer->addWidget(details);
        mode->addItems({"时程叠加","复算减参考"});
        mode->setObjectName("mxComparisonMode");
        footer->addWidget(mode);
        layout->addLayout(footer);
        auto* buttons=new QDialogButtonBox;
        save=buttons->addButton("导出时程…",QDialogButtonBox::ActionRole);
        save->setObjectName("mxComparisonExport");
        summary=buttons->addButton("导出对照报告…",QDialogButtonBox::ActionRole);
        summary->setObjectName("mxComparisonReport");
        auto done=buttons->addButton("关闭",QDialogButtonBox::RejectRole);
        done->setObjectName("mxComparisonClose");
        layout->addWidget(buttons);
        setExternalLayout(layout,true);
        connect(done,&QPushButton::clicked,this,&QDialog::reject);
        connect(save,&QPushButton::clicked,this,[this]{exportFile(false);});
        connect(summary,&QPushButton::clicked,this,[this]{exportFile(true);});
        connect(details,&QPushButton::clicked,this,[this]{
            Notice::warning(this,"对照范围",data.differences.mid(0,12).join("\n"));
        });
        connect(table,&QTableWidget::itemSelectionChanged,this,[this]{draw();});
        connect(table,&QTableWidget::currentCellChanged,this,[this]{draw();});
        connect(mode,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[this]{draw();});
        connect(jobs,QOverload<int>::of(&QComboBox::currentIndexChanged),this,[this]{read({});});
        connect(&worker,&QFutureWatcher<Comparison>::finished,this,[this]{populate();});
        connect(clear,&QPushButton::clicked,this,[this]{read({});});
        connect(release,&QPushButton::clicked,this,[this]{
            if (!chosenLog.isEmpty()) {read(data.referencePath);return;}
            if (!data.hasReference) return;
            const auto file=QFileInfo(data.referencePath);
            QString path=file.absolutePath()+"/"+file.completeBaseName()+".msg";
            if (!QFileInfo(path).isFile())
                path=QFileDialog::getOpenFileName(this,"选择同一工况的约束求解日志",file.absolutePath(),
                                                 "求解日志 (*.msg *.log *.txt)");
            if (!path.isEmpty()) read(data.referencePath,path);
        });
        connect(browse,&QPushButton::clicked,this,[this]{
            const auto path=QFileDialog::getOpenFileName(this,"选择参考时程",{},"结果文件 (*.req *.csv);;文本请求结果 (*.req);;时程表 (*.csv)");
            if (!path.isEmpty()) read(path);
        });
        read(initial);
    }
protected:
    void resizeEvent(QResizeEvent* event) override
    {
        Dialog::resizeEvent(event);
        table->setColumnWidth(0,std::clamp(width()-525,175,285));
        table->setColumnWidth(2,width()>760?122:96);
        table->setColumnWidth(4,width()>760?128:110);
        if (table->currentItem()) table->scrollToItem(table->currentItem());
    }
};
} // namespace

void showResultComparison(QWidget* parent,int scenarioId,const QString& reference)
{
    auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
    auto* md=vm?vm->getModelData():nullptr;
    if (!md) return;
    auto& rec=mxMotionRecord(md);
    syncRecordToDocument(md,rec);
    QVector<Run> runs;
    for (const auto& item:rec.solvedResults) {
        if (!item.second || (scenarioId>=0 && scenarioId!=item.first)) continue;
        const auto it=rec.solvedInputs.find(item.first);
        if (it==rec.solvedInputs.end() || !it->second) continue;
        if (trialSourceKey(it->second->document,item.first)!=trialSourceKey(rec.extDoc,item.first)) continue;
        if (it->second->document.root["modelMigration"].toObject().isEmpty()) continue;
        runs.append({item.second,it->second});
    }
    if (runs.isEmpty()) {
        Notice::warning(parent,"外部结果对照","请先导入外部模型并求解当前工况。普通测量曲线可从运动结果中导出。");
        return;
    }
    ComparisonDialog dialog(parent,runs,reference);
    dialog.exec();
}
} // namespace MxMotionExt::Migration
