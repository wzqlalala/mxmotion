#pragma once
#pragma execution_character_set("utf-8")
#include "NativeActionSequence.h"
#include <QApplication>
#include <QDialog>
#include <QPushButton>
#include <QComboBox>
#include <QTimer>
#include <QTableWidget>
#include <QJsonDocument>
#include <cmath>

namespace MxTests {
template<class BridgeT,class Window,class Solve,class Report>
void actionParity(Window& window,const QDir& out,QTimer& guard,MotionOcc::NativeMotionDocument base,
                  QJsonObject vectorLoad,Solve solve,Report test)
{
    using namespace MotionOcc;
    using Doc=NativeMotionDocument;
    auto* wb=window.motionWorkbench();
    if (!wb) {test("动作时序环境",false,{});return;}
    auto change=[](Doc d,QJsonArray a,bool kinematic=false) {
        auto scenario=d.entity("scenarios",0);
        scenario["stepSize"]=.017;
        scenario["actionSequence"]=a;
        if (kinematic) scenario["analysisType"]="Kinematic";
        BridgeT::upsertEntity(d,"scenarios",scenario);
        return d;
    };
    auto original=base.entity("scenarios",0)["actionSequence"].toArray();
    auto pin=original.at(0).toObject();
    auto hinge=original.at(1).toObject();
    const auto same=[](double a,double b){return std::abs(a-b)<1.e-8;};
    const auto detail=[](const RigidResult& r) {
        return QString::fromUtf8(QJsonDocument(r.events).toJson(QJsonDocument::Compact));
    };
    const auto state=[](const RigidResult& r,int id) {
        for (const auto& c:r.channels) if (c.sourceType=="actions" && c.sourceId==id && c.variable=="ActionState" &&
            !c.values.empty() && c.values.size()==r.frames.size()) return c.values.back();
        return -1.;
    };
    const auto at=[](const RigidResult& r,int id,const char* action) {
        for(const auto& v:r.events) {
            const auto e=v.toObject();
            if(e["actionId"].toInt(-1)==id && e["event"].toString()==action)
                return e["time"].toDouble(-1.);
        }
        return -1.;
    };
    pin["start"]=.2;
    hinge["timeout"]=.2;
    for (bool pinFirst:{true,false}) {
        pin["id"]=pinFirst?1:2;
        hinge["id"]=pinFirst?2:1;
        RigidResult r;
        const bool ok=solve(change(base,pinFirst?QJsonArray{hinge,pin}:QJsonArray{pin,hinge}),r);
        test(pinFirst?"先读启动再读超时，整组不启动":"先读超时再读启动，整组不启动",
            ok && r.termination==ResultTermination::SequenceTimeout && !r.frames.empty() && same(r.frames.back().seconds,.2)
            && r.events.size()==1 && same(at(r,hinge["id"].toInt(),"超时"),.2) && state(r,pin["id"].toInt())==0.,detail(r));
        auto ev=r.events.isEmpty()?QJsonObject():r.events.last().toObject();
        test("未执行的相对目标保留 45°，指令保持 15°",same(ev["target"].toDouble(),45.) &&
            same(ev["command"].toDouble(),15.) && ev["reason"].toString().contains("超时"),detail(r));
    }
    auto other=hinge;
    other["id"]=2;other["driveId"]=0;other["name"]="等待退锁";
    RigidResult both;
    const bool solved=solve(change(base,{other,hinge}),both);
    test("同一帧两项等待同时超时",solved && both.termination==ResultTermination::SequenceTimeout &&
        both.events.size()==2 && state(both,1)==3. && state(both,2)==3. &&
        same(at(both,1,"超时"),.2) && same(at(both,2,"超时"),.2),detail(both));
    pin=original[0].toObject();hinge=original[1].toObject();
    for(bool relative:{true,false}) {
        auto extra=pin;extra["id"]=3;extra["trigger"]="After";extra["afterId"]=1;
        extra["expectedStart"]=2.;extra["target"]=20.;extra["relative"]=relative;
        RigidResult r;
        const bool ok=solve(change(base,{extra,pin}),r);
        const auto e=r.events.isEmpty()?QJsonObject():r.events.last().toObject();
        test(relative?"起点冲突保留相对目标":"起点冲突保留绝对目标",ok &&
            r.termination==ResultTermination::ConstraintConflict && e["event"]=="起点冲突" &&
            same(e["command"].toDouble(),10.) && same(e["target"].toDouble(),relative?30.:20.),detail(r));
    }
    const auto edit=[&](Doc d,QString name,bool sample,bool vector) {
        wb->applyMotionDocumentDirect(d);
        guard.stop();
        bool inspected=false;
        QString why;
        QTimer show,close;
        show.setSingleShot(true);
        QObject::connect(&show,&QTimer::timeout,&window,[&] {
            auto* dlg=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if (!dlg) return;
            auto* table=dlg->findChild<QTableWidget*>("mxActionTable");
            auto* ok=dlg->findChild<QPushButton*>("mxSaveSequence");
            if (!table || !ok || table->currentRow()!=1) {dlg->reject();return;}
            inspected=true;
            if(sample) {
                auto* cap=dlg->findChild<MxFunctions::mCalcLineEdit*>("mxActionSample");
                test("运动学时序允许条件补采",cap && cap->isEnabled(),{});
                if(cap && cap->isEnabled())cap->setValue(.005);
            }
            if(vector) {
                QComboBox* component=nullptr;
                for(auto* c:dlg->findChildren<QComboBox*>())
                    if(c->findData("Magnitude")>=0 && c->findData("X")>=0) component=c;
                test(name+" 有分量选择",component && component->isVisible(),component?component->currentText():QString());
            }
            if (name=="ForceI") {
                using Field=MxFunctions::mCalcLineEdit;
                auto* measure=dlg->findChild<QComboBox*>("mxActionMeasure");
                auto* unit=dlg->findChild<QComboBox*>("mxActionConditionUnit");
                auto* t=dlg->findChild<QComboBox*>("mxActionTrigger");
                auto* force=dlg->findChild<Field*>("mxActionThreshold");
                auto* drive=dlg->findChild<QComboBox*>("mxActionDrive");
                auto* goal=dlg->findChild<Field*>("mxActionTarget");
                auto* status=dlg->findChild<QLabel*>("mxSequenceStatus");
                if (!force || !measure || !unit || !t || !drive || !goal || !status) {
                    test("时序量纲输入控件",false,{});
                } else {
                    measure->setCurrentIndex(measure->findData(12));
                    const bool isolated=force->text().isEmpty() && status->text().contains("重新输入");
                    force->setExpression("6[mm]");
                    measure->setCurrentIndex(measure->findData(93));
                    bool kept=same(force->value(),3.);
                    measure->setCurrentIndex(measure->findData(12));
                    kept=kept && same(force->value(),6.);
                    measure->setCurrentIndex(measure->findData(93));
                    test("力与长度阈值独立，切回保留已填数值",isolated && kept && same(force->value(),3.),force->text());
                    t->setCurrentIndex(t->findData("Formula"));unit->setCurrentText("N");
                    unit->setCurrentText("k");unit->setCurrentText("kN");
                    const bool kn=same(force->value(),.003);
                    unit->setCurrentText("N");
                    test("公式单位编辑过程中保留 3 N 与 0.003 kN",kn && same(force->value(),3.),force->text());
                    t->setCurrentIndex(t->findData("AtLeast"));
                    drive->setCurrentIndex(drive->findData(0));
                    const bool clear=goal->text().isEmpty() && !goal->isValid();
                    goal->setValue(88.);
                    drive->setCurrentIndex(drive->findData(1));
                    test("角度目标切至直线行程不挪用数值，切回仍为原始角度",clear && same(goal->value(),30.),goal->text());
                }
            }
            dlg->grab().save(out.filePath(name+".png"));
            ok->click();
            if(auto* s=dlg->findChild<QLabel*>("mxSequenceStatus")) why=s->text();
        });
        QObject::connect(&close,&QTimer::timeout,&window,[]{if(auto* w=QApplication::activeModalWidget())w->close();});
        show.start(140);close.start(3200);
        wb->openActionSequence(0,2);
        show.stop();close.stop();guard.start(350);
        test(name+" 定位并保存",inspected,why);
        return wb->motionDocument();
    };
    auto next=hinge;
    next["trigger"]="Time";next["afterId"]=1;next["timeBase"]="Local";next["start"]=.1;
    auto d=edit(change(base,{pin,next}),"前序延时",false,false);
    auto a=d.entity("scenarios",0)["actionSequence"].toArray()[1].toObject();
    RigidResult r;
    const auto done=solve(d,r);
    test("编辑前置定时动作后仍等待退锁再延时",a["afterId"]==1 && a["timeBase"]=="Local" &&
        done && same(at(r,2,"启动"),.6),detail(r));
    next["timeBase"]="Global";
    d=edit(change(base,{pin,next}),"全局门限",false,false);
    RigidResult g;
    const bool global=solve(d,g);
    test("全局最早时刻已过仍然等待前序完成",global && same(at(g,2,"启动"),.5),detail(g));
    pin["target"]=-10.;
    next=hinge;next["component"]="Mag";next["threshold"]=8.;
    d=edit(change(base,{pin,next}),"旧版模值",false,true);
    a=d.entity("scenarios",0)["actionSequence"].toArray()[1].toObject();
    RigidResult m;
    const bool mag=solve(d,m);
    test("沿负方向退锁按模值触发",mag && (a["component"]=="Mag" || a["component"]=="Magnitude") &&
        m.complete() && at(m,2,"启动")>0. && at(m,2,"启动")<.51,detail(m));
    pin=original[0].toObject();
    vectorLoad["forceFunction"]="5[N]";
    auto v=base;
    BridgeT::upsertEntity(v,"scalarForces",vectorLoad);
    for(auto variable:{"ForceI","TorqueJ"}) {
        BridgeT::upsertEntity(v,"sensors",{{"id",93},{"name","受力端"},{"sensorType","Output"},{"enabled",true},
            {"sourceType","scalarForces"},{"sourceId",4},{"variable",variable},{"componentMode","Magnitude"}});
        next=hinge;next["sensorId"]=93;next["component"]="Z";next["threshold"]=3.;
        d=edit(change(v,{pin,next}),variable,false,true);
        a=d.entity("scenarios",0)["actionSequence"].toArray()[1].toObject();
        test(QString(variable)+" Z 向不被测量默认模值替代",a["component"]=="Z",
            QString::fromUtf8(QJsonDocument(a).toJson(QJsonDocument::Compact)));
    }
    next=hinge;
    next["trigger"]="Formula";
    next["conditionUnit"]="N";
    next["condition"]="table_strict(tau,[s],[N],0,0,0.003,0,0.005,4,0.006,0,0.1,0)";
    next["afterId"]=1;
    next["timeBase"]="Local";
    next["start"]=.003;
    next["threshold"]=3.;
    next["timeout"]=.05;
    next.remove("sensorId");
    auto k=change(base,{pin,next},true);
    RigidResult before;
    const bool missed=solve(k,before);
    test("17 ms 常规步长错过短脉冲",missed && before.termination==ResultTermination::SequenceTimeout,detail(before));
    d=edit(k,"条件补采",true,false);
    RigidResult rK;
    const bool ran=solve(d,rK);
    test("运动学 5 ms 补采命中 0.508 s，保留 0.510 s 常规输出",
        ran && same(d.entity("scenarios",0)["eventSampleStep"].toDouble(),.005) &&
        rK.complete() && same(at(rK,2,"启动"),.508) &&
        std::any_of(rK.frames.cbegin(),rK.frames.cend(),[&](const auto& f){return same(f.seconds,.510);}),
        detail(rK)+rK.diagnostics.join(' ').right(120));
    auto invalid=next;invalid["afterId"]="1";
    const auto bad=change(base,{pin,invalid});
    QString message;
    const bool rejected=!validateActionSequence(bad,bad.entity("scenarios",0),message);
    test("非法前置编号不得变成无前置动作",rejected,message);
    guard.start(350);
}
} // namespace MxTests
