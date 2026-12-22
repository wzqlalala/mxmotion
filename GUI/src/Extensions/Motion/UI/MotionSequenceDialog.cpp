#pragma execution_character_set("utf-8")
#include "MotionPanelHub.h"
#include "MotionMeasurementPanels.h"
#include "MotionUiHelpers.h"
#include "MotionModelStore.h"
#include "MotionSolverController.h"
#include "NativeMotionTypedPanels.h"
#include "../MotionTrial.h"
#include <QLabel>
#include <QPainter>
#include "NativeActionSequence.h"
#include "MotionResultIdentity.h"
#include "NativeSequenceRules.h"
#include <QListWidget>
#include <QFileDialog>
#include <QScreen>
#include "NativePhysicalInput.h"
#include "mFramelessDialog.h"
#include <QCheckBox>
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
#include <QMainWindow>
#include <QToolButton>
#include <QTreeWidget>
#include <algorithm>
#include <cmath>
#include <optional>

namespace MxMotionExt {
namespace {
using namespace MotionOcc;
using MxFunctions::UiMetrics;
// 原有数值框负责外观，输入解析与模型函数共用量纲规则。
class SequenceQuantity final : public MxFunctions::mCalcLineEdit {
    QString unit;
    bool positiveOnly;
    // 在同一行按物理量保留输入，单位编辑过程中不把数值套用到别的量纲。
    QList<QPair<QString,QString>> drafts;
public:
    SequenceQuantity(const QString& u,bool nonNegative) : mCalcLineEdit(CalcMode::NoEmpty),positiveOnly(nonNegative) {
        // 键入与粘贴均按固定物理量处理，允许输入单位及换算表达式。
        setValidator(nullptr);
        setUnit(u);
    }
    void setUnit(const QString& u,bool reset=false) {
        if(reset)drafts.clear();
        if(unit==u && !reset)return;
        QSignalBlocker guard(this);
        QString next=text();
        bool changed=false;
        if(!reset && !unit.isEmpty()) {
            double probe=0.;
            if(convertPhysicalValue(1.,unit,unit,probe)) {
                for(int i=drafts.size()-1;i>=0;--i)
                    if(convertPhysicalValue(1.,unit,drafts[i].first,probe))drafts.removeAt(i);
                drafts.prepend(qMakePair(unit,text()));
            }
        }
        if(!reset && !drafts.isEmpty()) {
            next.clear();
            bool found=false;
            for(const auto& item:drafts) {
                double x=0.,converted=0.;
                if(!convertPhysicalValue(1.,item.first,u,converted))continue;
                if(item.first==u)next=item.second;
                else {
                    QString issue;
                    if(parsePhysicalValue(item.second,item.first,x,issue) &&
                       convertPhysicalValue(x,item.first,u,converted) && std::isfinite(converted))
                        next=QString::number(converted,'g',15);
                }
                found=true;break;
            }
            if(!found) {
                double x=0.;QString issue;
                if(parsePhysicalValue(drafts.front().second,drafts.front().first,x,issue) && x==0.)next="0";
            }
            changed=next.isEmpty();
        }
        unit=u;
        mCalcLineEdit::setUnit(u);
        setPlaceholderText(changed?QString("重新输入"):QString());
        setText(next);
        applyEditorStyle(changed);
    }
    bool parse(double& x) const {
        QString issue;
        return parsePhysicalValue(text(),unit,x,issue) && std::isfinite(x) && (!positiveOnly || x>=0);
    }
    void setValue(double v) {setText(QString::number(v,'g',15));applyEditorStyle();}
    double value() const {double x=0;parse(x);return x;}
    bool isValid() const {double x=0;return parse(x);}
protected:
    void focusInEvent(QFocusEvent* e) override {QLineEdit::focusInEvent(e);}
    void focusOutEvent(QFocusEvent* e) override {
        if(isValid()) setValue(value()); else applyEditorStyle(true);
        QLineEdit::focusOutEvent(e);
    }
    void keyPressEvent(QKeyEvent* e) override {QLineEdit::keyPressEvent(e);}
};
SequenceQuantity* makeCalcEdit(double x,const QString& u,bool nonNegative=false) {
    auto* input=new SequenceQuantity(u,nonNegative);
    input->setValue(x);return input;
}
int comboInt(const QComboBox* box,int fallback) {
    return box->currentData().isValid()?box->currentData().toInt():fallback;
}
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
            else if(event.endsWith("超时") || event.endsWith("冲突") || event=="机构锁止" || event=="条件无效")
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
        if(a.value("enabled").toBool(true) && a.value("trigger")=="Time" && actionDependencies(a).isEmpty() &&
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

static QWidget* sequenceOwner() {
    if(auto* w=motionDialogParent())if(qobject_cast<QMainWindow*>(w))return w;
    for(auto* w:QApplication::topLevelWidgets())
        if(w->isVisible() && qobject_cast<QMainWindow*>(w))return w;
    return motionDialogParent();
}
class SequenceDialog final : public MechMainWindow::mFramelessDialog {
public:
    SequenceDialog(MotionModelRecord& rec,const NativeMotionDocument& source,int proposedId):
        mFramelessDialog(sequenceOwner()),doc(source),results(rec.solvedResults) {
        setObjectName("mxSequenceDialog");
        setWindowTitle("动作时序");
        const auto screen=parentWidget() && parentWidget()->isVisible()?parentWidget()->window()->rect():
            QGuiApplication::primaryScreen()->availableGeometry();
        resize(qMin(1180,screen.width()-42),qMin(826,screen.height()-76));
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
        table=new QTableWidget(0,6);
        table->setObjectName("mxActionTable");
        table->setToolTip("动作按前序关系和触发条件执行。调整行序只改变列表顺序。");
        table->setHorizontalHeaderLabels({"动作","驱动","触发条件","目标","时长 / s","完成条件"});
        table->setSelectionBehavior(QTableWidget::SelectRows);table->setSelectionMode(QTableWidget::SingleSelection);
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->verticalHeader()->setDefaultSectionSize(UiMetrics::controlHeight()+2);
        table->setAlternatingRowColors(true);
        table->horizontalHeader()->setSectionResizeMode(0,QHeaderView::Stretch);
        table->horizontalHeader()->setSectionResizeMode(1,QHeaderView::Stretch);
        table->setColumnWidth(2,162);table->setColumnWidth(3,101);table->setColumnWidth(4,75);table->setColumnWidth(5,89);
        listBox->addWidget(table,1);
        auto* pages=new QTabWidget;
        auto* canvas=new QScrollArea;canvas->setWidgetResizable(true);
        timeline=new ActionTimeline;canvas->setWidget(timeline);
        pages->addTab(canvas,"动作时间轴");
        eventList=new QTreeWidget;
        eventList->setObjectName("mxActionEvents");
        eventList->setHeaderLabels({"时刻 / s","动作","事件","触发读数","实测位置","指令","目标"});
        eventList->setRootIsDecorated(false);eventList->setAlternatingRowColors(true);
        eventList->header()->setStretchLastSection(false);
        eventList->header()->setSectionResizeMode(1,QHeaderView::Stretch);
        eventList->setColumnWidth(0,82);eventList->setColumnWidth(2,84);
        for(int col=3;col<7;++col)eventList->setColumnWidth(col,109);
        auto* labels=eventList->headerItem();
        labels->setToolTip(0,"从方案起点开始计时。选中一行查看动作，双击定位对应时刻。");
        labels->setToolTip(3,"判定启动条件时的测量值或函数值。动作启动后保持该读数。");
        labels->setToolTip(4,"检查到位时的实际位移或转角。");
        labels->setToolTip(5,"事件发生时驱动的指令值。");
        labels->setToolTip(6,"本动作的目标位置。相对增量已加到起点上。");
        pages->addTab(eventList,"实际记录");
        auto* exportEvents=new QPushButton("导出事件…");
        exportEvents->setObjectName("mxActionCsv");
        pages->setCornerWidget(exportEvents,Qt::TopRightCorner);
        connect(exportEvents,&QPushButton::clicked,this,[this]{
            if(timeline->events.isEmpty()){message("当前方案还没有动作事件。");return;}
            const auto path=QFileDialog::getSaveFileName(this,"导出动作事件","动作事件.csv","数据表 (*.csv)");
            if(path.isEmpty())return;
            QString issue;
            if(!exportActionEvents(timeline->events,path,issue))message(issue);
            else message(QString("已保存 %1 条动作事件。").arg(timeline->events.size()),false);
        });
        listBox->addWidget(pages,1);
        auto* properties=new QScrollArea;
        properties->setFrameShape(QFrame::NoFrame);properties->setWidgetResizable(true);
        properties->setMinimumWidth(326);splitter->addWidget(properties);
        fields=new QWidget;properties->setWidget(fields);
        form=new QFormLayout(fields);
        form->setContentsMargins(6,0,6,0);form->setSpacing(UiMetrics::rowGap());
        form->setVerticalSpacing(1);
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
        predecessor=new QListWidget;predecessor->setObjectName("mxActionAfter");
        predecessor->setSelectionMode(QAbstractItemView::NoSelection);
        predecessor->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        join=new QComboBox;join->setObjectName("mxActionJoin");
        join->addItem("全部完成","All");join->addItem("任一完成","Any");
        timeBase=new QComboBox;timeBase->setObjectName("mxActionClock");
        timeBase->addItem("局部时间","Local");timeBase->addItem("全局时间","Global");
        timeBase->setToolTip("局部时间从满足前序条件时起算。全局时间从方案起点计算，仍须等待前序完成。");
        start=makeCalcEdit(0,"s",true);start->setObjectName("mxActionStart");
        measure=new QComboBox;measure->setObjectName("mxActionMeasure");
        for(const auto& item:doc.collection("sensors")) {
            const auto s=item.toObject();
            if(s.value("enabled").toBool(true)) measure->addItem(QString("S%1 · %2").arg(s.value("id").toInt()).arg(caption(s)),s.value("id").toInt());
        }
        form->addRow("触发方式",trigger);form->addRow("前置动作",predecessor);
        form->addRow("前序组合",join);form->addRow("时间基准",timeBase);
        startLabel=new QLabel("启动时刻");form->addRow(startLabel,start);
        form->addRow("测量",measure);
        part=new QComboBox;
        part->setObjectName("mxActionComponent");
        part->addItem("测量默认分量","");part->addItem("X","X");part->addItem("Y","Y");part->addItem("Z","Z");part->addItem("模值","Magnitude");
        form->addRow("分量",part);
        conditionUnit=new QComboBox;conditionUnit->addItems({"mm","°","s","mm/s","°/s","N","N·mm","MPa","1"});
        conditionUnit->setEditable(true);conditionUnit->setObjectName("mxActionConditionUnit");
        conditionBox=new QWidget;
        auto* conditionLayout=new QHBoxLayout(conditionBox);conditionLayout->setContentsMargins(0,0,0,0);
        condition=new QLineEdit;condition->setMaxLength(4*1024*1024);condition->setObjectName("mxActionFormula");
        condition->setPlaceholderText("t 为全局时间，tau 为局部时间");
        condition->setToolTip("从允许判定的时刻起，tau 由 0 开始计时。t 与 tau 的单位均为 s。");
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
        profile->addItem("五次平滑","Quintic");profile->addItem("三次平滑","Cubic");
        profile->setToolTip("两种曲线起止速度均为零，五次曲线起止加速度也为零。");
        finishMode=new QComboBox;finishMode->setObjectName("mxActionFinish");
        finishMode->addItem("时长结束","Time");finishMode->addItem("实测到位","Reached");
        finishMode->setToolTip("动作时长结束后，实测位置或转角在目标公差内保持指定时长。到位不会解除机构锁止。");
        tolerance=makeCalcEdit(.01,"mm",true);tolerance->setObjectName("mxActionTolerance");
        settle=makeCalcEdit(0.,"s",true);settle->setObjectName("mxActionSettle");
        reachLimit=makeCalcEdit(1.,"s",true);reachLimit->setObjectName("mxActionReachLimit");
        form->addRow("过渡曲线",profile);form->addRow("完成条件",finishMode);
        form->addRow("到位公差",tolerance);form->addRow("稳定时间",settle);form->addRow("到位等待上限",reachLimit);
        splitter->setSizes({756,381});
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
            for(const auto& item:rows) if(actionDependencies(item.toObject()).contains(id)) {
                message("请先解除后继动作「"+caption(item.toObject())+"」的前置关系。");return;
            }
            rows.removeAt(current);select(std::min(current,rows.size()-1));
        });
        connect(up,&QPushButton::clicked,this,[this]{shift(-1);});
        connect(down,&QPushButton::clicked,this,[this]{shift(1);});
        connect(editCondition,&QToolButton::clicked,this,[this]{
            auto expr=condition->text();
            if(editModelFormula(this,expr,conditionUnit->currentText(),false,false,true,false,&doc)) condition->setText(expr);
        });
        connect(predecessor,&QListWidget::itemChanged,this,[this]{
            if(!loading){showDependencies(false);edited();}
        });
        for(auto* box:{drive,trigger,join,timeBase,profile,finishMode,measure,part,conditionUnit,relative})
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
        connect(eventList,&QTreeWidget::itemSelectionChanged,this,[this]{
            if(loading || eventList->selectedItems().isEmpty())return;
            const auto* event=eventList->selectedItems().front();
            const int action=event->data(1,Qt::UserRole).toInt();
            if(action<0)return;
            for(int i=0;i<rows.size();++i)if(rows.at(i).toObject().value("id").toInt(-1)==action) {
                if(current!=i)table->setCurrentCell(i,0);
                if(current!=i)eventList->clearSelection();
                else if(auto* cell=table->item(i,0))table->scrollToItem(cell);
                return;
            }
            message("该动作已从当前方案移除，事件来自上次求解。");
        });
        connect(eventList,&QTreeWidget::itemDoubleClicked,this,[this](QTreeWidgetItem* event){
            if(!event) return;
            const auto r=results[sid];
            if(!r || r->frames.empty()) return;
            const double t=event->data(0,Qt::UserRole).toDouble();
            const auto nearest=std::min_element(r->frames.cbegin(),r->frames.cend(),[t](const auto& a,const auto& b){
                return std::abs(a.seconds-t)<std::abs(b.seconds-t);
            });
            seekTrialFrame(sid,static_cast<int>(nearest-r->frames.cbegin()));
        });
        openScenario();
    }
    NativeMotionDocument doc;
    int sid=-1;
    bool solve=false;
private:
    std::map<int,std::shared_ptr<RigidResult>> results;
    QComboBox *scenarios,*drive,*trigger,*join,*timeBase,*profile,*finishMode,*measure,*part,*conditionUnit,*relative;
    QListWidget* predecessor;
    SequenceQuantity *tolerance,*settle,*reachLimit;
    QCheckBox *enabled,*active,*crossing;
    SequenceQuantity *start,*duration,*target,*wait,*dwell,*threshold,*hysteresis,*sample;
    QLineEdit *condition;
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
        eventList->setColumnHidden(3,true);eventList->setColumnHidden(4,true);
        if(auto r=results[sid]) {
            timeline->events=r->events;
            timeline->effectiveEnd=r->frames.empty()?0.:r->frames.back().seconds;
            for(auto v:r->events) {
                const auto ev=v.toObject();
                const auto t=ev.value("time").toDouble();
                auto value=[&](const QString& key,const QString& suffix=QString("unit")){
                    return ev.value(key).isDouble()?(shortValue(ev.value(key).toDouble())+" "+ev.value(suffix).toString()).trimmed():QString("—");
                };
                if(ev.value("measured").isDouble())eventList->setColumnHidden(3,false);
                if(ev.value("actual").isDouble())eventList->setColumnHidden(4,false);
                auto* row=new QTreeWidgetItem(eventList,{shortValue(t),ev.value("name").toString(),ev.value("event").toString(),
                    value("measured","measurementUnit"),value("actual"),value("command"),value("target")});
                row->setData(0,Qt::UserRole,t);
                row->setData(1,Qt::UserRole,ev.value("actionId").toInt(-1));
                for(int col=1;col<7;++col)row->setToolTip(col,row->text(col));
                if(ev.contains("reason"))row->setToolTip(2,ev["reason"].toString());
                if(ev.contains("threshold"))row->setToolTip(3,"触发读数 "+row->text(3)+"\n阈值 "+value("threshold","measurementUnit"));
                if(ev.contains("residual"))row->setToolTip(4,"实测位置 "+row->text(4)+"\n到位偏差 "+value("residual")+"\n公差 ±"+value("tolerance"));
                auto tip=QString("全局时刻 %1 s").arg(shortValue(t));
                if(ev.value("readyTime").isDouble())tip+="\n最早启动时刻 "+shortValue(ev["readyTime"].toDouble())+" s";
                if(ev.value("localTime").isDouble())tip+="\n自最早启动时刻起 "+shortValue(ev["localTime"].toDouble())+" s";
                row->setToolTip(0,tip+"\n双击定位");
            }
        }
        const auto requested=MotionPanelHub::instance()->property("mxRequestedAction");
        MotionPanelHub::instance()->setProperty("mxRequestedAction",QVariant());
        select(rows.isEmpty()?-1:std::clamp(requested.toInt(),0,rows.size()-1));
        if(!drive->count()) message("当前没有可用的位移或转角驱动，请先创建关节驱动。");
    }
    void select(int i) {
        loading=true;
        current=i;
        const auto selection=eventList->selectedItems();
        if(!selection.isEmpty() && (i<0 || selection.front()->data(1,Qt::UserRole).toInt()!=rows.at(i).toObject()["id"].toInt(-1)))
            eventList->clearSelection();
        fields->setEnabled(i>=0);
        if(i>=0) {
            const auto row=rows.at(i).toObject();
            active->setChecked(row.value("enabled").toBool(true));
            drive->setCurrentIndex(drive->findData(row.value("driveId").toInt(-1)));
            predecessor->clear();
            const auto dependencies=actionDependencies(row);
            const auto kind=row.value("trigger").toString("Time");
            // 外部工程的定时动作也可能带前序，按前序完成编辑以保留时间基准和依赖。
            trigger->setCurrentIndex(trigger->findData(kind=="Time" && !dependencies.isEmpty()?QString("After"):kind));
            for(int k=0;k<rows.size();++k)if(k!=i) {
                const auto other=rows.at(k).toObject();
                const auto label=caption(other)+(other.value("enabled").toBool(true)?QString():QString("（已停用）"));
                auto* item=new QListWidgetItem(label,predecessor);
                item->setFlags(Qt::ItemIsEnabled|Qt::ItemIsUserCheckable);
                const auto id=other.value("id").toInt();
                item->setData(Qt::UserRole,id);item->setToolTip(label);
                item->setCheckState(dependencies.contains(id)?Qt::Checked:Qt::Unchecked);
                item->setSizeHint(QSize(110,UiMetrics::controlHeight()));
            }
            predecessor->setFixedHeight(qBound(1,predecessor->count(),3)*UiMetrics::controlHeight()+4);
            join->setCurrentIndex(row.value("join")=="Any"?1:0);
            timeBase->setCurrentIndex(row.value("timeBase")=="Global"?1:0);
            profile->setCurrentIndex(row.value("profile")=="Cubic"?1:0);
            finishMode->setCurrentIndex(row.value("finishMode")=="Reached"?1:0);
            tolerance->setValue(row.value("endTolerance").toDouble(.01));
            settle->setValue(row.value("settleTime").toDouble());
            reachLimit->setValue(row.value("reachTimeout").toDouble(1.));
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
        if(current>=0)table->selectRow(current);
        showDependencies(true);
        loading=false;
        validate();
    }
    void showDependencies(bool scroll) {
        // 前序按动作顺序排列。切换行时让已选前序出现在列表中，保留全部候选的相对顺序。
        QStringList checked;
        QListWidgetItem* first=nullptr;
        for(int k=0;k<predecessor->count();++k) {
            auto* item=predecessor->item(k);
            if(item->checkState()==Qt::Checked){
                if(!first)first=item;
                checked<<item->text();
            }
        }
        predecessor->setToolTip(checked.isEmpty()?"勾选需要等待的动作。":"等待 "+checked.join("、"));
        if(scroll && first)predecessor->scrollToItem(first,QAbstractItemView::PositionAtTop);
    }
    void showFields() {
        const auto kind=trigger->currentData().toString();
        const bool conditional=kind=="AtLeast" || kind=="AtMost",formula=kind=="Formula";
        auto show=[&](QWidget* field,bool on){
            field->setVisible(on);if(auto* title=form->labelForField(field)) title->setVisible(on);
        };
        const bool hasPred=!checkedIds().isEmpty();
        show(predecessor,kind!="Time" && predecessor->count()>0);
        show(join,kind!="Time" && checkedIds().size()>1);
        show(timeBase,kind!="Time" && hasPred);
        startLabel->setText(kind!="Time" && hasPred && timeBase->currentData()=="Local"?"前序后延时":
                            (kind=="Time"?"启动时刻":"最早时刻"));
        const bool reached=finishMode->currentData()=="Reached";
        show(tolerance,reached);show(settle,reached);show(reachLimit,reached);
        tolerance->setUnit(driveUnit(doc,comboInt(drive,-1)),loading);
        const auto s=doc.entity("sensors",comboInt(measure,-1));
        show(measure,conditional);show(part,conditional && actionMeasureHasComponents(doc,s));
        show(conditionUnit,formula);show(conditionBox,formula);
        show(threshold,conditional||formula);show(wait,conditional||formula);
        show(dwell,conditional||formula);show(hysteresis,conditional||formula);show(crossing,conditional||formula);
        const auto unit=formula?conditionUnit->currentText():nativeSensorQuantityUnit(s,doc);
        if(conditional || formula || loading) {
            threshold->setUnit(unit,loading);hysteresis->setUnit(unit,loading);
        }
        target->setUnit(driveUnit(doc,comboInt(drive,-1)),loading);
    }
    void edited() {
        if(loading) return;
        showFields();
        if(storeRow()) {refreshTable();validate();}
    }
    QJsonArray checkedIds() const {
        QJsonArray ids;
        for(int i=0;i<predecessor->count();++i) {
            const auto* item=predecessor->item(i);
            if(item->checkState()==Qt::Checked)ids.append(item->data(Qt::UserRole).toInt());
        }
        return ids;
    }
    bool storeRow() {
        if(current<0) return true;
        for(auto* entry:{start,target,duration,wait,dwell,hysteresis,threshold,tolerance,settle,reachLimit}) {
            if(!entry->isHidden() && !entry->isValid()) {
                if(entry->text().isEmpty() && !entry->placeholderText().isEmpty()) {
                    const auto* label=qobject_cast<QLabel*>(form->labelForField(entry));
                    message(QString("单位量纲已改变，请重新输入%1。").arg(label?label->text():QString("数值")));
                } else message("请检查数值范围和单位。");
                return false;
            }
        }
        auto row=rows.at(current).toObject();
        row["enabled"]=active->isChecked();
        row.remove("component");
        if(row["name"].toString().trimmed().isEmpty())row["name"]=QString("动作 %1").arg(row["id"].toInt());
        row["driveId"]=comboInt(drive,-1);
        const auto kind=trigger->currentData().toString();
        row["trigger"]=kind;
        const auto parents=kind=="Time"?QJsonArray():checkedIds();
        row["afterId"]=parents.isEmpty()?-1:parents.first().toInt();
        if(parents.size()>1)row["afterIds"]=parents;else row.remove("afterIds");
        row["join"]=join->currentData().toString();row["timeBase"]=parents.isEmpty()?QString("Global"):timeBase->currentData().toString();
        row["profile"]=profile->currentData().toString();row["finishMode"]=finishMode->currentData().toString();
        if(finishMode->currentData()=="Reached"){
            row["endTolerance"]=tolerance->value();row["settleTime"]=settle->value();row["reachTimeout"]=reachLimit->value();
        } else {row.remove("endTolerance");row.remove("settleTime");row.remove("reachTimeout");}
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
            const auto ids=actionDependencies(obj);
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
            row["driveId"]=targetDrive;row["duration"]=std::min(1.,timeline->endTime);row["target"]=0.;row["relative"]=true;
        }
        row["id"]=nextId++;row["name"]=duplicate?caption(row)+" 副本":QString("动作 %1").arg(nextId-1);
        const bool follows=(duplicate || !rows.isEmpty()) && current>=0;
        row["trigger"]=follows?"After":"Time";
        row["afterId"]=follows?rows[current].toObject().value("id").toInt():-1;
        row.remove("afterIds");row["timeBase"]=follows?"Local":"Global";row["join"]="All";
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
        replaceMeasurementRow(doc,"scenarios",scenario);return true;
    }
    void finish(bool run) {
        if(!storeScenario()) return;
        solve=run;accept();
    }
};
} // namespace

