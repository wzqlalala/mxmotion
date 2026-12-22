#pragma once

#include "TrialAssemblyMap.h"
#include "TrialDesktopActions.h"
#include "TrialMates.h"
#include "TrialAdvanced.h"
#include "MxMotionCadLinks.h"
#include "MotionExtentFit.h"
#include "MotionMeasurementPanels.h"
#include "MotionModelStore.h"
#include "MotionPanelHub.h"
#include "MotionViewportPixels.h"
#include "mBrowserWindow.h"
#include "mGeoEngineData.h"
#include "mGeoEngineHandle.h"
#include "mGeoManager.h"
#include "mGeoNeutralDataManager.h"
#include "mGeoPartManager.h"
#include "mTreeView.h"
#include "mViewTreeFunction.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"
#include "mxr/view/CCSMRendWidget.h"
#include <BRepAdaptor_Surface.hxx>
#include <BRepGProp.hxx>
#include <GProp_GProps.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Face.hxx>
#include <gp_Cylinder.hxx>
#include <QComboBox>
#include <QCheckBox>
#include <QDialog>
#include <QJsonDocument>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QToolButton>
#include <QTimer>
#include <cmath>

namespace MxMotionExt::Trial {

// 在空白工程中走与几何工作台相同的造形和注册流程。打开配合前不保存、不导入、不生成运动体。
inline bool verifyNativeAssembly(QWidget* main,const QDir& out,QString& detail) {
    DesktopActions ui(main,out,"native",detail);
    auto* hub=MotionPanelHub::instance();
    auto* tree=MechMainWindow::mBrowserWindow::getInstance()->getBrowserTree();
    const auto fresh=[&] {
        hub->uneditAll(true);
        MechMainWindow::mViewTreeFunction::newViewportModel();
        if(tree)tree->addModelBrowserTree();
        ui.wait(160);
        return MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
    };
    const auto snapshot=[&](const QString& name) {
        return trialWindowImage(main).save(out.filePath("native-"+name+".png"));
    };
    const auto fail=[&](const QString& reason) {
        detail+=" · "+reason;
        if(auto* w=ui.visible("mxAssemblyOffset"))
            if(auto* status=w->findChild<QLabel*>("mxMateStatus"))detail+=" · "+status->text().simplified();
        snapshot("failure");
        return false;
    };
    auto* vm=fresh();
    auto* model=vm?vm->getModelData():nullptr;
    auto* view=vm?vm->getPreRenderWidget():nullptr;
    auto* canvas=view?view->getOsgWidget():nullptr;
    if(!canvas || !view->getCameraController() || !model || !model->getGeoManager() ||
       !model->getGeoEngineDataMgr() || !sourcePartMap(model,measurementDocument()).isEmpty())
        return fail("未获得空白建模视口");
    const auto cylinder=[&](const QString& name,float x,float z,float radius,float height) {
        EventDispatcher::mGeoCylinderRequest req;
        req.name=name;req.NVec[2]=1.f;
        req.circlePnt[0]=x;req.circlePnt[2]=z;
        req.radius=radius;req.distance=height;
        const auto made=model->getGeoEngineDataMgr()->engine().createCylinder(req);
        if(made.succeeded())for(const auto& o:made.generatedObjects)
            if(o.id.type==GeoNeutralData::GN_ShapeType::Part && o.id.id>0){
                model->getGeoManager()->registerCreatedPart(o.id.id);
                ui.wait(130);
                return int(o.id.id);
            }
        return -1;
    };
    // 两段轴初始横向相距 72 mm，轴向错开。仅同轴时各自的高度区间应不变。
    const int moving=cylinder("上轴",-36.f,12.f,10.f,36.f);
    const int reference=cylinder("下轴",36.f,-20.f,16.f,32.f);
    const auto before=measurementDocument();
    const auto order=sourcePartMap(model,before);
    const int a=order.value(moving),b=order.value(reference);
    detail+=QString("原生部件 %1 → %2，实例 %3 → %4").arg(moving).arg(reference).arg(a).arg(b);
    if(moving<=0 || reference<=0 || !a || !b || a==b || order.size()!=2 ||
       !before.bodyPartBindings.isEmpty() || !before.root.value("assemblyOffsets").toArray().isEmpty() ||
       !mxMotionRecord(model).lastProjectOrJsonPath.isEmpty())return fail("未保存的双零件初始状态不符");
    // 首次从定位命令进入，不要求保存。取消后再核对临时吸附和建立配合。
    const auto readyPanel=[&](const QString& name)->QWidget* {
        QElapsedTimer wait;wait.start();
        while(wait.elapsed()<12000){
            ui.wait(40);
            if(auto* w=ui.visible(name);w && w->property("ready").toBool())return w;
        }
        return nullptr;
    };
    hub->openAssemblyPlacement(true);
    auto* placement=readyPanel("mxComponentPlacement");
    auto* items=placement?placement->findChild<QListWidget*>("mxMoveInstances"):nullptr;
    auto* movePick=placement?placement->findChild<QPushButton*>("mxMoveParts"):nullptr;
    if(!items || items->count()!=2 || !movePick || !movePick->isEnabled() ||
       !ui.tap(placement->findChild<QPushButton*>("mxMoveCancel")))return fail("未保存几何的移动与旋转不可用");
    detail+=" · 移动与旋转识别两个零件";
    auto* snap=ui.ribbon("装配","mxAssemblySnap");
    if(!snap || !ui.tap(snap))return fail("临时吸附入口不可用");
    auto* snapPanel=readyPanel("mxAssemblyOffset");
    auto* pickSnap=snapPanel?snapPanel->findChild<QPushButton*>("mxMateMovingPick"):nullptr;
    if(!pickSnap || !pickSnap->isEnabled() || !ui.tap(snapPanel->findChild<QPushButton*>("mxMateCancel")))
        return fail("自建几何临时吸附不可用");
    detail+=" · 临时吸附可拾取";
    auto* button=ui.ribbon("装配","mxAssemblyPageMate");
    if(!button || !ui.tap(button))return fail("装配配合入口不可用");
    QPointer<QWidget> panel;
    QElapsedTimer timer;timer.start();
    while(timer.elapsed()<12000) {
        ui.wait(40);panel=ui.visible("mxAssemblyOffset");
        if(panel && panel->property("ready").toBool())break;
    }
    if(!panel || !panel->property("ready").toBool())return fail("自建几何未能进入配合");
    auto* left=panel->findChild<QComboBox*>("mxMateMovingInstance");
    auto* right=panel->findChild<QComboBox*>("mxMateReferenceInstance");
    auto* ok=panel->findChild<QPushButton*>("mxMateOk");
    auto* pick=panel->findChild<QPushButton*>("mxMateMovingPick");
    if(!pick || !pick->isEnabled() || !left || !right || !ok || !fitExerciseGeometry(-.25,1.,-.32))
        return fail("自建几何配合选择未启用或视口为空");
    ui.wait(210);
    if(!snapshot("before"))return fail("初始截图失败");
    const auto selectSide=[&](float x,float z) {
        const auto camera=view->getCameraController();
        const auto xy=camera->worldToScreen({x,0.f,z});
        const MotionViewportPixels px(canvas,camera->getCameraState());
        const QPoint pos(qRound(xy.x/px.xScale),qRound(xy.y/px.yScale));
        // tap 遵循实际 ClickFocus 策略。不能直接向配合栏写实例或拓扑编号。
        return canvas->rect().contains(pos) && ui.hover(canvas,pos) && ui.tap(canvas,pos);
    };
    if(!selectSide(-36.f,30.f) || !panel || panel->property("activeSide").toInt()!=1 ||
       left->currentData().toInt()!=a)return fail("第一处圆柱面未录入移动件");
    if(!selectSide(36.f,-4.f) || !panel || right->currentData().toInt()!=b || !ok->isEnabled() ||
       panel->property("previewCount").toInt()!=1 ||
       !measurementDocument().root.value("assemblyOffsets").toArray().isEmpty())
        return fail("第二处圆柱面未形成单件预览");
    ui.wait(120);
    if(!snapshot("preview") || !ui.tap(ok))return fail("确认同轴失败");
    ui.wait(380);
    if(panel && panel->isVisible())return fail("确认后面板仍处于编辑状态");

    // 独立检查宿主实际离散几何，避免配合记录正确、几何未移动或重开时变换叠加。
    const auto verify=[&](const QString& phase) {
        auto* md=activeMeasurementModel();
        auto* parts=md && md->getGeoManager()?md->getGeoManager()->getGeoPartMgr():nullptr;
        const auto doc=measurementDocument();
        const auto rows=doc.root.value("assemblyOffsets").toArray();
        const auto mate=rows.at(0).toObject();
        const auto map=sourcePartMap(md,doc);
        if(!parts || map.size()!=2 || rows.size()!=1 || mate["type"].toInt(-1)!=MxGeo::Coaxial ||
           mate["moving"].toInt()!=a || mate["reference"].toInt()!=b || mate["suppressed"].toBool() ||
           mate["movingIndex"].toInt()<1 || mate["referenceIndex"].toInt()<1)return false;
        double worst=0.;
        for(int slot:{a,b}){
            auto* part=parts->getPartPtrById(map.key(slot,-1));
            if(!part || part->getGeoDiscreteData().globalPoints.empty())return false;
            double low=1.e20,high=-1.e20,radius=0.;
            for(const auto& entry:part->getGeoDiscreteData().globalPoints){
                const auto& p=entry.second;
                low=qMin(low,double(p.z()));high=qMax(high,double(p.z()));
                radius=qMax(radius,std::hypot(double(p.x())-36.,double(p.y())));
            }
            worst=qMax(worst,std::abs(radius-(slot==a?10.:16.)));
            worst=qMax(worst,std::abs(low-(slot==a?12.:-20.)));
            worst=qMax(worst,std::abs(high-(slot==a?48.:12.)));
        }
        detail+=QString(" · %1几何最大偏差 %2 mm").arg(phase).arg(worst,0,'g',7);
        return worst<1.e-3;
    };
    if(!verify("确认") || !snapshot("applied"))return fail("确认后的同轴关系或实体位置不符");
    if(!undoTrialEdit(model) || !measurementDocument().root.value("assemblyOffsets").toArray().isEmpty() ||
       !undoTrialEdit(model,true) || !verify("重做"))return fail("自建装配撤销重做失败");
    const auto path=out.absoluteFilePath("native.motion.json");
    hub->exportMotionJsonInteractive(path);ui.wait(150);
    QFile file(path);
    if(!file.open(QIODevice::ReadOnly))return fail("未导出自建装配");
    const auto root=QJsonDocument::fromJson(file.readAll()).object();file.close();
    const auto step=root["geometryExchange"].toObject()["stepFile"].toString();
    if(step.isEmpty() || !QDir::isRelativePath(step) || !QFileInfo(out.filePath(step)).isFile())
        return fail("导出缺少可随工程移动的配套几何");
    auto* next=fresh();
    if(!next || !next->getModelData() || next->getModelData()==model)return fail("无法新建复查视口");
    hub->importMotionJsonInteractive(path);ui.wait(260);timer.restart();
    while(hub->isImportingMotionJson() && timer.elapsed()<20000)ui.wait(40);
    ui.wait(250);
    if(hub->isImportingMotionJson() || !verify("重开") || !fitExerciseGeometry(-.25,1.,-.32))
        return fail("新视口重开后的同轴关系或实体位置不符");
    ui.wait(160);
    return snapshot("reopened");
}

// 01 的两根销均已定位。先按原配合转副，再从几何工作台新增一根尚未绑定运动体的安装销。
inline bool verifyAddedCylinder(QWidget* main,const QDir& out,QString& detail) {
    DesktopActions ui(main,out,"01-added",detail);
    auto* hub=MotionPanelHub::instance();
    auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
    auto* model=vm?vm->getModelData():nullptr;
    auto* view=vm?vm->getPreRenderWidget():nullptr;
    auto* canvas=view?view->getOsgWidget():nullptr;
    const auto shot=[&](const QString& tag){
        return trialWindowImage(main).save(out.filePath("01-added-"+tag+".png"));
    };
    const auto fail=[&](const QString& why){
        detail+=" · "+why;
        if(auto* w=ui.visible("mxAssemblyOffset"))
            if(auto* label=w->findChild<QLabel*>("mxMateStatus"))detail+=" · "+label->text().simplified();
        shot("failure");return false;
    };
    const auto before=measurementDocument();
    const auto original=before.root.value("assemblyOffsets").toArray();
    if(!canvas || !view->getCameraController() || !model || !model->getGeoManager() ||
       !model->getGeoEngineDataMgr() || sourcePartMap(model,before).size()!=3 || original.size()!=4 ||
       before.bodyPartBindings.size()!=3 || !before.collection("joints").isEmpty())
        return fail("需要完成两根销定位的三件装配");
    // 只比较与实例对应的绑定关系，重开后工作台分配的部件号允许变化。
    const auto bindings=[](const MotionOcc::NativeMotionDocument& doc) {
        const auto map=sourcePartMap(activeMeasurementModel(),doc);
        auto bySlot=doc.bodyPartBindings;
        for(auto it=bySlot.begin();it!=bySlot.end();++it)for(int& part:it.value())part=map.value(part,-1);
        return bySlot;
    };
    const auto savedBindings=bindings(before);
    const auto bounds=[] {
        QVector<QVector3D> result;
        auto* md=activeMeasurementModel();
        auto* parts=md && md->getGeoManager()?md->getGeoManager()->getGeoPartMgr():nullptr;
        if(!parts)return result;
        const auto map=sourcePartMap(md,measurementDocument());
        for(int i=1;i<=map.size();++i){
            auto* part=parts->getPartPtrById(map.key(i,-1));
            if(!part || part->getGeoDiscreteData().globalPoints.empty())return QVector<QVector3D>{};
            QVector3D lo(1.e20f,1.e20f,1.e20f),hi=-lo;
            for(const auto& entry:part->getGeoDiscreteData().globalPoints){
                const auto& v=entry.second;
                const QVector3D p(float(v.x()),float(v.y()),float(v.z()));
                for(int k=0;k<3;++k){lo[k]=qMin(lo[k],p[k]);hi[k]=qMax(hi[k],p[k]);}
            }
            result<<lo<<hi;
        }
        return result;
    };
    const auto seated=bounds();
    if(seated.size()!=6)return fail("无法读取原装配几何");
    QTimer confirm;
    QObject::connect(&confirm,&QTimer::timeout,&confirm,[&]{
        auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());
        if(!d || d->objectName()!="mxMateJoints")return;
        confirm.stop();
        auto* all=d->findChild<QCheckBox*>("mxMateJointAll");
        auto* make=d->findChild<QPushButton*>("mxCreateMateJoints");
        if(!all || !make){d->reject();return;}
        if(!all->isChecked())all->click();
        if(make->isEnabled())make->click();else d->reject();
    });
    confirm.start(70);
    openAdvanced("mateJoints",main);
    confirm.stop();ui.wait(180);
    const auto joints=measurementDocument().collection("joints");
    if(joints.size()!=2)return fail("未生成两处旋转副");
    detail+="原装配已生成两个旋转副";
    // 右前安装孔为直径 12 mm 的通孔，圆柱面独立于已装好的两根台阶销。
    EventDispatcher::mGeoCylinderRequest req;
    req.name="Cylinder";req.NVec[2]=1.f;
    req.circlePnt[0]=120.f;req.circlePnt[1]=-34.f;req.circlePnt[2]=-18.f;
    req.radius=5.8f;req.distance=36.f;
    const auto made=model->getGeoEngineDataMgr()->engine().createCylinder(req);
    int id=-1;
    if(made.succeeded())for(const auto& item:made.generatedObjects)
        if(item.id.type==GeoNeutralData::GN_ShapeType::Part && item.id.id>0)id=item.id.id;
    if(id<=0)return fail("新建圆柱失败");
    model->getGeoManager()->registerCreatedPart(id);
    ui.wait(220);
    const auto expanded=bounds();
    if(expanded.size()!=8 || sourcePartMap(model,measurementDocument()).value(id)!=4)
        return fail("新增圆柱未注册为第四个零件");
    auto* button=ui.ribbon("装配","mxAssemblyPageMate");
    if(!button || !ui.tap(button))return fail("装配配合入口不可用");
    QPointer<QWidget> panel;
    QElapsedTimer timer;timer.start();
    while(timer.elapsed()<12000){
        ui.wait(40);panel=ui.visible("mxAssemblyOffset");
        if(panel && panel->property("ready").toBool())break;
    }
    if(!panel || !panel->property("ready").toBool())return fail("新增圆柱后装配配合未就绪");
    auto* moving=panel->findChild<QComboBox*>("mxMateMovingInstance");
    auto* ref=panel->findChild<QComboBox*>("mxMateReferenceInstance");
    auto* ok=panel->findChild<QPushButton*>("mxMateOk");
    if(!moving || !ref || !ok)return fail("找不到配合选择控件");
    for(int i=1;i<=4;++i)if(moving->findData(i)<0 || ref->findData(i)<0)
        return fail("配合列表未完整列出四件");
    if(!fitExerciseGeometry(-.35,1.,-.7))return fail("四件装配取景失败");
    ui.wait(220);shot("before");
    const auto pick=[&](glm::vec3 p){
        const auto cam=view->getCameraController();
        const auto xy=cam->worldToScreen(p);
        const MotionViewportPixels px(view,cam->getCameraState());
        const QPoint at(qRound(xy.x/px.xScale),qRound(xy.y/px.yScale));
        const auto pos=canvas->mapFromGlobal(view->mapToGlobal(at));
        return canvas->rect().contains(pos) && ui.hover(canvas,pos) && ui.tap(canvas,pos);
    };
    if(!pick({120.f,-34.f,0.f}) || !panel || moving->currentData().toInt()!=4 ||
       panel->property("activeSide").toInt()!=1)return fail("新增圆柱面未录入");
    if(!pick({71.f,-34.f,-1.f}) || !panel || ref->currentData().toInt()!=1 || !ok->isEnabled() ||
       panel->property("previewCount").toInt()!=1 || measurementDocument().root.value("assemblyOffsets").toArray().size()!=4)
        return fail("右前安装孔内壁未形成单件预览");
    ui.wait(120);
    if(!shot("preview") || !ui.tap(ok))return fail("新增同轴配合确认失败");
    ui.wait(380);
    if(panel && panel->isVisible())return fail("配合未提交");
    const auto verify=[&](const QString& phase){
        const auto doc=measurementDocument();
        const auto rows=doc.root.value("assemblyOffsets").toArray();
        const auto actual=bounds();
        const auto relation=rows.at(4).toObject();
        detail+=QString(" · %1 %2 件 %3 配合 %4 绑定 %5 副").arg(phase).arg(actual.size()/2)
                .arg(rows.size()).arg(doc.bodyPartBindings.size()).arg(doc.collection("joints").size());
        if(actual.size()!=8 || rows.size()!=5 || bindings(doc)!=savedBindings ||
           relation["type"].toInt(-1)!=MxGeo::Coaxial || relation["moving"].toInt()!=4 ||
           relation["reference"].toInt()!=1 || relation["suppressed"].toBool() ||
           doc.collection("joints").size()!=joints.size())return false;
        for(int i=0;i<original.size();++i){
            const auto was=original.at(i).toObject(),now=rows.at(i).toObject();
            for(const auto* key:{"id","type","moving","reference","axial","flip","value","suppressed"})
                if(was[key]!=now[key])return false;
        }
        for(const auto& entry:joints){
            const auto was=entry.toObject(),now=doc.entity("joints",was["id"].toInt());
            if(now["jointType"]!="Revolute" || now["actionBodyId"]!=was["actionBodyId"] ||
               now["baseBodyId"]!=was["baseBodyId"])return false;
            const auto oldRef=was["cadReferences"].toObject()["origin"].toObject();
            if(!oldRef.isEmpty() && now["cadReferences"].toObject()["origin"].toObject().isEmpty())return false;
        }
        double worst=0.;
        for(int i=0;i<actual.size();++i){
            const auto expected=i<6?seated[i]:expanded[i]-QVector3D(49,0,0);
            worst=qMax(worst,double((actual[i]-expected).length()));
        }
        detail+=QString("，包围盒最大偏差 %1 mm").arg(worst,0,'g',7);
        return worst<1.e-3;
    };
    if(!verify("确认") || !shot("applied"))return fail("确认后原装配或新增圆柱位置不符");
    const auto path=out.absoluteFilePath("01-added.motion.json");
    hub->exportMotionJsonInteractive(path);ui.wait(160);
    QFile file(path);
    if(!file.open(QIODevice::ReadOnly))return fail("新增装配未导出");
    const auto root=QJsonDocument::fromJson(file.readAll()).object();file.close();
    const auto step=root["geometryExchange"].toObject()["stepFile"].toString();
    if(step.isEmpty() || !QDir::isRelativePath(step) || !QFileInfo(out.filePath(step)).isFile())
        return fail("新增装配缺少可随工程移动的几何");
    hub->uneditAll(true);
    MechMainWindow::mViewTreeFunction::newViewportModel();
    if(auto* tree=MechMainWindow::mBrowserWindow::getInstance()->getBrowserTree())tree->addModelBrowserTree();
    ui.wait(160);
    if(!activeMeasurementModel() || activeMeasurementModel()==model)return fail("无法新建复查视口");
    hub->importMotionJsonInteractive(path);ui.wait(260);timer.restart();
    while(hub->isImportingMotionJson() && timer.elapsed()<20000)ui.wait(40);
    ui.wait(250);
    if(hub->isImportingMotionJson() || !verify("重开") || !fitExerciseGeometry(-.35,1.,-.7))
        return fail("四件装配重开未保留配合、运动副或位置");
    ui.wait(160);shot("reopened");
    auto check=measurementDocument();
    MxGeo::MxAssemblyDocument assembly;QString reason;
    if(!assembly.load(out.absoluteFilePath(step),check,reason) ||
       !sourceBindings(activeMeasurementModel(),check,assembly,reason))return fail(reason);
    const auto errors=MxMotionCore::refreshMotionCadLinks(assembly,check,true);
    if(!errors.isEmpty())return fail(errors.join(" "));
    return true;
}

