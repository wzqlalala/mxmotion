#pragma once
#pragma execution_character_set("utf-8")
#include "MotionWorkbench/MxMotionPlotDockWidget.h"
#include "MotionResultIdentity.h"
#include <QApplication>
#include <QComboBox>
#include <QPushButton>
#include <QTableView>
#include <QToolButton>
#include <QMenu>
#include <QTimer>
#include <QFile>
#include <QJsonDocument>

namespace MxTests {
template<class Bridge,class Window,class Report,class Wait>
void checkActionCurves(Window& window,MotionOcc::NativeMotionDocument base,
                       const QDir& out,Report test,Wait wait,QTimer& guard)
{
    using namespace MotionOcc;
    auto* wb=window.motionWorkbench();
    if(!wb){test("动作曲线工作台",false,{});return;}
    guard.stop();
    QString error;
    auto scene=base.entity("scenarios",0);
    scene["curveRequests"]=QJsonArray{};
    Bridge::upsertEntity(base,"scenarios",scene);
    auto second=scene;
    second["id"]=1;second["name"]="慢速收架";
    auto sequence=second["actionSequence"].toArray();
    auto action=sequence.at(0).toObject();
    action["name"]="慢速退锁";action["duration"]=.7;
    sequence[0]=action;second["actionSequence"]=sequence;
    const QJsonObject request{{"requestId",11},{"sourceType","actions"},{"sourceId",1},
        {"variable","ActionState"},{"component",0},{"visible",true}};
    auto drive=request;
    drive["sourceType"]="drives";drive["variable"]="ImposedValue";drive["requestId"]=12;
    second["curveRequests"]=QJsonArray{request,drive};
    Bridge::upsertEntity(base,"scenarios",second);
    auto wrong=second;
    wrong["actionSequence"]=QJsonArray{};
    auto bad=base;
    Bridge::upsertEntity(bad,"scenarios",wrong);
    const bool reject=!validateNativeMotionDocument(bad,error) && error.contains("所属方案");
    test("动作 1 不能退回同号驱动或其他方案",reject,error);
    syncActionCurveReferences(wrong,second);
    test("删除动作仅移除对应的状态请求",wrong["curveRequests"].toArray()==QJsonArray{drive},{});
    auto legacy=request;legacy["sourceType"]="drives";
    auto old=second;old["curveRequests"]=QJsonArray{legacy,drive};
    syncActionCurveReferences(old);
    auto fixed=old["curveRequests"].toArray();
    test("旧工程动作分类修复保留真实驱动",fixed.size()==2 && fixed[0].toObject()["sourceType"]=="actions" &&
         fixed[1].toObject()==drive,{});
    error.clear();
    wb->applyMotionDocumentDirect(base);
    const bool run=wb->runSolveScenario(0,&error);
    test("动作曲线初始方案",run,error);
    if(!run){guard.start(350);return;}
    wb->openCurveConfigPanel(0);
    wait();
    QWidget* panel=nullptr;
    MxMotionUi::MxMotionPlotDockWidget* plot=nullptr;
    for(auto* w:QApplication::allWidgets()) {
        if(w->objectName()=="mMotionCurvePanel" && w->isVisible())panel=w;
        auto* p=qobject_cast<MxMotionUi::MxMotionPlotDockWidget*>(w);
        if(p && p->displayedScenarioId()==0 && p->displayedRun()==wb->lastSolvedResult()->runId)plot=p;
    }
    auto* kinds=panel?panel->findChild<QComboBox*>("motionCurveSourceCombo"):nullptr;
    auto* obj=panel?panel->findChild<QComboBox*>("motionCurveObjectCombo"):nullptr;
    auto* add=panel?panel->findChild<QPushButton*>("motionCurveAddButton"):nullptr;
    test("工作台绑定本次运行的曲线面板",plot && add && obj && kinds,{});
    if(!plot || !add || !obj || !kinds){guard.start(350);return;}
    const auto plotted=[&](int sid,const QString& name) {
        if(!wb->lastSolvedResult() || plot->displayedScenarioId()!=sid ||
           wb->lastSolvedResult()->runId!=plot->displayedRun())return false;
        for(const auto& ov:plot->overlayCurves()) {
            if(ov.channelIndex<0 || ov.channelIndex>=plot->discoveredChannels().size())continue;
            const auto& c=plot->discoveredChannels().at(ov.channelIndex);
            if(c.sourceType=="actions" && c.variableKey=="ActionState" && c.entityId==1 &&
                c.entityLabel==name && c.domainLabel=="时序动作" && c.t.size()>=2 && c.y.last()==2.)return true;
        }
        return false;
    };
    plot->clearOverlayCurves();
    kinds->setCurrentIndex(kinds->findData("actions"));
    wait();
    obj->setCurrentIndex(obj->findData(1));wait();
    const auto selected=obj->currentText();
    test("源类型与动作名称",kinds->currentText()=="时序动作" && selected=="退锁" && add->isEnabled(),
         kinds->currentText()+"/"+selected);
    add->click();wait();
    const auto settings=wb->motionDocument().entity("scenarios",0);
    const auto list=settings["curveRequests"].toArray();
    test("添加曲线只保存当前方案动作 1",list.size()==1 &&
        list.first().toObject()["variable"]=="ActionState" && list.first().toObject()["sourceType"]=="actions" &&
        list.first().toObject()["sourceId"]==1 && plotted(0,"退锁") &&
        wb->motionDocument().entity("scenarios",1)["curveRequests"].toArray()==QJsonArray{request,drive},
        QString::fromUtf8(QJsonDocument(list).toJson(QJsonDocument::Compact)));
    panel->grab().save(out.filePath("curve-action-picker.png"));
    plot->grab().save(out.filePath("curve-action-state.png"));
    const QString file=out.filePath("actions-curves.motion.json");
    MotionOcc::NativeMotionDocument reloaded;
    const bool saved=wb->exportMotionModelFile(file,&error) && readNativeMotionDocument(file,reloaded,error);
    test("工作台导出并读取动作曲线",saved,error);
    const bool ranSecond=wb->runSolveScenario(1,&error);
    wait();
    test("第二个方案只显示慢速退锁和主铰驱动",ranSecond && plotted(1,"慢速退锁") &&
        plot->overlayCurves().size()==2 && !plotted(1,"退锁"),error);
    const bool back=wb->activateScenarioResult(0);
    wait();
    test("切换方案后恢复曾选的动作状态",back && plotted(0,"退锁") &&
        !wb->isHistoricalResult() && !plotted(0,"慢速退锁"),{});
    if(saved) {
        wb->applyMotionDocumentDirect(reloaded);
        const bool res=wb->runSolveScenario(0,&error);
        wait();
        test("载入工程重新求解，动作不被同号驱动替代",res && plotted(0,"退锁"),error);
    }
    wb->showMeasurementMonitor();wait();
    auto* view=window.template findChild<QTableView*>("mxReadoutTable");
    auto* csv=window.template findChild<QToolButton*>("mxReadoutExport");
    int hit=-1;
    if(view && view->model()) {
        for(int i=0;i<view->model()->rowCount();++i)
            if(view->model()->index(i,1).data().toString()=="退锁" &&
               view->model()->index(i,2).data().toString()=="动作状态"){hit=i;break;}
    }
    test("数值监测按求解时的动作名称定位",hit>=0,QString::number(hit));
    if(hit>=0 && csv && csv->menu()){
        wb->seekAnimationFrame(3);wait();
        view->selectRow(hit);view->scrollTo(view->model()->index(hit,1));wait();
        auto* menu=csv->menu();
        menu->popup(csv->mapToGlobal(QPoint(0,csv->height())));wait();
        auto* sample=menu->template findChild<QAction*>("mxExportSelectedFrame");
        auto* bends=menu->template findChild<QAction*>("mxExportCableBend");
        int visible=0;
        for(auto* a:menu->actions())if(a->isVisible())++visible;
        test("导出当前帧可用，非缆索模型隐藏线缆项",sample && sample->isEnabled() && bends && !bends->isVisible() &&
             visible==4,QString::number(visible));
        menu->grab().save(out.filePath("action-menu.png"));
        menu->close();wait();
        const int frame=wb->currentAnimationFrameIndex();
        QFile data(out.filePath("action-frame.csv"));
        const bool ok=wb->exportMeasurementSelectionCsv(data.fileName(),true,&error) && data.open(QIODevice::ReadOnly);
        const QByteArray raw=data.readAll();
        const auto fields=raw.split('\n').value(1).trimmed().split(',');
        test("导出的单行单帧与实际读数、时刻和方案一致",ok && raw.count('\n')==2 &&
            raw.contains("scenarios/0/actions/1/ActionState/0") && raw.contains("退锁") && frame>=0 &&
            fields.size()==3 && fields.at(0).toInt()==frame+1 &&
            fields.at(1).toDouble()==wb->lastSolvedResult()->frames[frame].seconds &&
            fields.at(2).toDouble()==view->model()->index(hit,3).data(Qt::UserRole+1).toDouble() &&
            view->model()->index(hit,3).data().toString().contains("执行") && !raw.contains("[]"),
            error+QString::fromUtf8(raw).simplified());
    } else test("单帧导出菜单未找到",false,{});
    guard.start(350);
}
}
