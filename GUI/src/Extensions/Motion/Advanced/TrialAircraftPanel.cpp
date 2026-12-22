#pragma execution_character_set("utf-8")
#include "TrialAircraft.h"
#include "TrialAircraftDiagram.h"
#include "TrialPanels.h"
#include "TrialPropertyDock.h"
#include "MotionMeasurementPanels.h"
#include "NativePhysicalInput.h"
#include <QFutureWatcher>
#include <QHideEvent>
#include <QPointer>
#include <QSignalBlocker>
#include <QScrollBar>
#include <QResizeEvent>
#include <QTimer>
#include <atomic>
#include <cmath>
#include <memory>

namespace MxMotionExt::Trial {
namespace Air {
namespace {
using Metrics=MxFunctions::UiMetrics;
class Panel;
QPointer<Panel> opened;
struct Input {
    const Field* spec=nullptr;
    QLineEdit* numeric=nullptr;
    QComboBox* selection=nullptr;
    QWidget* holder=nullptr;
    Unit unit;
};
QString initialGroup(Study t) {
    switch(t){
    case Study::Trim:return "机体";
    case Study::Tire:return "单轮条件";
    case Study::Drop:return "接地条件";
    case Study::Landing:return "接地姿态";
    case Study::Taxi:return "滑行条件";
    case Study::Shimmy:return "速度扫描";
    case Study::DoorCycle:return "舱门";
    case Study::Emergency:return "应急放下";
    default:return "收放顺序";
    }
}
class Panel final:public PropertyDock {
    Model* model;
    QPointer<QWidget> mainWindow;
    QJsonValue original;
    Plan plan;
    QComboBox *study,*group,*arrangement;
    QPushButton *run,*see,*apply,*accept,*cancel,*save,*load;
    QLabel* status;
    Fold *head,*commands;
    QScrollArea* fieldsArea=nullptr;
    QVBoxLayout* inputs=nullptr;
    QMap<QString,Fold*> groups;
    QMap<QString,Input> controls;
    QMap<QString,MxVehicleView::Diagram*> diagrams;
    void refreshDiagram() {
        auto* diagram=diagrams.value(activeGroup);
        if(!diagram || updating)return;
        auto next=plan.p;
        for(auto it=controls.cbegin();it!=controls.cend();++it) {
            const auto& v=it.value();
            if(!v.numeric || text(v.spec->group)!=activeGroup || !relevant(*v.spec,plan.study,plan.p))continue;
            double raw=0;QString why;
            if(!parsePhysicalValue(v.numeric->text(),v.unit.symbol.isEmpty()?"1":v.unit.symbol,raw,why)
                || !std::isfinite(raw) || raw/v.unit.multiplier<v.spec->minSI || raw/v.unit.multiplier>v.spec->maxSI) {
                diagram->invalid("请检查"+text(v.spec->title)+"及单位。");return;
            }
            next.*(v.spec->member)=raw/v.unit.multiplier;
        }
        if(activeGroup=="道面")diagram->showRoad(deckProfile(next,0));
        else diagram->showTire(tireView(next,next.radius_m,true));
    }
    QPointer<QDialog> viewer;
    std::shared_ptr<std::atomic_bool> stop;
    Snapshot current,previous,lastGood;
    bool updating=false,invalidDocument=false;
    QString activeGroup;
    QPushButton* button(QString label,QString id, std::function<void()> f) {
        auto* b=new QPushButton(label);
        b->setMinimumWidth(0);
        b->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
        b->setObjectName(id);
        connect(b,&QPushButton::clicked,this,std::move(f));
        return b;
    }
    void message(const QString& msg,bool error=false) {
        status->setText(msg);status->setToolTip(msg);
        status->setStyleSheet(error?QStringLiteral("color:#b53726;"):QString());
        commands->setRowVisible(status,!msg.isEmpty());
        if(!msg.isEmpty()){commands->setExpanded(true);reveal(status);}
    }
    bool validOwner() {
        if(activeMeasurementModel()!=model){message("已切换工程，请重新打开航空试验。",true);return false;}
        if(invalidDocument){message("原方案格式无法识别，未覆盖工程中的航空数据。",true);return false;}
        if(measurementDocument().root.value("aircraft")!=original) {
            message("工程中的航空方案已更改，请重新打开后再操作。",true);return false;
        }
        return true;
    }
    void closeView() {
        if(viewer) {viewer->close();viewer=nullptr;}
    }
    void invalidate() {
        if(updating)return;
        closeView();
        current.reset();previous.reset();see->setEnabled(false);
        if(!invalidDocument)message({});
    }
    void refreshFields() {
        if(updating)return;
        const bool changed=activeGroup!=group->currentText();
        activeGroup=group->currentText();
        for(auto it=diagrams.begin();it!=diagrams.end();++it)it.value()->setVisible(it.key()==activeGroup);
        if(changed && fieldsArea)fieldsArea->verticalScrollBar()->setValue(0);
        for(auto it=groups.begin();it!=groups.end();++it)it.value()->setVisible(it.key()==activeGroup);
        auto* box=groups.value(activeGroup);
        if(!box)return;
        box->setExpanded(true);
        for(const auto& v:controls) {
            if(text(v.spec->group)==activeGroup)
                box->setRowVisible(v.holder,relevant(*v.spec,plan.study,plan.p));
        }
        refreshDiagram();box->refreshLayout();
        head->setRowVisible(arrangement,plan.study==Study::Trim||plan.study==Study::Landing||plan.study==Study::Taxi);
    }
    void switchStudy(Study t,const QString& preferred={}) {
        const bool restore=updating;
        updating=true;
        plan.study=t;
        study->setCurrentIndex(study->findData(int(t)));
        group->clear();
        for(const auto& f:fields())if(f.applies(t) && group->findText(text(f.group))<0)
            group->addItem(text(f.group));
        group->setCurrentIndex(std::max(0,group->findText(preferred.isEmpty()?initialGroup(t):preferred)));
        compact(group);
        updating=restore;
        refreshFields();
    }
    void loadValues(const Plan& next) {
        updating=true;
        plan=next;
        for(auto it=controls.begin();it!=controls.end();++it) {
            auto& v=it.value();
            const double x=plan.p.*(v.spec->member);
            if(v.selection)v.selection->setCurrentIndex(int(x));
            else {v.numeric->setText(v.unit.format(x,15));v.numeric->setStyleSheet({});}
        }
        arrangement->setCurrentIndex(0);
        updating=false;
        switchStudy(plan.study);
        invalidate();
    }
    void fieldError(const QString& key,const QString& problem) {
        auto it=controls.find(key);
        if(it!=controls.end()) {
            group->setCurrentText(text(it->spec->group));
            auto* v=it->numeric;
            if(v) {
                v->setStyleSheet("QLineEdit {border:1px solid #b53726;}");
                v->setFocus();v->selectAll();reveal(v);
            }
        }
        message(problem,true);
    }
    bool collect() {
        if(!validOwner())return false;
        Parameters next=plan.p;
        for(const auto& f:fields()) {
            if(!relevant(f,plan.study,plan.p))continue;
            const auto key=text(f.key);
            auto& v=controls[key];
            if(!v.numeric)continue;
            QString error;
            double value=0;
            if(v.numeric->text().trimmed().isEmpty()){
                fieldError(key,"请输入"+text(f.title)+"。");return false;
            }
            if(!parsePhysicalValue(v.numeric->text(),v.unit.symbol.isEmpty()?"1":v.unit.symbol,value,error)) {
                fieldError(key,text(f.title)+"　"+error);return false;
            }
            value/=v.unit.multiplier;
            if(!std::isfinite(value)||value<f.minSI||value>f.maxSI||(f.integer()&&value!=std::floor(value))) {
                const QString why=f.integer()?"须为整数，范围 ":"允许范围 ";
                fieldError(key,text(f.title)+why+v.unit.format(f.minSI)+" 至 "+v.unit.format(f.maxSI)+" "+v.unit.label());
                return false;
            }
            next.*(f.member)=value;
        }
        const auto e=validate(plan.study,next);
        if(e){fieldError(text(e.key),text(e.message));return false;}
        plan.p=next;
        return true;
    }
    void applyPlan(bool close) {
        if(!collect())return;
        auto live=measurementDocument();
        auto next=plan.encode();
        live.root.insert("aircraft",next);
        QPointer<Panel> self(this);
        commitTrialEdit(model,live,"航空试验");
        if(!self)return;
        original=next;
        if(close)dismiss();
        else message("航空方案已应用。");
    }
    void planFile(bool write) {
        if(write&&!collect())return;
        const auto path=write?
            QFileDialog::getSaveFileName(this,"保存航空方案",text(studyTitle(plan.study))+".aircraft.json",
                planFilter(),nullptr,QFileDialog::DontUseNativeDialog):
            QFileDialog::getOpenFileName(this,"载入航空方案",exampleDirectory(),planFilter(),nullptr,
                QFileDialog::DontUseNativeDialog);
        if(path.isEmpty()||!isVisible()||!validOwner())return;
        QString error;
        if(write) {
            if(!savePlan(path,plan,error)){message(error,true);return;}
        } else {
            Plan next;
            if(!loadPlan(path,next,error)){message(error,true);return;}
            loadValues(next);
        }
        message((write?"已保存 ":"已载入 ")+QFileInfo(path).fileName());
    }
    void showResults() {
        if(!current||current->result.rows.empty()||!validOwner()||!mainWindow)return;
        if(viewer){viewer->showNormal();viewer->raise();return;}
        viewer=inspect(mainWindow,current,previous);
    }
    void busy(bool on) {
        head->setEnabled(!on);for(auto* box:groups)box->setEnabled(!on);
        for(auto* b:{run,accept,apply,load,save})b->setEnabled(!on);
        see->setEnabled(!on && bool(current));
        cancel->setText(on?"停止":"取消");
    }
    void compute() {
        if(stop||!collect())return;
        closeView();
        current.reset();previous.reset();
        busy(true);message("正在计算…");
        const auto snapshot=plan;
        auto token=std::make_shared<std::atomic_bool>(false);stop=token;
        auto* worker=new QFutureWatcher<Snapshot>(this);
        connect(worker,&QFutureWatcher<Snapshot>::finished,this,[this,worker,token]{
            Snapshot result=worker->result();
            worker->deleteLater();
            if(token!=stop)return;
            stop.reset();busy(false);
            if(!isVisible()||!validOwner())return;
            if(!result){message("计算未生成结果。",true);return;}
            const auto& r=result->result;
            if(r.rows.empty()) {
                fieldError(text(r.issue.key),text(r.issue.message));return;
            }
            if(lastGood && lastGood->plan.study==result->plan.study && lastGood->plan.encode()!=result->plan.encode())
                previous=lastGood;
            current=result;
            if(r.complete)lastGood=result;
            see->setEnabled(true);
            message(r.complete?"计算完成　"+QString::number(qulonglong(r.rows.size()))+" 组数据":
                    "计算中止　"+text(r.issue.message),!r.complete);
            showResults();
        });
        worker->setFuture(QtConcurrent::run([snapshot,token]()->Snapshot {
            try {
                auto data=std::make_shared<Run>();data->plan=snapshot;
                data->result=motion::aircraft::solve(snapshot.study,snapshot.p,[token]{return token->load();});
                return data;
            } catch(...) {return {};}
        }));
    }
    void addInput(const Field& f) {
        const QString name=text(f.group),key=text(f.key);
        if(!groups.contains(name)) {
            auto* sectionBox=new Fold(name,fieldsArea->widget());
            groups.insert(name,sectionBox);
            inputs->addWidget(sectionBox);
            if(name=="轮胎" || name=="道面") {
                auto* diagram=new MxVehicleView::Diagram(Metrics::controlHeight(),name=="轮胎");
                diagram->setObjectName(name=="轮胎"?"mxAirTireDiagram":"mxAirRoadDiagram");
                diagram->setFixedHeight((name=="轮胎"?7:6)*Metrics::controlHeight());
                diagrams[name]=diagram;
                // 切换参数组时图随组变，滚动参数时保持图和试验按钮在视野内。
                static_cast<QVBoxLayout*>(layout())->insertWidget(1,diagram);
                diagram->hide();
            }
        }
        auto* box=groups[name];
        Input input;
        input.spec=&f;input.unit=display(f.key,f.unit);
        auto list=choices(f);
        if(!list.isEmpty()) {
            auto* combo=new QComboBox;
            input.holder=input.selection=combo;
            combo->addItems(list);combo->setObjectName("mxAir_"+key);
            connect(combo,qOverload<int>(&QComboBox::currentIndexChanged),this,[this,member=f.member](int choice) {
                if(updating)return;
                plan.p.*member=choice;
                invalidate();refreshFields();
            });
        } else {
            auto* n=new QLineEdit;
            input.numeric=n;
            n->setObjectName("mxAir_"+key);n->setAccessibleName(text(f.title));
            n->setMinimumWidth(0);n->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Fixed);
            n->setToolTip(text(f.title)+"　"+input.unit.format(f.minSI)+" 至 "+input.unit.format(f.maxSI)+" "+input.unit.label());
            auto* holder=new QWidget;
            holder->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Preferred);
            auto* row=new QHBoxLayout(holder);
            row->setContentsMargins(0,0,0,0);row->setSpacing(Metrics::rowGap());
            row->addWidget(n,1);
            if(!input.unit.symbol.isEmpty())row->addWidget(new QLabel(input.unit.label()));
            input.holder=holder;
            connect(n,&QLineEdit::textChanged,this,[this,n,key]{
                if(updating)return;
                n->setStyleSheet({});invalidate();refreshDiagram();
                if((key=="frontCount"||key=="mainCount")&&arrangement->currentIndex()) {
                    const QSignalBlocker block(arrangement);arrangement->setCurrentIndex(0);
                }
            });
        }
        controls.insert(key,input);
        box->addRow(text(f.title),input.holder);
    }
    void resizeEvent(QResizeEvent* event) override {
        PropertyDock::resizeEvent(event);
        // 短屏预留三行常调参数，较高窗口恢复完整轮廓。
        const int unit=Metrics::controlHeight();
        for(auto it=diagrams.cbegin();it!=diagrams.cend();++it) {
            const int available=event->size().height()-16*unit;
            const bool wheel=it.key()=="轮胎";
            const int h=qBound(wheel?11*unit/2:5*unit,available,(wheel?7:6)*unit);
            if(it.value()->maximumHeight()!=h)it.value()->setFixedHeight(h);
        }
    }
    void hideEvent(QHideEvent* event) override {
        if(stop)stop->store(true);
        closeView();
        PropertyDock::hideEvent(event);
    }
public:
    Panel(Context& ctx):PropertyDock("航空试验","mxAirPanel"),model(ctx.model),mainWindow(ctx.parent->window()),
        original(ctx.doc.root.value("aircraft")) {
        head=section("航空试验");
        study=new QComboBox;study->setObjectName("mxAirStudy");
        for(int i=0;i<=int(Study::DoorCycle);++i)study->addItem(text(studyTitle(Study(i))),i);
        head->addRow("试验类型",study);
        arrangement=new QComboBox;arrangement->setObjectName("mxAirLayout");
        arrangement->addItems({"自定义","单前轮 · 每侧双轮","双前轮 · 每侧双轮","双前轮 · 每侧四轮","双前轮 · 每侧六轮"});
        head->addRow("轮组模板",arrangement);
        group=new QComboBox;group->setObjectName("mxAirGroup");head->addRow("参数组",group);
        connect(study,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int i){
            if(updating||i<0)return;
            if(!collect()) {QSignalBlocker b(study);study->setCurrentIndex(int(plan.study));return;}
            invalidate();switchStudy(Study(study->itemData(i).toInt()));
        });
        connect(group,qOverload<int>(&QComboBox::currentIndexChanged),this,[this]{refreshFields();});
        connect(arrangement,qOverload<int>(&QComboBox::currentIndexChanged),this,[this](int i){
            if(i<1||updating)return;
            updating=true;
            controls["frontCount"].numeric->setText(i==1?"1":"2");
            controls["mainCount"].numeric->setText(QString::number(std::max(2,2*(i-1))));
            updating=false;
            group->setCurrentText("支承布置");invalidate();
        });
        fieldsArea=new QScrollArea(this);
        fieldsArea->setObjectName("mxAirInputs");
        fieldsArea->setFrameShape(QFrame::NoFrame);
        fieldsArea->setWidgetResizable(true);
        fieldsArea->setSizePolicy(QSizePolicy::Ignored,QSizePolicy::Expanding);
        fieldsArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        fieldsArea->setMinimumHeight(3*Metrics::controlHeight());
        auto* container=new QWidget;
        inputs=new QVBoxLayout(container);
        inputs->setSpacing(Metrics::rowGap());
        inputs->setContentsMargins(0,0,0,0);
        inputs->setSizeConstraint(QLayout::SetMinAndMaxSize);
        inputs->setAlignment(Qt::AlignTop);
        fieldsArea->setWidget(container);
        layout()->addWidget(fieldsArea);
        for(const auto& f:fields())addInput(f);
        commands=section("试验与文件");
        run=button("计算","mxAirRun",[this]{compute();});
        see=button("查看结果","mxAirShow",[this]{showResults();});
        commands->addRow(line({run,see},true));
        load=button("载入方案","mxAirLoad",[this]{planFile(false);});
        save=button("另存方案","mxAirSave",[this]{planFile(true);});
        commands->addRow(line({load,save},true));
        status=messageWidget();
        accept=button("确定","mxAirAccept",[this]{applyPlan(true);});
        apply=button("应用","mxAirApply",[this]{applyPlan(false);});
        cancel=button("取消","mxAirCancel",[this]{if(stop) stop->store(true);else dismiss();});
        commands->addRow(line({accept,apply,cancel},true));
        Plan initial;
        QString error;
        if(!original.isUndefined() && (!original.isObject()||!Plan::read(original.toObject(),initial,error)))
            invalidDocument=true;
        loadValues(initial);
        if(invalidDocument) {
            message(error.isEmpty()?"工程中的航空方案格式无效。":error,true);
            for(auto* b:{run,accept,apply,load,save})b->setEnabled(false);
        }
        present(false,fieldsArea);
    }
    QLabel* messageWidget() {return PropertyDock::message(commands,"mxAirStatus");}
    bool owns(Model* other) const {return isVisible()&&other==model;}
    void navigate(const QString& command){
        if(stop||invalidDocument)return;
        if(command=="aircraft:report"){
            if(current)showResults();else compute();
            return;
        }
        Study selected;
        if(!findStudy(command.section(':',1,1).toStdString(),selected))return;
        const QString groupName=command.section(':',2,2);
        if(selected!=plan.study) {
            if(!collect())return;
            invalidate();
        }
        switchStudy(selected,groupName);
    }
    ~Panel() override {
        if(stop)stop->store(true);
        closeView();
    }
};
}  // namespace
void open(Context& ctx,const QString& command) {
    if(!opened||!opened->owns(ctx.model))opened=new Panel(ctx);
    if(opened)opened->navigate(command);
}
}  // namespace Air
void openAircraft(Context& ctx,const QString& command) {Air::open(ctx,command);}
}  // namespace MxMotionExt::Trial
