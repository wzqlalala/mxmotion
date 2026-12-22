#pragma once
#pragma execution_character_set("utf-8")

#include "TrialDesktopActions.h"
#include "TrialAssemblyMap.h"
#include "MotionMeasurementPanels.h"
#include "MotionPanelHub.h"
#include "NativePhysicalInput.h"
#include "mMotionAnimationPanel.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"
#include "mxr/view/CCSMRendWidget.h"
#include "mxr/view/CCSMPreRender.h"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QScrollArea>
#include <QSlider>
#include <QStyleOptionSlider>
#include <QTableWidget>
#include <QToolButton>
#include <cmath>

namespace MxMotionExt::Trial {
namespace SurfaceTrial {
inline bool showField(DesktopActions& ui,QWidget* field) {
    if(!field || !field->isVisible())return false;
    for(auto* p=field->parentWidget();p;p=p->parentWidget())
        if(auto* scroll=qobject_cast<QScrollArea*>(p))scroll->ensureWidgetVisible(field,6,12);
    ui.wait(100);
    return !field->visibleRegion().isEmpty();
}
inline bool option(DesktopActions& ui,QCheckBox* box) {
    return box && (box->isChecked() || (ui.tap(box,{9,box->height()/2}) && box->isChecked()));
}
inline bool referenceMode(DesktopActions& ui,QComboBox* box,int index) {
    if(!showField(ui,box) || !ui.tap(box,{box->width()-11,box->height()/2}))return false;
    auto* list=box->view();
    const auto row=box->model()->index(index,box->modelColumn(),box->rootModelIndex());
    ui.settle(450);
    const bool clicked=list && list->isVisible() && ui.tap(list->viewport(),list->visualRect(row).center());
    if(list && list->isVisible())ui.key(list,Qt::Key_Escape);
    return clicked && box->currentIndex()==index;
}
inline bool hold(DesktopActions& ui,const QString& tag,int ms=1400) {
    ui.settle(ms);
    return ui.save(tag);
}

// 只在投影命中练习对应的实体后才点选。是否为平面、净面积和法向均由面板实际判断。
inline bool pickFace(DesktopActions& ui,QPushButton* pick,bool plate) {
    if(!showField(ui,pick) || !ui.tap(pick) || !pick->isChecked())return false;
    ui.settle(550);
    auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
    auto* view=vm?vm->getPreRenderWidget():nullptr;
    auto* canvas=view?view->getOsgWidget():nullptr;
    if(!canvas || !view->getCameraController())return false;
    const auto camera=view->getCameraController();
    const auto ratio=view->devicePixelRatioF();
    const auto parts=sourcePartMap(activeMeasurementModel(),measurementDocument());
    const int instance=plate?1:4,expectedFace=plate?6:4;
    const auto hit=[&](glm::vec3 xyz){
        const auto xy=camera->worldToScreen(xyz);
        const QPoint pos(qRound(xy.x/ratio),qRound(xy.y/ratio));
        int face=-1;
        if(!view->rect().contains(pos) ||
           parts.value(placementTopologyAt(view,pos,2,face))!=instance || face!=expectedFace)return false;
        const QPoint target=canvas->mapFromGlobal(view->mapToGlobal(pos));
        if(!canvas->rect().contains(target) || !ui.tap(canvas,target) || pick->isChecked())return false;
        ui.log+=QString(" 视口拾取实例 %1 面 %2。").arg(instance).arg(face);
        return true;
    };
    if(plate)return hit({100,0,2}) || hit({110,6,2});
    // 翼段上下表面有曲率。翼尖封头只用于核对平面拾取，完成即切回手动参考面积。
    for(float x:{128.f,148.f,112.f,48.f})
        if(hit({x,-300.f,4.f}))return true;
    return false;
}

inline bool pressureDraft(DesktopActions& ui,QWidget* panel) {
    auto* record=panel->findChild<QComboBox*>("mxPressureRecord");
    auto* value=panel->findChild<QLineEdit*>("mxPressureValue");
    auto* preview=panel->findChild<QLabel*>("mxPressurePreview");
    auto* reverse=panel->findChild<QCheckBox*>("mxPressureReverse");
    if(!record || record->currentData().toInt()!=5 || !value || value->text().toDouble()!=.01 ||
       !preview || !reverse || reverse->isChecked())return false;
    const auto check=[&](const QString& force,const QString& direction,const QString& tag){
        if(!showField(ui,preview))return false;
        const auto text=preview->text().simplified();
        ui.log+=" "+text+"。";
        return ui.visible("mxPressureOverlay") && text.contains("净面积 2000 mm²") &&
            text.contains("形心 (100, 0, 2) mm") && text.contains("合力 "+force+" N") &&
            text.contains(direction) && hold(ui,tag,1700);
    };
    return pickFace(ui,panel->findChild<QPushButton*>("mxPickPressureFace"),true) &&
        check("20","向内 (0, 0, -1)","inward") && showField(ui,value) &&
        ui.replaceText(value,"15 kPa") && check("30","向内 (0, 0, -1)","pressure") &&
        showField(ui,reverse) && option(ui,reverse) && check("30","向外 (0, 0, 1)","outward");
}

inline bool aeroDraft(DesktopActions& ui,QWidget* panel) {
    auto* table=panel->findChild<QTableWidget*>("mxAeroPolar");
    auto* mode=panel->findChild<QComboBox*>("mxAeroMode");
    auto* definition=panel->findChild<QComboBox*>("mxAeroAreaMode");
    auto* body=panel->findChild<QComboBox*>("mxAeroBody");
    auto* area=panel->findChild<QLineEdit*>("mxAeroArea");
    auto* point=panel->findChild<QLineEdit*>("mxAeroPointX");
    auto* normal=panel->findChild<QLineEdit*>("mxAeroNormalZ");
    auto* wind=panel->findChild<QLineEdit*>("mxAeroWindX");
    const auto manual=[&]{
        return definition && definition->currentIndex()==0 && body && body->currentData().toInt()==1 &&
            area && area->text().toDouble()==.12 && point && point->text().toDouble()==50. &&
            normal && normal->text().toDouble()==1.;
    };
    if(!manual() || !wind || wind->text().toDouble()!=40. || !mode || mode->currentIndex()!=1 ||
       !table || table->rowCount()!=9 || !showField(ui,table))return false;
    const auto cl=table->model()->index(3,1);
    if(cl.data().toDouble()!=.45 || !ui.tap(table->viewport(),table->visualRect(cl).center()) ||
       table->currentRow()!=3 || !hold(ui,"polar",1650))return false;
    if(!showField(ui,wind) || !ui.replaceText(wind,"20 m/s"))return false;
    double speed=0.;QString why;
    if(!MotionOcc::parsePhysicalValue(wind->text(),"m/s",speed,why) || speed!=20. || !hold(ui,"wind"))return false;
    ui.log+=" 试填来流 20 m/s，未保存、未重算。";
    if(!referenceMode(ui,definition,1))return false;
    auto* pick=panel->findChild<QPushButton*>("mxAeroPick");
    auto* summary=panel->findChild<QLabel*>("mxAeroPlaneSummary");
    QElapsedTimer timer;timer.start();
    while(pick && !pick->isEnabled() && timer.elapsed()<12000)ui.wait(30);
    if(!summary || !pickFace(ui,pick,false) || !ui.visible("mxAeroPreview") ||
       !summary->text().contains("升力法向") || !hold(ui,"tip",1600))return false;
    ui.log+=" 翼尖几何检查 "+summary->text().simplified()+"。";
    return referenceMode(ui,definition,0) && manual() && wind->text()=="20 m/s" &&
        !ui.visible("mxAeroPreview") && hold(ui,"manual");
}

// 仅在取消并核对原载荷后打开已有求解记录。读数来自监测表当前帧。
inline bool results(DesktopActions& ui,bool plate) {
    auto* monitor=ui.ribbon("运动结果","mxOpenNumericalMonitor");ui.settle(550);
    if(!ui.tap(monitor))return false;
    for(const auto* name:{"mxCurrentOnly","mxOnlyWatched","mxInlineCurve"})
        if(!option(ui,qobject_cast<QCheckBox*>(ui.visible(name))))return false;
    auto* table=qobject_cast<QTableView*>(ui.visible("mxReadoutTable"));
    if(!table || !table->model() || table->model()->rowCount()!=2)return false;
    const auto read=[&](const QString& key,double expected,const QString& tag){
        for(int i=0;i<table->model()->rowCount();++i){
            const auto idx=table->model()->index(i,1);
            if(idx.data(Qt::UserRole)!=key)continue;
            if(table->currentIndex().row()!=i && !ui.tap(table->viewport(),table->visualRect(idx).center()))return false;
            if(table->currentIndex().row()!=i || !hold(ui,tag,1650))return false;
            const auto text=table->model()->index(i,3).data().toString();
            ui.log+=" "+key+" = "+text+"。";
            bool ok=false;
            const double number=text.toDouble(&ok);
            return ok && std::abs(number-expected)<.005 && ui.visible("mxReadoutTrend");
        }
        ui.log+=" 缺少监测量 "+key+"。";return false;
    };
    if(plate)return read("sensors/41/SensorValue/0",-20.,"force") &&
        read("joints/0/JointReactionTorque/1",-2000.,"moment");
    auto* play=ui.ribbon("运动结果","动画与柔性云图");ui.settle(600);
    if(!ui.tap(play))return false;
    ui.wait(450);
    auto* panel=MotionPanelHub::instance()->activeAnimationPanel();
    auto* bar=panel?panel->findChild<QSlider*>("mxAnimationTimeline"):nullptr;
    if(!bar || !bar->isVisible() || bar->maximum()!=200 || !ui.choose(panel,"适应全程运动范围"))return false;
    ui.wait(450);
    if(bar->value()!=0)ui.key(bar,Qt::Key_Home);
    if(bar->value()!=0 || !read("vectorForces/6/Lift/0",52.92,"lift"))return false;
    const auto drag=[&](int target){
        QStyleOptionSlider opt;opt.initFrom(bar);opt.orientation=bar->orientation();
        opt.minimum=bar->minimum();opt.maximum=bar->maximum();opt.sliderPosition=opt.sliderValue=bar->value();
        opt.upsideDown=bar->invertedAppearance();
        const auto start=bar->style()->subControlRect(QStyle::CC_Slider,&opt,QStyle::SC_SliderHandle,bar).center();
        const int x=target==100?bar->width()/2:bar->width()-2;
        if(!ui.slide(bar,start,{x,start.y()},ui.isRecording()?45:14))return false;
        for(int i=0;i<5 && bar->value()!=target;++i)
            ui.key(bar,bar->value()<target?Qt::Key_Right:Qt::Key_Left);
        return bar->value()==target;
    };
    if(!drag(100) || !read("vectorForces/6/Lift/0",84.597709,"middle") ||
       !read("vectorForces/6/Drag/0",6.5111,"drag"))return false;
    auto* marks=ui.visible("mxMotionRulers");
    ui.log+=QString(" 视口标注 %1 处。").arg(marks?marks->property("markCount").toInt():0);
    return drag(200) && read("vectorForces/6/Drag/0",12.936,"end");
}
}

inline bool surfaceActions(QWidget* main,int id,const QDir& out,QString& notes) {
    if(!main || (id!=16 && id!=20))return false;
    DesktopActions ui(main,out,QString::number(id)+"-surface",notes);
    const bool plate=id==16;
    auto* model=activeMeasurementModel();
    const auto before=measurementDocument();
    if(!model || !SurfaceTrial::hold(ui,"assembly",1150))return false;
    auto* command=ui.ribbon("连接与力元",plate?"mxCreatePlanarPressure":"mxCreateAerodynamic");
    ui.settle(650);
    if(!command || !command->menu() || !ui.menuItem(command,command->menu(),plate?5:6,"menu"))return false;
    const auto name=plate?"mxPlanarPressure":"mxAerodynamics";
    QPointer<QWidget> panel=ui.visible(name);
    QElapsedTimer timer;timer.start();
    while((!panel || (plate && !panel->property("ready").toBool())) && timer.elapsed()<12000){
        ui.wait(30);panel=ui.visible(name);
    }
    if(!panel || QApplication::activeModalWidget()){notes+=" 载荷面板未打开。";return false;}
    const bool draft=SurfaceTrial::hold(ui,"parameters",1650) &&
        (plate?SurfaceTrial::pressureDraft(ui,panel):SurfaceTrial::aeroDraft(ui,panel));
    if(!draft){notes+=" 载荷草稿或预览核查失败。";ui.save("draft-error");}
    auto* cancel=panel?panel->findChild<QPushButton*>(plate?"mxPressureCancel":"mxAeroCancel"):nullptr;
    if(!SurfaceTrial::showField(ui,cancel) || !ui.tap(cancel))return false;
    ui.settle(800);
    const auto after=measurementDocument();
    if(ui.visible(name) || ui.visible(plate?"mxPressureOverlay":"mxAeroPreview") ||
       activeMeasurementModel()!=model || before.bodyPartBindings!=after.bodyPartBindings ||
       before.collection("vectorForces")!=after.collection("vectorForces")){
        notes+=" 取消后载荷、绑定或预览状态异常。";return false;
    }
    notes+=" 已取消，原载荷和绑定未变。";
    if(!draft)return false;
    if(!SurfaceTrial::results(ui,plate)){notes+=" 原求解记录核查失败。";ui.save("results-error");return false;}
    return ui.good;
}
}