// 只导入原始 STEP。首次配合取消后再追加一件，直接导出，不通过重开装配面板刷新几何。
inline bool verifyRawStepAppend(QWidget* main,const QDir& out,QString& detail) {
    DesktopActions ui(main,out,"raw-append",detail);
    const auto fail=[&](const QString& why){
        detail+=" · "+why;
        trialWindowImage(main).save(out.filePath("raw-append-failure.png"));
        return false;
    };
    const auto source=out.absoluteFilePath("01 双孔轴承座与台阶销.step");
    if(!QFileInfo(source).isFile())return fail("缺少原始 STEP "+source);
    auto* hub=MotionPanelHub::instance();
    hub->uneditAll(true);
    MechMainWindow::mViewTreeFunction::newViewportModel();
    if(auto* tree=MechMainWindow::mBrowserWindow::getInstance()->getBrowserTree())tree->addModelBrowserTree();
    ui.wait(160);
    auto* model=activeMeasurementModel();
    if(!model || !model->getGeoManager() || !model->getGeoEngineDataMgr() ||
       !sourcePartMap(model,measurementDocument()).isEmpty())return fail("未获得空白视口");
    model->getGeoManager()->slotImportGeoFiles(source);
    QElapsedTimer timer;timer.start();
    while(timer.elapsed()<20000){
        ui.wait(60);
        if(sourcePartMap(model,{}).size()>=3)break;
    }
    ui.wait(260);
    const auto before=measurementDocument();
    if(sourcePartMap(model,{}).size()!=3 || !before.collection("bodies").isEmpty() ||
       !before.bodyPartBindings.isEmpty() || !before.root.value("assemblyOffsets").toArray().isEmpty())
        return fail("原始 STEP 导入后应为三件，无运动体、绑定和配合");
    detail+="原始 STEP 三件";
    const auto add=[&](int slot,float x,float radius,float height){
        EventDispatcher::mGeoCylinderRequest req;
        req.name=QString("Cylinder%1").arg(slot);req.NVec[2]=1.f;
        req.circlePnt[0]=x;req.circlePnt[1]=-34.f;req.circlePnt[2]=-18.f;
        req.radius=radius;req.distance=height;
        const auto made=model->getGeoEngineDataMgr()->engine().createCylinder(req);
        if(made.succeeded())for(const auto& item:made.generatedObjects)
            if(item.id.type==GeoNeutralData::GN_ShapeType::Part && item.id.id>0){
                model->getGeoManager()->registerCreatedPart(item.id.id);
                ui.wait(180);
                const auto map=sourcePartMap(model,{});
                return map.size()==slot && map.value(item.id.id)==slot;
            }
        return false;
    };
    if(!add(4,120.f,5.f,36.f))return fail("未新增第四件圆柱");
    auto* button=ui.ribbon("装配","mxAssemblyPageMate");
    if(!button || !ui.tap(button))return fail("原始 STEP 新增零件后配合入口不可用");
    QPointer<QWidget> panel;
    timer.restart();
    while(timer.elapsed()<12000){
        ui.wait(40);panel=ui.visible("mxAssemblyOffset");
        if(panel && panel->property("ready").toBool())break;
    }
    if(!panel || !panel->property("ready").toBool())return fail("首次配合未就绪");
    for(const auto* name:{"mxMateMovingInstance","mxMateReferenceInstance"}){
        auto* list=panel->findChild<QComboBox*>(name);
        if(!list || list->findData(5)>=0)return fail("首次配合零件列表异常");
        for(int i=1;i<=4;++i)if(list->findData(i)<0)return fail("首次配合未列全四件");
    }
    trialWindowImage(main).save(out.filePath("raw-append-four.png"));
    if(!ui.tap(panel->findChild<QPushButton*>("mxMateCancel")))return fail("无法取消首次配合");
    ui.wait(160);
    if((panel && panel->isVisible()) || !measurementDocument().root.value("assemblyOffsets").toArray().isEmpty())
        return fail("取消配合后仍在编辑或写入配合");
    detail+=" · 四件可选，已取消";
    if(!add(5,-120.f,7.f,48.f))return fail("未新增第五件圆柱");
    const auto path=out.absoluteFilePath("raw-append.motion.json");
    hub->exportMotionJsonInteractive(path);ui.wait(160);
    MotionOcc::NativeMotionDocument saved;
    QString reason;
    if(mxMotionRecord(model).lastProjectOrJsonPath!=path || !MotionOcc::readNativeMotionDocument(path,saved,reason))
        return fail("未直接导出五件运动数据 "+reason);
    const auto gx=saved.root.value("geometryExchange").toObject();
    const auto step=gx.value("stepFile").toString();
    if(gx.value("parts").toArray().size()!=5 || step.isEmpty() || !QDir::isRelativePath(step) ||
       !saved.root.value("assemblyOffsets").toArray().isEmpty())return fail("导出应含五件、相对 STEP 路径且无配合");
    MxGeo::MxAssemblyDocument actual,original;
    if(!actual.load(out.absoluteFilePath(step),saved,reason) || !original.load(source,before,reason))
        return fail("回读 STEP 失败 "+reason);
    if(actual.instances.size()!=5 || original.instances.size()!=3)return fail("导出实体数不为五或原始 STEP 被覆盖");
    for(int i=1;i<=5;++i){
        const auto& item=actual.instances.at(i);
        GProp_GProps prop;
        BRepGProp::VolumeProperties(item.shape,prop);
        if(i<=3){
            GProp_GProps old;
            BRepGProp::VolumeProperties(original.instances.at(i).shape,old);
            if(std::abs(prop.Mass()-old.Mass())>1.e-6*qMax(1.,std::abs(old.Mass())) ||
               prop.CentreOfMass().Distance(old.CentreOfMass())>1.e-4)return fail("导出原件顺序或几何改变");
            continue;
        }
        const double r=i==4?5.:7.,h=i==4?36.:48.;
        const gp_Pnt center(i==4?120.:-120.,-34.,-18.+h*.5);
        bool cylindrical=false;
        for(int j=1;j<=item.faceMap.Extent();++j){
            BRepAdaptor_Surface face(TopoDS::Face(item.faceMap(j)));
            if(face.GetType()==GeomAbs_Cylinder && std::abs(face.Cylinder().Radius()-r)<1.e-5)cylindrical=true;
        }
        if(!cylindrical || prop.CentreOfMass().Distance(center)>1.e-4 ||
           std::abs(prop.Mass()-std::acos(-1.)*r*r*h)>1.e-3)return fail(QString("第 %1 件圆柱位置或尺寸不符").arg(i));
    }
    detail+=" · 直接导出五件，原三件及两处新增圆柱的形状和位置复核通过";
    return true;
}
}
