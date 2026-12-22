#pragma once
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QKeyEvent>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QTimer>
#include <QFocusEvent>
#include <QTableWidget>
#include <functional>
#include "MotionMeasurementPanels.h"
#include "MotionPanelHub.h"
#include "MotionJsonBridge.h"

namespace MxMotionExt::Trial {
using ControlVerdict=std::function<void(bool,QString,QString)>;
using ControlShot=std::function<void(QWidget*,QString)>;

// 只作用于隔离联试窗口和本次工作目录，工程文件的原件保持只读。
inline void checkSavedControls(QWidget* main,ModelData::mModelData* model,MotionModelRecord& rec,
                               int index,int scenarioId,const QDir& out,const ControlVerdict& test,
                               const ControlShot& shot,const std::function<void(int)>& wait) {
    using namespace MotionOcc;
    auto* hub=MotionPanelHub::instance();
    // 以同步后的当前文档为对照，排除首次打开面板时整理运动体绑定的影响。
    const auto original=index==18?measurementDocument():rec.extDoc;
    auto reopen=[&](QString name,QString& error) {
        hub->uneditAll(true);
        const auto file=out.filePath(name+".motion.json");
        NativeMotionDocument doc;
        if(!writeNativeMotionDocument(file,rec.extDoc,error,false) ||
           !readNativeMotionDocument(file,doc,error) ||
           doc.root.value("motionData")!=rec.extDoc.root.value("motionData"))return false;
        return loadDocumentIntoRecord(doc,model,rec,&error);
    };
    if(index==18) {
        bool separate=false,restore=false;
        QString status;
        QObject guard;
        QTimer::singleShot(100,&guard,[&] {
            auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if(!d)return;
            auto* drive=d->findChild<QComboBox*>("mxActionDrive");
            auto* goal=d->findChild<QLineEdit*>("mxActionTarget");
            auto* tol=d->findChild<QLineEdit*>("mxActionTolerance");
            auto* rows=d->findChild<QTableWidget*>("mxActionTable");
            auto* info=d->findChild<QLabel*>("mxSequenceStatus");
            if(drive && goal && tol && info && rows && rows->rowCount()==8) {
                rows->setCurrentCell(0,0);
                const int from=drive->currentIndex();
                const QString originalGoal=goal->text(),originalTol=tol->text();
                for(int i=0;i<drive->count();++i)
                    if(original.entity("drives",drive->itemData(i).toInt())["motionType"]=="Rotation"){
                        drive->setCurrentIndex(i);break;
                    }
                status=info->text();
                separate=from!=drive->currentIndex() && originalGoal.toDouble()==65. &&
                    goal->text().isEmpty() && tol->text().isEmpty() && status.contains("重新输入");
                goal->insert("14");tol->insert("0.08");drive->setCurrentIndex(from);
                restore=goal->text()==originalGoal && tol->text()==originalTol &&
                    rows->item(3,2) && rows->item(3,2)->text().contains("+ 0.02 s") &&
                    rows->item(2,2) && rows->item(2,2)->text().contains("最早 0.3 s");
            }
            d->reject();
        });
        hub->openActionSequence(scenarioId);
        const bool unmodified=original.root==rec.extDoc.root;
        if(!unmodified)for(const auto& key:rec.extDoc.root.keys())
            if(original.root.value(key)!=rec.extDoc.root.value(key))status+=" 变化项 "+key;
        test(separate && restore && unmodified,"19 驱动切换、位置与转角、局部和全局延时",
             QString("量纲隔离 %1，恢复与时刻 %2，取消未修改 %3。").arg(separate).arg(restore).arg(unmodified)+status);
        return;
    }
    if(index==1) {
        auto doc=original;
        auto scene=doc.entity("scenarios",scenarioId);
        const auto a=scene["actionSequence"].toArray();
        if(a.size()!=2){test(false,"02 条件采样","需要退锁和展开两个动作。");return;}
        auto hinge=a.at(1).toObject();
        hinge["trigger"]="Formula";hinge["conditionUnit"]="N";hinge["timeBase"]="Local";
        hinge["condition"]="table_strict(tau,[s],[N],0,0,0.003,0,0.005,4,0.006,0,0.1,0)";
        hinge["afterId"]=1;hinge["start"]=.003;hinge["threshold"]=3.;hinge["timeout"]=.05;
        hinge.remove("sensorId");
        scene["actionSequence"]=QJsonArray{a.at(0),hinge};
        scene["analysisType"]="Kinematic";scene["stepSize"]=.017;scene["eventSampleStep"]=0.;
        replaceMeasurementRow(doc,"scenarios",scene);
        const QJsonObject actionReq{{"requestId",21},{"sourceType","actions"},{"sourceId",1},
            {"sourceName","退锁"},{"variable","ActionState"},{"component",0},{"visible",true}};
        const QJsonObject driveReq{{"requestId",22},{"sourceType","drives"},{"sourceId",1},
            {"variable","ImposedValue"},{"component",0},{"visible",true}};
        scene["curveRequests"]=QJsonArray{actionReq,driveReq};
        replaceMeasurementRow(doc,"scenarios",scene);
        auto wrong=doc;
        auto displaced=scene;
        displaced["actionSequence"]=QJsonArray{};
        replaceMeasurementRow(wrong,"scenarios",displaced);
        QString issue;
        test(!validateNativeMotionDocument(wrong,issue) && issue.contains("所属方案"),
             "02 拒绝指向其他方案或同号驱动的动作状态",issue);
        commitTrialEdit(model,doc,"短脉冲条件");
        auto run=[&](RigidResult& r,QString& error) {
            NativeMotionInput input;
            if(!prepareBaseNativeMotion(model,rec,scenarioId,input,error))return false;
            solveNativeMotion(input,r,error);
            return !r.frames.empty();
        };
        RigidResult before,after;
        QString detail;
        const bool missed=run(before,detail) && before.termination==ResultTermination::SequenceTimeout;
        test(missed,"02 运动学常规步长 17 ms 错过脉冲",detail);
        detail.clear();
        bool editor=false,units=false,accepted=false;
        QObject guard;
        QTimer::singleShot(100,&guard,[&] {
            auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
            if(!d)return;
            auto* sample=d->findChild<QLineEdit*>("mxActionSample");
            auto* save=d->findChild<QPushButton*>("mxSaveSequence");
            auto* status=d->findChild<QLabel*>("mxSequenceStatus");
            auto* rows=d->findChild<QTableWidget*>("mxActionTable");
            editor=sample && sample->isEnabled() && save && status && rows;
            if(editor) {
                rows->setCurrentCell(1,0);
                sample->setFocus();sample->selectAll();sample->insert("5[mm]");save->click();
                units=d->isVisible() && status->text().contains("单位");
                if(d->isVisible()) {
                    sample->selectAll();sample->insert("5[ms]");
                    wait(35);shot(d,"02-condition-sample");
                    save->click();accepted=d->result()==QDialog::Accepted;
                }
                detail=status->text();
            }
            if(d->isVisible())d->reject();
        });
        hub->openActionSequence(scenarioId);
        const bool stored=accepted && reopen("02-condition",detail) &&
            std::abs(rec.extDoc.entity("scenarios",scenarioId)["eventSampleStep"].toDouble()-.005)<1.e-12;
        test(editor && units && stored,"02 运动学条件采样量纲和重开",
            QString("控件 %1，拒绝长度 %2，保存 %3。").arg(editor).arg(units).arg(stored)+detail);
        const auto restored=rec.extDoc.entity("scenarios",scenarioId).value("curveRequests").toArray();
        test(stored && restored.size()==2 && restored.at(0).toObject()["sourceType"]=="actions" &&
            restored.at(0).toObject()["variable"]=="ActionState" && restored.at(0).toObject()["sourceId"]==1 &&
            restored.at(1).toObject()["sourceType"]=="drives" && restored.at(1).toObject()["sourceId"]==1,
            "02 同号动作与驱动曲线保存重开",QString::fromUtf8(QJsonDocument(restored).toJson(QJsonDocument::Compact)));
        detail.clear();
        const bool solved=stored && run(after,detail) && after.complete();
        bool regular=false,pulse=false;
        for(const auto& f:after.frames) if(std::abs(f.seconds-.510)<1.e-8)regular=true;
        for(const auto& ev:after.events) {
            const auto e=ev.toObject();
            if(e["event"]=="启动" && e["actionId"]==2 && std::abs(e["time"].toDouble()-.508)<1.e-8)pulse=true;
        }
        test(solved && regular && pulse,"02 运动学补采 0.508 s 与原输出 0.510 s",
            QString("常规帧 %1，脉冲 %2。").arg(regular).arg(pulse)+detail+
            QString::fromUtf8(QJsonDocument(after.events).toJson(QJsonDocument::Compact)));
    }
    if(index==0) {
        auto doc=original;
        QJsonObject sensor{{"id",93},{"name","受力端 I"},{"sensorType","Output"},
            {"sourceType","scalarForces"},{"sourceId",4},{"variable","ForceI"},{"componentMode","Magnitude"}};
        replaceMeasurementRow(doc,"sensors",sensor);
        sensor["id"]=94;sensor["name"]="受力端 J 力矩";sensor["variable"]="TorqueJ";
        replaceMeasurementRow(doc,"sensors",sensor);
        auto scenario=doc.entity("scenarios",scenarioId);
        const QJsonObject action{{"id",1},{"driveId",0},{"name","受力后移动"},{"trigger","AtLeast"},
            {"sensorId",93},{"component","Z"},{"threshold",1.},{"duration",.05},{"timeout",.04},{"target",2.}};
        scenario["actionSequence"]=QJsonArray{action};
        scenario["sequenceEnabled"]=true;
        replaceMeasurementRow(doc,"scenarios",scenario);
        commitTrialEdit(model,doc,"测量分量测试");
        for(int pass=0;pass<2;++pass) {
            bool shown=false,stored=false,units=false,accepted=false;
            QString detail;
            QObject guard;
            QTimer::singleShot(100,&guard,[&] {
                auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if(!d)return;
                auto* part=d->findChild<QComboBox*>("mxActionComponent");
                auto* measure=d->findChild<QComboBox*>("mxActionMeasure");
                auto* level=d->findChild<QLineEdit*>("mxActionThreshold");
                auto* table=d->findChild<QTableWidget*>("mxActionTable");
                auto* trigger=d->findChild<QComboBox*>("mxActionTrigger");
                auto* amount=d->findChild<QComboBox*>("mxActionConditionUnit");
                auto* save=d->findChild<QPushButton*>("mxSaveSequence");
                auto* status=d->findChild<QLabel*>("mxSequenceStatus");
                if(part && measure && level && save && status && table && trigger && amount) {
                    shown=!part->isHidden() && part->currentData()=="Z" && measure->currentData().toInt()==93 &&
                          table->item(0,2) && table->item(0,2)->text().contains("S93.Z");
                    bool isolated=false,kept=false,converted=false;
                    const auto levelMatches=[&](double expected){
                        bool ok=false;const double x=level->text().toDouble(&ok);
                        return ok && std::abs(x-expected)<1.e-10;
                    };
                    if(!pass) {
                        measure->setCurrentIndex(measure->findData(12));
                        shown=shown && part->isHidden();
                        isolated=level->text().isEmpty() && status->text().contains("重新输入");
                        level->insert("6[mm]");
                        measure->setCurrentIndex(measure->findData(94));
                        shown=shown && !part->isHidden();
                        isolated=isolated && level->text().isEmpty();
                        level->selectAll();level->insert("0.003[N*m]");
                        measure->setCurrentIndex(measure->findData(93));
                        kept=levelMatches(1.);
                        measure->setCurrentIndex(measure->findData(12));
                        kept=kept && (level->text()=="6[mm]" || levelMatches(6));
                        measure->setCurrentIndex(measure->findData(94));
                        kept=kept && (level->text()=="0.003[N*m]" || levelMatches(3));
                        measure->setCurrentIndex(measure->findData(93));
                        trigger->setCurrentIndex(trigger->findData("Formula"));
                        amount->setCurrentText("N");
                        converted=levelMatches(1.);
                        amount->setCurrentText("k");
                        amount->setCurrentText("kN");
                        converted=converted && levelMatches(.001);
                        level->selectAll();level->insert("0.0025");
                        amount->setCurrentText("N");
                        converted=converted && levelMatches(2.5);
                        trigger->setCurrentIndex(trigger->findData("AtLeast"));
                        part->setCurrentIndex(part->findData("Z"));
                        test(isolated && kept && converted && levelMatches(2.5),"01 条件切换量纲与草稿",
                            QString("量纲隔离 %1，力、力矩与长度草稿 %2，N 与 kN 往返 %3，末值 %4。")
                            .arg(isolated).arg(kept).arg(converted).arg(level->text()));
                    }
                    level->setFocus();level->selectAll();level->insert("3[mm]");
                    save->click();
                    units=d->isVisible() && status->text().contains("单位");
                    level->selectAll();level->insert("0.003[kN]");
                    wait(35);
                    if(!pass)shot(d,"01-force-condition");
                    save->click();
                    accepted=d->result()==QDialog::Accepted;
                    detail=status->text();
                }
                if(d->isVisible())d->reject();
            });
            hub->openActionSequence(scenarioId);
            const auto a=rec.extDoc.entity("scenarios",scenarioId)["actionSequence"].toArray().first().toObject();
            stored=accepted && a["component"]=="Z" && a["sensorId"]==93 && std::abs(a["threshold"].toDouble()-3.)<1.e-10;
            const bool loaded=stored && reopen("01-condition",detail);
            test(shown && units && loaded,QString("01 时序力分量、阈值量纲及重开 %1").arg(pass+1),
                 QString("分量 %1，拒绝长度 %2，保存 %3，重开 %4。").arg(shown).arg(units).arg(stored).arg(loaded)+detail);
            if(!loaded)break;
        }
    }
    if(index==4)for(bool eha:{false,true}) {
        auto doc=original;
        const QString key=eha?"ehaActuators":"emaActuators",tag=eha?"EHA":"EMA";
        const QString speed=eha?"SpeedCommand":"VelocityServo";
        auto row=doc.entity("emaActuators",1);
        if(eha) {
            for(auto k:{"screwLead","gearRatio","inductanceMh","mechanicalEfficiency"})row.remove(k);
            row["name"]="电液作动器";row["pistonDiameter"]=70.;row["rodDiameter"]=40.;
            row["pumpDisplacementCcRev"]=4.5;row["rotorInertia"]=800.;
            auto data=doc.root["motionData"].toObject();data["emaActuators"]=QJsonArray{};
            auto sensors=data["sensors"].toArray();
            for(int n=0;n<sensors.size();++n) {
                auto s=sensors[n].toObject();
                if(s["id"]==81) {s["expression"]="EHA1_ControlSignal";sensors[n]=s;}
            }
            data["sensors"]=sensors;doc.root["motionData"]=data;
        }
        const QString position=row["commandExpression"].toString();
        const QJsonArray xs{0.,.001,.003},ys{130.,131.,132.5};
        row["commandTableX"]=xs;row["commandTableY"]=ys;
        replaceMeasurementRow(doc,key,row);
        commitTrialEdit(model,doc,"作动器控制模式测试");
        const auto active=[&]{return rec.extDoc.entity(key,1);};
        const auto record=[&](const QString& mode,const QString& command,bool table=false) {
            const auto a=active();
            return a["controlMode"]==mode && a["commandExpression"]==command &&
                a["commandTableX"].toArray()==(table?xs:QJsonArray{}) &&
                a["commandTableY"].toArray()==(table?ys:QJsonArray{});
        };
        for(int pass=0;pass<2;++pass) {
            hub->openEditExtendedEntity(key,1);
            wait(85);
            QPointer<QComboBox> mode;
            QPointer<QLineEdit> input,stroke;
            for(auto* w:QApplication::allWidgets()) {
                if(!w->isVisible())continue;
                if(w->objectName()=="mxActuatorControlMode")mode=qobject_cast<QComboBox*>(w);
                if(w->objectName()=="mxActuatorCommand")input=qobject_cast<QLineEdit*>(w);
                if(w->objectName()=="native_stroke")stroke=qobject_cast<QLineEdit*>(w);
            }
            if(!mode || !input || !stroke) {
                test(false,"05 "+tag+" 控制模式","指令输入框或控制模式不可见");break;
            }
            if(pass==0) {
                const auto actual=[&]{return active()["stroke"].toDouble();};
                QString path;
                const auto strokeEdit=[&](const QString& text,bool confirm,bool typed=false) {
                    stroke->setFocus();wait(10);
                    const bool focused=stroke->hasFocus();
                    if(!focused){QFocusEvent gain(QEvent::FocusIn,Qt::TabFocusReason);QApplication::sendEvent(stroke,&gain);}
                    int commits=0;
                    QObject guard;
                    QObject::connect(stroke,&QLineEdit::editingFinished,&guard,[&]{++commits;});
                    stroke->selectAll();
                    if(typed) {
                        for(auto ch:text) {
                            QKeyEvent key(QEvent::KeyPress,ch.toUpper().unicode(),Qt::NoModifier,QString(ch));
                            QApplication::sendEvent(stroke,&key);
                        }
                    }else stroke->insert(text);
                    const bool complete=stroke->text()==text;
                    if(confirm) {
                        QKeyEvent event(QEvent::KeyPress,Qt::Key_Return,Qt::NoModifier,"\r");
                        QApplication::sendEvent(stroke,&event);
                    }
                    const auto pre=stroke->text();
                    const bool modified=stroke->isModified();
                    if(!stroke->hasFocus()){QFocusEvent loss(QEvent::FocusOut,Qt::TabFocusReason);QApplication::sendEvent(stroke,&loss);}
                    mode->setFocus();wait(40);
                    path+=QString(" [%1→%2，焦点 %3 编辑 %4 完成 %5]").arg(pre,stroke->text()).arg(focused).arg(modified).arg(commits);
                    return complete;
                };
                const bool ok1=strokeEdit("0.30 m",true,true) && std::abs(actual()-300.)<1.e-8;
                const double first=actual();
                const bool ok2=strokeEdit("14[V]",false) && std::abs(actual()-300.)<1.e-8;
                const bool ok3=strokeEdit("11 xyz",true) && std::abs(actual()-300.)<1.e-8;
                const bool ok4=strokeEdit("0.32[m]",false) && std::abs(actual()-320.)<1.e-8;
                test(ok1 && ok2 && ok3 && ok4,"05 "+tag+" 总行程键入、错误量纲、未知单位与失焦提交",
                     QString("回车 %1 mm，拒绝电压 %2，拒绝未知单位 %3，移出焦点 %4 mm。")
                       .arg(first).arg(ok2).arg(ok3).arg(actual())+path);
            }
            for(auto* parent=input->parentWidget();parent;parent=parent->parentWidget())
                if(auto* area=qobject_cast<QScrollArea*>(parent))area->ensureWidgetVisible(input,5,28);
            auto select=[&](const QString& code) {
                if(!mode || !input)return false;
                mode->setCurrentIndex(mode->findData(code));wait(25);
                return mode && input && mode->currentData()==code && active()["controlMode"]==code;
            };
            QString trace;
            auto enter=[&](const QString& text) {
                if(!input || input->isReadOnly())return;
                input->setFocus();input->selectAll();
                if(text.isEmpty())input->backspace();else input->insert(text);
                QObject guard;
                int returnSignals=0,finishes=0;
                QObject::connect(input,&QLineEdit::returnPressed,&guard,[&]{++returnSignals;});
                QObject::connect(input,&QLineEdit::editingFinished,&guard,[&]{++finishes;});
                QKeyEvent keyPress(QEvent::KeyPress,Qt::Key_Return,Qt::NoModifier,"\r");
                QApplication::sendEvent(input,&keyPress);wait(35);
                const auto before=active()["commandExpression"].toString();
                mode->setFocus();wait(35);
                trace+=QString(" [%1 回车 %2 完成 %3，%4 → %5]").arg(text).arg(returnSignals).arg(finishes)
                        .arg(before,active()["commandExpression"].toString());
            };
            bool table=record("PositionServo",position,true) && input->isReadOnly() &&
                input->text().isEmpty() && input->placeholderText().contains("3");
            if(pass==0)shot(main,"05-"+tag+"-position");
            const bool switchV=select("VoltageCommand") && input && !input->isReadOnly() &&
                record("VoltageCommand",pass?"7.25[V]":"");
            if(pass==0)enter("7.25[V]");
            const bool volts=record("VoltageCommand","7.25[V]");
            const QString rate=eha?"8.5[rpm]":"8.5[mm/s]";
            const bool switchS=select(speed) && record(speed,pass?rate:"");
            if(pass==0)enter(rate);
            const bool speedOk=record(speed,rate);
            if(pass==0)shot(main,"05-"+tag+"-speed");
            const bool external=select("ExternalInverter") && !input->isVisible() && record("ExternalInverter","");
            const bool back=select("VoltageCommand") && record("VoltageCommand","7.25[V]") && input->text()=="7.25[V]";
            if(pass)enter("");
            const bool clear=!pass || record("VoltageCommand","");
            const bool positionOk=select("PositionServo") && record("PositionServo",position,true) && input->isReadOnly();
            QString issue;
            const bool open=positionOk && reopen("05-"+tag,issue);
            test(table && switchV && volts && switchS && speedOk && external && back && clear && open,
                QString("05 %1 指令、表格及切换重开 %2").arg(tag).arg(pass+1),
                QString("采样表 %1，电压 %2/%3，速度 %4/%5，外接 %6，恢复 %7，清空 %8，位置 %9，重开 %10。")
                .arg(table).arg(switchV).arg(volts).arg(switchS).arg(speedOk).arg(external).arg(back)
                .arg(clear).arg(positionOk).arg(open)+issue+trace);
            if(!open)break;
        }
        hub->uneditAll(true);
    }
    hub->uneditAll(true);
    commitTrialEdit(model,original,"恢复原工况");
}
}
