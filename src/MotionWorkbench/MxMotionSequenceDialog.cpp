#include "MxMotionPanelHelpers.h"
#include "NativeActionSequence.h"
#include "MotionResultIdentity.h"
#include "NativePhysicalInput.h"
#include "mFramelessDialog.h"
#include <QCheckBox>
#include <QScopedValueRollback>
#include <QMenu>
#include <QFileDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QMouseEvent>
#include <QPushButton>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTabWidget>
#include <QTabBar>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <algorithm>
#include <cmath>
#include <optional>

namespace MxMotionUi {
namespace {
using namespace MotionOcc;
using namespace Detail;
using MxFunctions::mCalcLineEdit;
using MxFunctions::UiMetrics;
using Bridge=MxMotionCore::MxNextMotionBridge;
QString shortValue(double x) {return QString::number(x,'g',8);}
QString driveUnit(const NativeMotionDocument& doc,int drive) {
    return doc.entity("drives",drive).value("motionType")=="Rotation" ? "°":"mm";
}
QString caption(const QJsonObject& row) {
    return row.value("name").toString(QString("#%1").arg(row.value("id").toInt()));
}
const QList<QPair<QString,QString>> triggers{{"Time","指定时间"},{"After","前序完成"},{"AtLeast","测量 ≥ 阈值"},
                                            {"AtMost","测量 ≤ 阈值"},{"Formula","函数 ≥ 阈值"}};

class ActionTimeline final : public QWidget {
public:
    ActionTimeline() {setObjectName("mxActionTimeline");setMouseTracking(true);setMinimumHeight(112);}
    QJsonArray actions,events;
    double endTime=1;
    int selected=-1;
    std::function<void(int)> select;
    std::function<void(int,double)> move;
    struct History {
        double began=-1,ended=-1,timeout=-1;
        QString reason;
    };
    QMap<int,History> history;
    int stride() const {return qMax(30,fontMetrics().height()+8);}
    int leftEdge() const {return qMax(124,fontMetrics().horizontalAdvance("主支柱折转角度")+25);}
    int rightEdge() const {
        const int reserve=events.isEmpty()?24:qMax(152,fontMetrics().horizontalAdvance("123.456 → 123.456")+23);
        return qMax(leftEdge()+1,width()-reserve);
    }
    void reset() {
        history.clear();
        for(const auto& v:events) {
            const auto e=v.toObject();
            const int id=e.value("actionId").toInt(-1);
            const auto event=e.value("event").toString();
            const double at=e.value("time").toDouble(-1.);
            if(id<0 || !(at>=0.)) continue;
            auto& h=history[id];
            if(event=="启动") h.began=at;
            else if(event=="完成") h.ended=at;
            else if(event.endsWith("超时") || event.endsWith("冲突") || event=="条件无效" || event=="机构锁止")
                {h.timeout=at;h.reason=event;}
        }
        setMinimumHeight(std::max(116,49+actions.size()*stride()));
        setMinimumWidth(leftEdge()+(events.isEmpty()?24:152)+200);
        update();
    }
protected:
    void paintEvent(QPaintEvent*) override {
        QPainter p(this);
        p.fillRect(rect(),palette().base());
        const auto fg=palette().color(QPalette::Text);
        const auto accent=QColor(30,102,186);
        const auto grid=palette().color(QPalette::Midlight);
        const auto actual=QColor(0,137,103);
        const int left=leftEdge(),right=rightEdge();
        auto x=[&](double t){return left+qRound(std::clamp(t/std::max(.000001,endTime),0.,1.)*(right-left));};
        p.setPen(fg);
        p.drawText(QRect(8,3,left-42,20),Qt::AlignVCenter,"动作 / s");
        for(int i=0;i<=4;++i) {
            const double t=endTime*i/4.;
            p.setPen(fg);p.drawText(QRect(x(t)-25,3,50,20),Qt::AlignCenter,shortValue(t));
            p.setPen(grid);p.drawLine(x(t),24,x(t),height()-23);
        }
        if(!events.isEmpty()){
            p.setPen(fg);p.drawText(QRect(right+20,3,width()-right-28,20),Qt::AlignVCenter|Qt::AlignRight,"上次起止 / s");
        }
        if(actions.isEmpty()) {
            p.setPen(fg);p.drawText(rect(),Qt::AlignCenter,"添加动作以查看时间轴");return;
        }
        const int n=actions.size();
        const auto finish=actionPreviewEndTimes(actions);
        for(int i=0;i<n;++i) {
            const auto a=actions[i].toObject();
            const int id=a.value("id").toInt(),y=26+stride()*i;
            const auto h=history.value(id);
            if(i==selected) p.fillRect(QRect(0,y-1,width(),stride()-1),QColor(64,136,225,20));
            const auto status=QRect(right+8,y,width()-right-16,stride()-3);
            const auto writeStatus=[&](const QString& s) {
                p.drawText(status,Qt::AlignRight|Qt::AlignVCenter,fontMetrics().elidedText(s,Qt::ElideRight,status.width()));
            };
            p.setPen(fg);
            p.drawText(QRect(8,y,left-16,stride()-3),Qt::AlignVCenter,fontMetrics().elidedText(caption(a),Qt::ElideRight,left-16));
            if(!a.value("enabled").toBool(true)) {p.drawText(left+6,y+17,"已停用");continue;}
            if(finish.contains(id)) {
                const double start=finish[id]-a.value("duration").toDouble()-
                    (a.value("finishMode")=="Reached"?a.value("settleTime").toDouble():0.);
                p.fillRect(x(start),y+4,std::max(1,x(start+a.value("duration").toDouble())-x(start)),8,accent);
            } else {
                p.setPen(QPen(grid,1,Qt::DashLine));p.drawLine(left,y+8,right,y+8);
                if(h.began<0 && h.timeout<0) {
                    p.setPen(fg);
                    const bool needsMeasure=a.value("trigger")!="Time" && a.value("trigger")!="After";
                    p.drawText(QRect(left+5,y,right-left-10,stride()-3),Qt::AlignVCenter,
                        events.isEmpty()?(needsMeasure?QString("条件触发"):QString("取决于前序")):QString("未启动"));
                }
            }
            if(h.began>=0) {
                const auto last=h.ended>=0?h.ended:(h.timeout>=0?h.timeout:effectiveEnd);
                p.fillRect(x(h.began),y+16,std::max(2,x(last)-x(h.began)),7,actual);
                p.setPen(fg);
                if(h.timeout<0) writeStatus(shortValue(h.began)+" → "+(h.ended>=0?shortValue(h.ended):QString("未完成")));
            }
            if(h.timeout>=0) {
                p.setPen(QPen(QColor(184,51,35),2));
                p.drawLine(x(h.timeout),y,x(h.timeout),y+stride()-5);
                writeStatus(shortValue(h.timeout)+"  "+(h.reason=="超时"?(h.began<0?"启动超时":"到位超时"):h.reason));
            }
        }
        p.fillRect(9,height()-15,14,6,accent);p.setPen(fg);p.drawText(30,height()-7,"计划");
        p.fillRect(92,height()-15,14,6,actual);p.drawText(113,height()-7,"实际");
        p.drawText(QRect(170,height()-23,width()-182,22),Qt::AlignVCenter|Qt::AlignRight,"拖动定时动作条可调整起点");
    }
    void mousePressEvent(QMouseEvent* e) override {
        const int index=(e->y()-26)/stride();
        if(index<0 || index>=actions.size() || e->y()<26 || e->button()!=Qt::LeftButton) return;
        if(select) select(index);
        const auto a=actions[index].toObject();
        if(a.value("enabled").toBool(true) && a.value("trigger")=="Time" && actionPredecessors(a).isEmpty() &&
                e->x()>=leftEdge() && e->x()<=rightEdge()) {
            const auto x=[&](double t){return leftEdge()+t/std::max(.000001,endTime)*(rightEdge()-leftEdge());};
            const double t=a.value("start").toDouble();
            if(e->x()>=x(t)-3 && e->x()<=x(t+a.value("duration").toDouble())+3) {
                drag=index;offset=e->x()-x(t);setCursor(Qt::ClosedHandCursor);
            }
        }
    }
    void mouseMoveEvent(QMouseEvent* e) override {
        if(drag>=0 && move && rightEdge()>leftEdge())
            move(drag,std::clamp((e->x()-offset-leftEdge())*endTime/(rightEdge()-leftEdge()),0.,endTime));
    }
    void mouseReleaseEvent(QMouseEvent*) override {drag=-1;unsetCursor();}
private:
    int drag=-1;
    double offset=0;
public:
    double effectiveEnd=0;
};

class SequenceDialog final : public MechMainWindow::mFramelessDialog {
public:
    SequenceDialog(MxMotionWorkbench* owner,int proposedId):mFramelessDialog(owner->hostBindings().mainWindow),
        wb(owner),doc(owner->motionDocument()) {
        setObjectName("mxSequenceDialog");
        setWindowTitle("动作时序");
        resize(1110,706);
        auto* root=new QVBoxLayout;
        const int pad=UiMetrics::windowInset();
        root->setContentsMargins(pad,pad,pad,pad); root->setSpacing(UiMetrics::rowGap());
        auto* header=new QHBoxLayout;
        scenarios=new QComboBox;
        scenarios->setObjectName("mxSequenceScenario");
        for(const auto& v:doc.collection("scenarios")) {
            auto sc=v.toObject();
            scenarios->addItem(caption(sc),sc.value("id").toInt());
        }
        scenarios->setCurrentIndex(std::max(0,scenarios->findData(proposedId)));
        enabled=new QCheckBox("启用时序");enabled->setObjectName("mxEnableSequence");
        header->addWidget(new QLabel("求解方案"));header->addWidget(scenarios,1);header->addWidget(enabled);
        header->addSpacing(16);header->addWidget(new QLabel("条件采样上限"));
        sample=makeCalcEdit(0,"s",true);sample->setObjectName("mxActionSample");sample->setToolTip("填 0 跟随方案步长。正值从允许判定时刻起补采条件，同时保留常规输出帧。短于采样间隔的触发信号可能漏检。");
        sample->setMaximumWidth(96);header->addWidget(sample);
        root->addLayout(header);
        auto* splitter=new QSplitter;
        splitter->setChildrenCollapsible(false);root->addWidget(splitter,1);
        auto* listPane=new QWidget;
        splitter->addWidget(listPane);
        auto* listBox=new QVBoxLayout(listPane);
        listBox->setContentsMargins(0,0,6,0);
        auto* tools=new QHBoxLayout;
        auto* add=new QPushButton("添加动作");
        add->setObjectName("mxAddAction");
        auto* duplicate=new QPushButton("复制");
        auto* remove=new QPushButton("移除");
        auto* up=new QPushButton("上移");
        auto* down=new QPushButton("下移");
        for(auto* button:{add,duplicate,remove,up,down}) tools->addWidget(button);
        tools->addStretch();listBox->addLayout(tools);
        table=new QTableWidget(0,5);
        table->setObjectName("mxActionTable");
        table->setToolTip("动作按前序关系和触发条件执行。调整行序只改变列表顺序。");
        table->setHorizontalHeaderLabels({"动作","驱动","触发条件","目标","时长 / s"});
        table->setSelectionBehavior(QTableWidget::SelectRows);table->setSelectionMode(QTableWidget::SingleSelection);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->verticalHeader()->setDefaultSectionSize(UiMetrics::controlHeight()+2);
        table->setAlternatingRowColors(true);
        table->horizontalHeader()->setSectionResizeMode(0,QHeaderView::Stretch);
        table->horizontalHeader()->setSectionResizeMode(1,QHeaderView::Stretch);
        table->setColumnWidth(2,125);table->setColumnWidth(3,101);table->setColumnWidth(4,80);
        listBox->addWidget(table,1);
        auto* pages=new QTabWidget;
        auto* canvas=new QScrollArea;canvas->setWidgetResizable(true);
        timeline=new ActionTimeline;canvas->setWidget(timeline);
        pages->addTab(canvas,"动作时间轴");
        eventList=new QTreeWidget;
        eventList->setObjectName("mxActionEvents");
        eventList->setHeaderLabels({"全局 / s","动作","事件","实测值","目标","局部 / s"});
        eventList->setColumnWidth(0,81);eventList->setColumnWidth(2,70);eventList->setColumnWidth(3,108);
        eventList->setColumnWidth(4,85);eventList->setColumnWidth(5,80);
        eventList->header()->setStretchLastSection(false);
        eventList->setRootIsDecorated(false);eventList->setAlternatingRowColors(true);
        eventList->header()->setSectionResizeMode(1,QHeaderView::Stretch);
        pages->addTab(eventList,"实际记录");
        auto* exportEvents=new QPushButton("导出事件…");
        exportEvents->setObjectName("mxSequenceExportEvents");
        pages->setCornerWidget(exportEvents);
        connect(exportEvents,&QPushButton::clicked,this,[this] {
            if(timeline->events.isEmpty()) {message("当前方案还没有动作记录，请先求解。");return;}
            const auto path=QFileDialog::getSaveFileName(this,"导出上次求解的事件","动作时序.csv","CSV 文件 (*.csv)");
            if(path.isEmpty()) return;
            QString error;
            if(!exportActionEvents(timeline->events,path,error)) {message(error);return;}
            message("已导出 "+path,false);
        });
        listBox->addWidget(pages,1);
        auto* properties=new QScrollArea;
        properties->setFrameShape(QFrame::NoFrame);properties->setWidgetResizable(true);
        properties->setMinimumWidth(326);splitter->addWidget(properties);
        fields=new QWidget;properties->setWidget(fields);
        form=new QFormLayout(fields);
        form->setContentsMargins(6,0,6,0);form->setSpacing(UiMetrics::rowGap());form->setVerticalSpacing(1);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        active=new QCheckBox("启用本动作");
        drive=new QComboBox;drive->setObjectName("mxActionDrive");
        for(const auto& item:doc.collection("drives")) {
            const auto d=item.toObject();
            if(d.value("enabled").toBool(true) && d.value("controlMode").toString("Position")=="Position")
                drive->addItem(caption(d)+"   ("+nativeDriveCommandUnit(d)+")",d.value("id").toInt());
        }
        form->addRow(active);form->addRow("驱动",drive);
        trigger=new QComboBox;trigger->setObjectName("mxActionTrigger");
        for(const auto& t:triggers) trigger->addItem(t.second,t.first);
        predecessors=new QToolButton;
        predecessors->setObjectName("mxActionAfter");
        predecessors->setPopupMode(QToolButton::InstantPopup);
        predecessors->setToolButtonStyle(Qt::ToolButtonTextOnly);
        predecessors->setSizePolicy(QSizePolicy::Expanding,QSizePolicy::Fixed);
        predecessors->setMinimumHeight(UiMetrics::controlHeight());
        conditionsMenu=new QMenu(predecessors);predecessors->setMenu(conditionsMenu);
        connect(conditionsMenu,&QMenu::triggered,this,[this](QAction*){edited();});
        join=new QComboBox;join->setObjectName("mxActionJoin");join->addItems({"全部完成","任一完成"});
        clockBase=new QComboBox;clockBase->setObjectName("mxActionTimeBase");
        clockBase->addItems({"局部 · 从前序就绪计时","全局 · 方案绝对时刻"});
        clockBase->setToolTip("局部延时从前序就绪起算。全局时刻是允许启动的最早时刻，仍需等待前序。");
        start=makeCalcEdit(0,"s",true);start->setObjectName("mxActionStart");
        measure=new QComboBox;measure->setObjectName("mxActionMeasure");
        for(const auto& item:doc.collection("sensors")) {
            const auto s=item.toObject();
            if(s.value("enabled").toBool(true)) measure->addItem(QString("S%1 · %2").arg(s.value("id").toInt()).arg(caption(s)),s.value("id").toInt());
        }
        form->addRow("触发方式",trigger);form->addRow("前置动作",predecessors);
        form->addRow("组合条件",join);form->addRow("时间基准",clockBase);
        startLabel=new QLabel("启动时刻");form->addRow(startLabel,start);
        form->addRow("测量",measure);
        part=new QComboBox;part->setObjectName("mxActionComponent");
        part->addItem("测量默认分量","");part->addItem("X","X");part->addItem("Y","Y");part->addItem("Z","Z");part->addItem("模值","Magnitude");
        form->addRow("分量",part);
        conditionUnit=new QComboBox;conditionUnit->setObjectName("mxActionConditionUnit");conditionUnit->addItems({"mm","°","mm/s","°/s","N","N·mm","MPa","s","1"});
        conditionUnit->setEditable(true);
        conditionBox=new QWidget;
        auto* conditionLayout=new QHBoxLayout(conditionBox);conditionLayout->setContentsMargins(0,0,0,0);
        condition=new QLineEdit;condition->setMaxLength(4*1024*1024);condition->setObjectName("mxActionFormula");
        auto* editCondition=new QToolButton;editCondition->setText("…");editCondition->setToolTip("插入模型变量并试算条件");
        conditionLayout->addWidget(condition,1);conditionLayout->addWidget(editCondition);
        form->addRow("函数单位",conditionUnit);form->addRow("条件函数",conditionBox);
        threshold=makeCalcEdit(0,"mm");threshold->setObjectName("mxActionThreshold");
        wait=makeCalcEdit(1,"s",true);wait->setObjectName("mxActionTimeout");
        dwell=makeCalcEdit(0,"s",true);hysteresis=makeCalcEdit(0,"mm",true);
        crossing=new QCheckBox("必须从另一侧跨越阈值");
        form->addRow("阈值",threshold);form->addRow("等待上限",wait);
        form->addRow("持续时间",dwell);form->addRow("回差",hysteresis);form->addRow(crossing);
        relative=new QComboBox;relative->addItems({"增量","绝对终值"});
        target=makeCalcEdit(0,"mm");target->setObjectName("mxActionTarget");
        duration=makeCalcEdit(1,"s",true);duration->setObjectName("mxActionDuration");
        form->addRow("目标方式",relative);form->addRow("目标量",target);form->addRow("动作时长",duration);
        profile=new QComboBox;profile->setObjectName("mxActionProfile");
        profile->addItems({"五次平滑 · 零端速和端加速度","三次平滑 · 零端速"});
        finishMode=new QComboBox;finishMode->setObjectName("mxActionFinishMode");
        finishMode->addItems({"按时长完成","实测到位后完成"});
        tolerance=makeCalcEdit(.01,"mm",true);tolerance->setObjectName("mxActionTolerance");
        settle=makeCalcEdit(0,"s",true);settle->setObjectName("mxActionSettle");
        reachWait=makeCalcEdit(1,"s",true);reachWait->setObjectName("mxActionReachTimeout");
        form->addRow("动作曲线",profile);form->addRow("完成条件",finishMode);
        form->addRow("到位公差 ±",tolerance);form->addRow("稳定时间",settle);form->addRow("到位等待上限",reachWait);
        finishMode->setToolTip("按时长完成时只检查指令段结束。实测到位还需在公差内保持指定的稳定时间。");
        reachWait->setToolTip("到位等待从指令段结束时开始。若到期时仍未到位，保留当前结果并停止求解。");
        splitter->setSizes({646,365});
        feedback=new QLabel;feedback->setWordWrap(true);feedback->setObjectName("mxSequenceStatus");root->addWidget(feedback);
        auto* footer=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
        auto* run=footer->addButton("保存并求解",QDialogButtonBox::ActionRole);
        run->setObjectName("mxSequenceSolve");
        auto* save=footer->button(QDialogButtonBox::Ok);save->setText("确定");save->setObjectName("mxSaveSequence");
        footer->button(QDialogButtonBox::Cancel)->setText("取消");
        root->addWidget(footer);
        setExternalLayout(root);
        for(QWidget* part:QList<QWidget*>{pages,pages->tabBar(),canvas,timeline,eventList})
            part->setFont(table->font());
        for(auto* b:findChildren<QPushButton*>()) b->setAutoDefault(false);

        connect(footer,&QDialogButtonBox::rejected,this,&QDialog::reject);
        connect(save,&QPushButton::clicked,this,[this]{finish(false);});
        connect(run,&QPushButton::clicked,this,[this]{finish(true);});
        connect(scenarios,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{
            if(loading) return;
            if(!storeScenario()) {QSignalBlocker block(scenarios);scenarios->setCurrentIndex(scenarios->findData(sid));return;}
            openScenario();
        });
        connect(table,&QTableWidget::currentCellChanged,this,[this](int r,int,int,int){
            if(!loading && r>=0 && r!=current) {
                if(!storeRow()) {QSignalBlocker block(table);table->selectRow(current);return;}
                select(r);
            }
        });
        connect(add,&QPushButton::clicked,this,[this]{addRow(false);});
        connect(duplicate,&QPushButton::clicked,this,[this]{addRow(true);});
        connect(remove,&QPushButton::clicked,this,[this]{
            if(current<0) return;
            const int id=rows[current].toObject().value("id").toInt();
            for(const auto& item:rows) if(actionPredecessors(item.toObject()).contains(id)) {
                message("请先解除后继动作「"+caption(item.toObject())+"」的前置关系。");return;
            }
            rows.removeAt(current);select(std::min(current,rows.size()-1));
        });
        connect(up,&QPushButton::clicked,this,[this]{shift(-1);});
        connect(down,&QPushButton::clicked,this,[this]{shift(1);});
        connect(editCondition,&QToolButton::clicked,this,[this]{
            auto expr=condition->text();
            if(wb->editAcceptedCondition(this,conditionUnit->currentText(),expr)) condition->setText(expr);
        });
        for(auto* box:{drive,trigger,measure,part,conditionUnit,relative,clockBase,join,profile,finishMode})
            connect(box,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{edited();});
        connect(conditionUnit,&QComboBox::editTextChanged,this,[this]{edited();});
        for(auto* check:{active,crossing,enabled})
            connect(check,&QCheckBox::toggled,this,[this]{edited();});
        for(auto* line:fields->findChildren<QLineEdit*>()) {
            connect(line,&QLineEdit::editingFinished,this,[this]{edited();});
            connect(line,&QLineEdit::textChanged,this,[this]{
                if(!loading && storeRow()) {refreshTable();validate();}
            });
        }
        timeline->select=[this](int i){table->setCurrentCell(i,0);};
        timeline->move=[this](int i,double t){
            if(i!=current || trigger->currentData()!="Time") return;
            start->setValue(std::round(t*1.e6)/1.e6);edited();
        };
        connect(eventList,&QTreeWidget::itemDoubleClicked,this,[this](QTreeWidgetItem* event){
            if(!event) return;
            if(!wb->ensureScenarioResult(sid,event->data(0,Qt::UserRole+1).toString())) return;
            wb->setAnimationPlaying(false);wb->seekAnimationTime(event->data(0,Qt::UserRole).toDouble());
        });
        openScenario();
    }
    NativeMotionDocument doc;
    int sid=-1;
    bool solve=false;
    void focusAction(int id) {
        if(id<0)return;
        for(int i=0;i<rows.size();++i)if(rows[i].toObject().value("id").toInt(-1)==id){select(i);break;}
    }
private:
    MxMotionWorkbench* wb;
    QComboBox *scenarios,*drive,*trigger,*measure,*part,*conditionUnit,*relative,*clockBase,*join,*profile,*finishMode;
    QToolButton* predecessors;
    QMenu* conditionsMenu;
    mCalcLineEdit *tolerance,*settle,*reachWait;
    QCheckBox *enabled,*active,*crossing;
    mCalcLineEdit *start,*duration,*target,*wait,*dwell,*threshold,*hysteresis,*sample;
    QLineEdit* condition;
    QWidget *fields,*conditionBox;
    QFormLayout* form;
    QLabel *startLabel,*feedback;
    QTableWidget* table;
    QTreeWidget* eventList;
    ActionTimeline* timeline;
    int current=-1,nextId=1;
    bool loading=false;
    QJsonArray rows;
    QJsonObject scenario;
    void message(QString text,bool error=true) {
        feedback->setStyleSheet(error?"color:#b53726;":"");feedback->setText(text);
    }
    void openScenario() {
        loading=true;
        sid=scenarios->currentData().toInt();scenario=doc.entity("scenarios",sid);
        enabled->setChecked(scenario.value("sequenceEnabled").toBool());
        sample->setValue(scenario.value("eventSampleStep").toDouble());
        rows=scenario.value("actionSequence").toArray();
        nextId=scenario.value("nextActionId").toInt(1);
        for(const auto& v:rows) nextId=std::max(nextId,1+v.toObject().value("id").toInt());
        timeline->endTime=scenario.value("endTime").toDouble(1);
        timeline->events={};eventList->clear();
        if(auto* r=wb->solvedResultForScenario(sid)) {
            timeline->events=r->events;
            timeline->effectiveEnd=r->frames.empty()?0.:r->frames.back().seconds;
            for(auto v:r->events) {
                const auto ev=v.toObject();
                const auto t=ev.value("time").toDouble();
                const auto measured=ev.contains("actual")?shortValue(ev.value("actual").toDouble())+" "+ev.value("unit").toString():
                    ev.contains("measured")?shortValue(ev.value("measured").toDouble())+" "+ev.value("measurementUnit").toString():"—";
                auto* row=new QTreeWidgetItem(eventList,{shortValue(t),ev.value("name").toString(),ev.value("event").toString(),measured,
                    shortValue(ev.value("target").toDouble())+" "+ev.value("unit").toString(),
                    ev.contains("localTime")?shortValue(ev.value("localTime").toDouble()):"—"});
                if(ev.contains("residual")) row->setToolTip(3,"到位偏差 "+shortValue(ev["residual"].toDouble())+
                    "，公差 ±"+shortValue(ev["tolerance"].toDouble())+" "+ev["unit"].toString());
                const QString reason=ev.value("reason").toString();
                if(!reason.isEmpty()) {
                    row->setToolTip(1,reason);
                    row->setToolTip(2,reason);
                }
                row->setData(0,Qt::UserRole,t);
                row->setData(0,Qt::UserRole+1,r->runId);
                row->setToolTip(0,"上次运行 "+r->runId+" · 双击定位");
            }
        }
        select(rows.isEmpty()?-1:0);
        if(!drive->count()) message("当前没有可用的位移或转角驱动，请先创建关节驱动。");
    }
    void select(int i) {
        loading=true;
        current=i;
        fields->setEnabled(i>=0);
        if(i>=0) {
            const auto row=rows.at(i).toObject();
            active->setChecked(row.value("enabled").toBool(true));
            drive->setCurrentIndex(drive->findData(row.value("driveId").toInt(-1)));
            auto ids=actionPredecessors(row);
            const auto triggerMode=row.value("trigger").toString("Time");
            // 兼容原定时动作带前序的文件。显示其真实依赖，避免直接保存时丢掉等待条件。
            trigger->setCurrentIndex(trigger->findData(triggerMode=="Time" && !ids.isEmpty()?QString("After"):triggerMode));
            conditionsMenu->clear();
            auto option=[&](const QString& text,int id) {
                auto* choice=conditionsMenu->addAction(text);choice->setCheckable(true);choice->setData(id);
                choice->setChecked(ids.removeOne(id));
            };
            for(int k=0;k<rows.size();++k) if(k!=i) {
                const auto prev=rows[k].toObject();
                option(caption(prev)+"    "+(prev["relative"].toBool(true)?"Δ ":"")+shortValue(prev["target"].toDouble())+
                    " "+driveUnit(doc,prev["driveId"].toInt())+(prev["finishMode"]=="Reached"?"  到位":""),prev["id"].toInt());
            }
            while(!ids.isEmpty()) option(QString("缺失动作 %1").arg(ids.first()),ids.first());
            join->setCurrentIndex(row["join"]=="Any"?1:0);
            clockBase->setCurrentIndex(row["timeBase"]=="Global"?1:0);
            profile->setCurrentIndex(row["profile"]=="Cubic"?1:0);
            finishMode->setCurrentIndex(row["finishMode"]=="Reached"?1:0);
            tolerance->setValue(row["endTolerance"].toDouble(.01));
            settle->setValue(row["settleTime"].toDouble());
            reachWait->setValue(row["reachTimeout"].toDouble(1.));
            start->setValue(row.value("start").toDouble());
            measure->setCurrentIndex(row.contains("sensorId")?measure->findData(row.value("sensorId").toInt()):0);
            const auto component=row.value("component").toString();
            part->setCurrentIndex(std::max(0,part->findData(component=="Mag"?QString("Magnitude"):component)));
            condition->setText(row.value("condition").toString());
            conditionUnit->setCurrentText(row.value("conditionUnit").toString("mm"));
            threshold->setValue(row.value("threshold").toDouble());
            wait->setValue(row.value("timeout").toDouble(1.));
            dwell->setValue(row.value("dwell").toDouble());
            hysteresis->setValue(row.value("hysteresis").toDouble());
            crossing->setChecked(row.value("crossing").toBool());
            relative->setCurrentIndex(row.value("relative").toBool(true)?0:1);
            target->setValue(row.value("target").toDouble());
            duration->setValue(row.value("duration").toDouble());
        }
        showFields();
        refreshTable();
        if(current>=0) table->selectRow(current);
        loading=false;
        validate();
    }
    struct QuantityDraft {
        QString unit;
        QVector<QPair<QString,QString>> values;
    };
    QHash<mCalcLineEdit*,QuantityDraft> drafts;