void MotionPanelHub::openActionSequence(int id) {
    auto* model=activeMeasurementModel();
    if(!model) return;
    auto& rec=MotionModelStore::instance().ensure(model);
    auto source=measurementDocument();
    const auto original=source.root;
    if(source.collection("scenarios").isEmpty()) {
        QJsonObject sc{{"id",1},{"name","求解方案-1"}};
        completeNativeTypedRecord(sc,"scenarios",source);
        replaceMeasurementRow(source,"scenarios",sc);
        id=1;
    }
    SequenceDialog editor(rec,source,id<0?defaultScenarioId():id);
    QTimer::singleShot(0,&editor,[&editor]{
        if(auto* owner=editor.parentWidget()) {
            const auto* win=owner->window();
            const QRect area(win->mapToGlobal({}),win->size());
            if (!area.contains(editor.frameGeometry()) &&
                area.width()>=editor.width() && area.height()>=editor.height())
                editor.move(area.center()-editor.rect().center());
        }
    });
    if(editor.exec()!=QDialog::Accepted || model!=activeMeasurementModel()) return;
    if(editor.doc.root!=original) commitTrialEdit(model,editor.doc,"修改动作时序");
    if(editor.solve) MotionSolverController::instance()->startSolve(editor.sid,motionDialogParent());
}
} // namespace MxMotionExt