    // 每个动作、每个输入框各自记住兼容量纲的值。mm 不能成为角度，N 和 kN 可在同一行中换算。
    void displayUnit(mCalcLineEdit* edit,QString unit) {
        unit=unit.trimmed();
        auto& state=drafts[edit];
        if (!loading && state.unit==unit) return;
        const bool reset=loading;
        QScopedValueRollback<bool> block(loading,true);
        if (reset) state.values.clear();
        if (!reset && !state.unit.isEmpty()) {
            double probe=0.;
            if (convertPhysicalValue(1.,state.unit,state.unit,probe)) {
                for(int i=state.values.size()-1;i>=0;--i)
                    if (convertPhysicalValue(1.,state.unit,state.values[i].first,probe))
                        state.values.removeAt(i);
                const auto input=edit->isValid()?QString::number(edit->value(),'g',QLocale::FloatingPointShortest):edit->text();
                state.values.prepend(qMakePair(state.unit,input));
            }
        }
        state.unit=unit;
        edit->setUnit(unit);
        edit->setPlaceholderText({});
        if (reset || state.values.isEmpty()) return;
        QString next;
        for (const auto& saved:state.values) {
            if (saved.first==unit) {
                next=saved.second;
                break;
            }
            double x=0.,converted=0.;
            QString error;
            if (parsePhysicalValue(saved.second,saved.first,x,error) &&
                convertPhysicalValue(x,saved.first,unit,converted) && std::isfinite(converted)) {
                next=QString::number(converted,'g',QLocale::FloatingPointShortest);
                break;
            }
        }
        if (next.isEmpty() && state.values.front().second=="0") next="0";
        edit->setExpression(next);
        if (next.isEmpty()) edit->setPlaceholderText("重新输入");
    }

    void showFields() {
        const auto kind=trigger->currentData().toString();
        const bool conditional=kind=="AtLeast" || kind=="AtMost",formula=kind=="Formula";
        auto show=[&](QWidget* field,bool on){
            field->setVisible(on);if(auto* title=form->labelForField(field)) title->setVisible(on);
        };
        QStringList selected;
        for(auto* item:conditionsMenu->actions()) if(item->isChecked()) selected.append(item->text());
        const bool gated=kind!="Time" && !selected.isEmpty();
        show(predecessors,kind!="Time");show(join,gated && selected.size()>1);show(clockBase,gated);
        predecessors->setText(selected.isEmpty()?"选择前置动作…":selected.size()==1?
            fontMetrics().elidedText(selected.first(),Qt::ElideRight,188):QString("已选 %1 个动作").arg(selected.size()));
        predecessors->setToolTip(selected.isEmpty()?"可勾选多个动作":selected.join("\n"));
        startLabel->setText(gated?(clockBase->currentIndex()==0?"前序后延时":"最早时刻"):kind=="Time"?"启动时刻":"开始等待");
        const bool confirm=finishMode->currentIndex()==1;
        show(tolerance,confirm);show(settle,confirm);show(reachWait,confirm);
        displayUnit(tolerance,driveUnit(doc,comboInt(drive,-1)));
        const auto s=doc.entity("sensors",comboInt(measure,-1));
        const bool vector=actionMeasureHasComponents(doc,s);
        show(measure,conditional);show(part,conditional && vector);
        show(conditionUnit,formula);show(conditionBox,formula);
        show(threshold,conditional||formula);show(wait,conditional||formula);
        show(dwell,conditional||formula);show(hysteresis,conditional||formula);show(crossing,conditional||formula);
        const auto unit=formula?conditionUnit->currentText():nativeSensorQuantityUnit(s,doc);
        if (conditional || formula || loading) {
            displayUnit(threshold,unit);
            displayUnit(hysteresis,unit);
        }
        displayUnit(target,driveUnit(doc,comboInt(drive,-1)));
    }
    void edited() {
        if(loading) return;
        showFields();
        if(storeRow()) {refreshTable();validate();}
    }
    bool storeRow() {
        if(current<0) return true;
        for(auto* entry:{start,target,duration,wait,dwell,hysteresis,threshold,tolerance,settle,reachWait}) {
            if (!entry->isHidden() && !entry->isValid()) {
                if (entry->text().isEmpty() && !entry->placeholderText().isEmpty()) {
                    const auto* label=qobject_cast<QLabel*>(form->labelForField(entry));
                    message(QString("单位量纲已改变，请重新输入%1。").arg(label?label->text():QString("数值")));
                } else message("请检查数值范围和单位。");
                return false;
            }
        }
        auto row=rows.at(current).toObject();
        row["enabled"]=active->isChecked();
        row.remove("component");
        row["driveId"]=comboInt(drive,-1);
        const auto kind=trigger->currentData().toString();
        row["trigger"]=kind;
        QJsonArray ids;
        if(kind!="Time") for(auto* item:conditionsMenu->actions()) if(item->isChecked()) ids.append(item->data().toInt());
        row["afterId"]=ids.isEmpty()?-1:ids.first().toInt();
        row["afterIds"]=ids;
        row["join"]=join->currentIndex()==1?"Any":"All";
        row["timeBase"]=!ids.isEmpty() && clockBase->currentIndex()==0?"Local":"Global";
        row["profile"]=profile->currentIndex()==1?"Cubic":"Quintic";
        row["finishMode"]=finishMode->currentIndex()==1?"Reached":"Time";
        if(finishMode->currentIndex()==1) {
            row["endTolerance"]=tolerance->value();row["settleTime"]=settle->value();row["reachTimeout"]=reachWait->value();
        }
        row["start"]=start->value();
        if(kind=="AtLeast" || kind=="AtMost" || kind=="Formula") {
            if(kind=="Formula") {
                row["condition"]=condition->text().trimmed();
                row["conditionUnit"]=conditionUnit->currentText();
                row.remove("sensorId");
            } else {
                row["sensorId"]=comboInt(measure,-1);
                if(part->currentIndex()>0 && actionMeasureHasComponents(doc,doc.entity("sensors",row["sensorId"].toInt())))
                    row["component"]=part->currentData().toString();
                else row.remove("component");
                row.remove("condition");
            }
            row["threshold"]=threshold->value();
            row["timeout"]=wait->value();row["dwell"]=dwell->value();row["hysteresis"]=hysteresis->value();
            row["crossing"]=crossing->isChecked();
        } else {row.remove("sensorId");row.remove("condition");}
        row["relative"]=relative->currentIndex()==0;
        row["target"]=target->value();row["duration"]=duration->value();
        rows[current]=row;
        return true;
    }
    void refreshTable() {
        QSignalBlocker block(table);
        table->setRowCount(rows.size());
        for(int i=0;i<rows.size();++i) {
            const auto obj=rows[i].toObject();
            const int id=obj.value("driveId").toInt(-1);
            auto driver=doc.entity("drives",id);
            const auto kind=obj.value("trigger").toString("Time");
            QString when=shortValue(obj.value("start").toDouble())+" s";
            const auto ids=actionPredecessors(obj);
            QStringList basis;
            if(!ids.isEmpty()){
                for(const auto& other:rows)if(ids.contains(other.toObject().value("id").toInt()))
                    basis<<caption(other.toObject());
            }
            QString timing;
            if(!ids.isEmpty() && obj.value("start").toDouble()>0.)
                timing=obj.value("timeBase")=="Global"?"最早 "+when:"延时 "+when;
            if(kind=="After" || (kind=="Time" && !ids.isEmpty())) {
                if(ids.size()>1)when=(obj.value("join")=="Any"?"任一":"全部")+QString("（%1 项）").arg(ids.size());
                else if(!basis.isEmpty())when=basis.front()+(timing.isEmpty()?" 完成":"");
                else when="缺失前序";
                if(!timing.isEmpty())when+=obj.value("timeBase")=="Global"?" · "+timing:
                    " + "+shortValue(obj.value("start").toDouble())+" s";
            }
            if(kind=="AtLeast" || kind=="AtMost" || kind=="Formula") {
                const auto m=doc.entity("sensors",obj.value("sensorId").toInt(-1));
                const auto u=kind=="Formula"?obj.value("conditionUnit").toString():nativeSensorQuantityUnit(m,doc);
                auto source=kind=="Formula"?QString("函数"):QString("S%1").arg(obj.value("sensorId").toInt(-1));
                if(kind=="Formula")basis<<obj["condition"].toString();
                else {
                    if(actionMeasureHasComponents(doc,m)) {
                        auto axis=obj.value("component").toString();
                        if(axis.isEmpty())axis=m.value("componentMode").toString();
                        if(axis=="X" || axis=="Y" || axis=="Z")source+="."+axis;
                        else if(axis=="Magnitude" || axis=="Mag")source+=" 模值";
                    }
                    basis<<caption(m);
                }
                when=source+(kind=="AtMost"?" ≤ ":" ≥ ")+shortValue(obj.value("threshold").toDouble())+" "+u;
            }
            const QString targetLabel=(obj.value("relative").toBool(true)?QString("Δ "):QString())+
                shortValue(obj.value("target").toDouble())+" "+driveUnit(doc,id);
            QStringList labels{caption(obj),driver.isEmpty()?"缺失驱动":caption(driver),when,targetLabel,shortValue(obj.value("duration").toDouble()),obj["finishMode"]=="Reached"?"实测到位":"时长结束"};
            for(int col=0;col<labels.size();++col) {
                auto* cell=new QTableWidgetItem(labels[col]);
                auto tip=labels[col];
                if(col==2 && !basis.isEmpty()){
                    tip+="\n"+basis.join("、");
                    if(!timing.isEmpty() && !when.contains(timing))tip+="\n"+timing;
                }
                cell->setToolTip(tip);
                if(!obj.value("enabled").toBool(true)) cell->setForeground(palette().brush(QPalette::Disabled,QPalette::Text));
                table->setItem(i,col,cell);
            }
        }
        timeline->selected=current;timeline->actions=rows;timeline->reset();
    }
    void addRow(bool copy) {
        if(!storeRow() || !drive->count()) return;
        const bool duplicate=copy && current>=0;
        QJsonObject row=duplicate?rows[current].toObject():QJsonObject{};
        if(!duplicate) {
            QSet<int> used;
            for(auto v:rows) used.insert(v.toObject().value("driveId").toInt(-1));
            int targetDrive=drive->itemData(0).toInt();
            for(int i=0;i<drive->count();++i) if(!used.contains(drive->itemData(i).toInt())) {targetDrive=drive->itemData(i).toInt();break;}
            row["finishMode"]="Reached";row["endTolerance"]=.01;row["reachTimeout"]=1.;
            row["driveId"]=targetDrive;row["duration"]=std::min(1.,timeline->endTime);row["target"]=0.;row["relative"]=true;
        }
        row["id"]=nextId++;
        const auto base=duplicate?caption(row)+" 副本":QString("动作 %1").arg(nextId-1);
        QString title=base;
        QSet<QString> used;
        for(const auto& v:rows)used.insert(caption(v.toObject()).toCaseFolded());
        for(int i=2;used.contains(title.toCaseFolded());++i)title=base+" "+QString::number(i);
        row["name"]=title;
        const bool follows=(duplicate || !rows.isEmpty()) && current>=0;
        row["trigger"]=follows?"After":"Time";
        row.remove("afterIds");row["timeBase"]=follows?"Local":"Global";
        row["afterId"]=follows?rows[current].toObject().value("id").toInt():-1;
        row["start"]=0.;rows.append(row);select(rows.size()-1);
        enabled->setChecked(true);
    }
    void shift(int delta) {
        const int next=current+delta;
        if(current<0 || next<0 || next>=rows.size() || !storeRow()) return;
        auto row=rows.takeAt(current);rows.insert(next,row);select(next);
    }
    bool validate() {
        scenario["actionSequence"]=rows;scenario["sequenceEnabled"]=enabled->isChecked();
        scenario["nextActionId"]=nextId;scenario["eventSampleStep"]=sample->value();
        QString issue;
        if(!sample->isValid()) {message("请检查条件采样上限的单位和范围。");return false;}
        if(!validateActionSequence(doc,scenario,issue)) {message(issue);return false;}
        message(enabled->isChecked()?
                QString("方案终时 %1 s    %2 个动作")
                .arg(shortValue(timeline->endTime)).arg(rows.size()):"时序已关闭，求解时使用原驱动曲线。",false);
        return true;
    }
    bool storeScenario() {
        if(!storeRow() || !validate()) return false;
        MotionOcc::syncActionCurveReferences(scenario,doc.entity("scenarios",sid));
        Bridge::upsertEntity(doc,"scenarios",scenario);return true;
    }
    void finish(bool run) {
        if(!storeScenario()) return;
        solve=run;accept();
    }
};
} // namespace

void MxMotionWorkbench::openActionSequence(int id,int actionId) {
    if(m_motionDoc.collection("scenarios").isEmpty()) {
        const int created=createDefaultEntity("scenarios",{},false);
        if(created<0) return;
        id=created;
    }
    SequenceDialog editor(this,id);
    editor.focusAction(actionId);
    if(editor.exec()!=QDialog::Accepted) return;
    if(editor.doc.root!=m_motionDoc.root) commitMotionDocument(std::move(editor.doc),"修改动作时序");
    if(editor.solve) {
        QString error;
        if(!runSolveScenario(editor.sid,&error))
            MechMainWindow::mFramelessMessageBox::warning(m_host.mainWindow,"求解提示",error);
        else showMeasurementMonitor();
    }
}
} // namespace MxMotionUi
