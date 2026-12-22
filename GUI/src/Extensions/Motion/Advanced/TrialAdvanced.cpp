#include "TrialPanels.h"
#include "TrialAircraft.h"
#include "TrialAircraftSystems.h"
#include "TrialAssemblyMap.h"
#include "MxMateJointAdapter.h"
#include "MxMateJointDialog.h"
#include "../MotionExtentFit.h"
#include "TrialReferenceGeometry.h"
#include "TrialVehicleView.h"
#include "TrialVehicleObjects.h"
#include "MotionMeasurementPanels.h"
#include "MotionViewportNavigation.h"
#include "NativeBodyLoads.h"
#include "MxPluginSdk/MxWorkbenchPluginSdk.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"
#include "MotionPanelHub.h"
#include "MotionWorkbenchSignals.h"
#include "mxr/view/CCSMRendWidget.h"
#include <QLibrary>
#include <QInputDialog>
#include <QCoreApplication>
#include <QDateTime>
#include <mutex>
namespace MxMotionExt {
namespace Trial {
void openVehicleManager(Context&);
void openVehicleProperties(QFunctionPointer,Context&,const QJsonArray&,const QJsonObject&,bool,int);
bool invokeVehicleScene(QFunctionPointer,Context&,const QJsonArray&,QJsonObject&,const QByteArray&,int,QString&);
void aeroPanel(Context&,int);void flexExchange(Context&,bool);void selectAssemblyMate(Context&,int);}
namespace {
using LoadProvider=const MxPluginSdk::IBodyLoadProvider*(*)(int);
using VehicleCommand=bool(*)(int,QWidget*,const QJsonArray*,QJsonObject*,const char*,int,QString*);
VehicleCommand editItem=nullptr;
QFunctionPointer editScene=nullptr,editProperties=nullptr;
QString vehicleIssue;
// 仅为随安装包提供的原始练习应用首屏视角，不干预用户的保存视图或其他工作区。
void showTrialView(int id) {
    const auto* rec=MotionModelStore::instance().findRecord(id);
    if(!rec)return;
    const bool zUp=rec->extDoc.root.value("geometryExchange").toObject().value("upAxis")=="Z";
    if(!zUp && rec->extDoc.root["preview"].toObject()["projection"]!="ISO1")return;
    const auto folder=QDir(trialFolder()).canonicalPath();
    const auto file=QFileInfo(rec->lastProjectOrJsonPath);
    // 工程明确指定竖直轴时按工程显示，只有练习的缺省视向才限制为随包目录。
    if(!file.isFile() || (!zUp && (folder.isEmpty() || file.canonicalPath()!=folder)))return;
    auto* mgr=MechPreData::mViewportModelManager::getInstance();
    auto* view=mgr?mgr->getViewportModel(id):nullptr;
    auto* pre=view?view->getPreRenderWidget():nullptr;
    if(!pre || pre->property("mxTrialViewApplied").toString()==file.absoluteFilePath())return;
    pre->setProperty("mxTrialViewApplied",file.absoluteFilePath());
    // 等待宿主导入收尾，先完成视图适配，随后再切换视向，避免复位动作覆盖轴测方向。
    QTimer::singleShot(80,pre,[pre,id,zUp,path=rec->lastProjectOrJsonPath]{
        const auto* rec=MotionModelStore::instance().findRecord(id);
        auto* mgr=MechPreData::mViewportModelManager::getInstance();
        auto* active=mgr?mgr->getCurrentViewportModel():nullptr;
        if(!rec || rec->lastProjectOrJsonPath!=path || !active || active->getPreRenderWidget()!=pre ||
           !active->getModelData() || active->getModelData()->getModelDataID()!=id)return;
        if(auto cam=pre->getCameraController()){
            pre->SetRotateCenterToModelCenter();pre->FitView();
            cam->immediateToTargetState();cam->applyStateToCamera();
            orientTrialView(pre,zUp);
            if(zUp && fitLoadedGeometry())pre->setProperty("mxImportFitApplied",true);
        }
    });
}
}
void initAdvanced() {
    static std::once_flag guard;
    std::call_once(guard,[]{
        auto* bus=MotionWorkbenchSignals::instance();
        QObject::connect(bus,&MotionWorkbenchSignals::extendedDocumentChangedSig,bus,showTrialView);
        QObject::connect(bus,&MotionWorkbenchSignals::extendedDocumentChangedSig,bus,Trial::refreshReferences);
        QObject::connect(bus,&MotionWorkbenchSignals::extendedDocumentChangedSig,bus,Trial::refreshVehicleView);
        QLibrary library(QCoreApplication::applicationDirPath()+"/extensions/MxExt_Vehicle.dll");
        library.setLoadHints(QLibrary::PreventUnloadHint);
        auto provider=reinterpret_cast<LoadProvider>(library.resolve("mxTrialBodyLoads"));
        if(!provider){vehicleIssue=library.errorString();return;}
        if(!MotionOcc::registerBodyLoadProvider(provider(MxPluginSdk::kPluginSdkApiVersion))) {
            vehicleIssue="车辆载荷接口版本不匹配或已注册。";return;
        }
        Trial::setRoadReader(reinterpret_cast<Trial::ReadRoad>(library.resolve("mxTrialSampleRoad")));
        editProperties=library.resolve("mxTrialVehicleProperties");
        editScene=library.resolve("mxTrialEditVehicleScene");
        editItem=reinterpret_cast<VehicleCommand>(library.resolve("mxTrialEditVehicleItem"));
        if(!editItem && !editScene)vehicleIssue=library.errorString();
    });
}
bool hasVehicleCommands(){initAdvanced();return editItem || editScene;}
void openAdvanced(const QString& command,QWidget* parent) {
    initAdvanced();
    auto* view=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
    auto* md=view?view->getModelData():nullptr;
    if(!md) {Trial::Notice::warning(parent,"机构分析","请先新建或打开工程。");return;}
    auto& rec=MotionModelStore::instance().ensure(md);
    syncRecordToDocument(md,rec);
    const auto key=command.section(':',0,0);
    if(key=="assembly" || key=="references" || key=="datum" ||
       (key=="mateJoints" && !rec.extDoc.root.value("assemblyOffsets").toArray().isEmpty())){
        QString issue;
        if(!prepareAssemblyGeometry(md,issue)){Trial::Notice::warning(parent,"装配",issue);return;}
    }
    int scenario=MotionPanelHub::instance()->defaultScenarioId();
    if (rec.extDoc.entity("scenarios",scenario).isEmpty())
        scenario=rec.extDoc.collection("scenarios").at(0).toObject()["id"].toInt(-1);
    Trial::Context ctx{parent,md,rec,rec.extDoc,scenario};
    if(key=="aircraft" && command.section(':',1,1)=="system") {
        if(command.section(':',2,2)=="rig") Trial::openAircraftRig(ctx);
        else Trial::openAircraftSystems(ctx,command.section(':',2,2));
        return;
    }
    if(key=="aircraft" && command.section(':',1,1)=="mount") {
        bool ok=false;
        const int id=command.section(':',2,2).toInt(&ok);
        Trial::mountAircraftStrut(ctx,ok?id:-1);
        return;
    }
    if(key=="aircraft") {Trial::openAircraft(ctx,command);return;}
    if(key=="mateJoints") {
        const auto before=ctx.doc;
        if(before.root.value("assemblyOffsets").toArray().isEmpty()){
            MxMateJoints::choose(parent,{});
            return;
        }
        const auto path=ctx.stepFile();
        const auto savedSize=QFileInfo(path).size();
        const auto savedTime=QFileInfo(path).lastModified();
        const auto links=sourcePartMap(md,before);
        const auto sameSource=[&]{
            if(activeMeasurementModel()!=md)return false;
            const auto live=measurementDocument();
            auto oldRoot=before.root,liveRoot=live.root;
            oldRoot.remove("exportTime");liveRoot.remove("exportTime");
            const QFileInfo now(path);
            return liveRoot==oldRoot && before.bodyPartBindings==live.bodyPartBindings &&
                links==sourcePartMap(md,live) && savedSize==now.size() && savedTime==now.lastModified();
        };
        QString reason;
        MxGeo::MxAssemblyDocument assembly;
        if(!Trial::background(parent,"正在核对装配配合…",[&](std::atomic_bool& stop,std::atomic_int& progress){
            progress=10;
            return !stop && assembly.load(path,before,reason);
        })){
            if(!reason.isEmpty())ctx.warn(reason);
            return;
        }
        if(!sameSource()){ctx.warn("模型已改变，请重新打开配合转运动副。");return;}
        auto mapped=before;
        if(!sourceBindings(md,mapped,assembly,reason)){ctx.warn(reason);return;}
        const auto list=MxMateJoints::fromAssembly(assembly,mapped);
        const auto selected=MxMateJoints::choose(parent,list);
        if(selected.isEmpty())return;
        if(!sameSource()){ctx.warn("模型已改变，请重新打开配合转运动副。");return;}
        if(!MxMateJoints::appendSelected(ctx.doc,list,selected,reason)){ctx.warn(reason);return;}
        ctx.commit("配合转运动副");
        return;
    }
    if(key=="vehicle" || key=="tire" || key=="road" || key=="bench") {
        if(!hasVehicleCommands()){ctx.warn("无法加载轮胎模块。"+vehicleIssue);return;}
        if(key=="vehicle"){Trial::openVehicleManager(ctx);return;}
        auto vehicle=Trial::VehicleObjects::section(ctx.doc);
        const auto issue=Trial::VehicleObjects::check(vehicle);
        if(!issue.isEmpty()){ctx.warn(issue);return;}
        const auto bodies=ctx.doc.collection("bodies");
        const int kind=key=="road"?2:1;
        int itemId=command==key?-1:command.section(':',1).toInt();
        if(command!=key && (itemId<=0 || Trial::VehicleObjects::find(Trial::VehicleObjects::rows(ctx.doc),itemId).value("kind")!=kind)){
            ctx.warn("所选对象已更改，请重新选择。");return;
        }
        if(itemId<0 && key!="bench" && Trial::VehicleObjects::nextId(vehicle)==std::numeric_limits<int>::max()){
            ctx.warn("车辆对象编号已用完。");return;
        }
        if(editProperties && (key=="road" || key=="tire")){
            Trial::openVehicleProperties(editProperties,ctx,bodies,vehicle,key=="road",itemId);
            return;
        }
        {
            if(key=="bench" && itemId<0) {
                QStringList names;QVector<int> ids;
                for(const auto value:vehicle["entities"].toArray()){
                    const auto row=value.toObject();
                    if(row["kind"].toInt()!=1)continue;
                    ids.append(row["id"].toInt());
                    names<<QString("%1  #%2").arg(row["name"].toString()).arg(ids.back());
                }
                if(names.isEmpty()){ctx.warn("请先在车辆页创建轮胎模型。");return;}
                if(names.size()==1)itemId=ids.front();
                else{
                    bool ok=false;
                    auto name=QInputDialog::getItem(parent,"单轮试验台","轮胎模型",names,0,false,&ok);
                    if(!ok || !names.contains(name))return;
                    itemId=ids[names.indexOf(name)];
                }
            }
            if(activeMeasurementModel()!=md)return;
            QString problem;
            bool applied=false;
            if(editScene)applied=Trial::invokeVehicleScene(editScene,ctx,bodies,vehicle,key.toLatin1(),itemId,problem);
            else applied=editItem(MxPluginSdk::kPluginSdkApiVersion,parent,&bodies,&vehicle,key.toLatin1().constData(),itemId,&problem);
            if(!problem.isEmpty()){ctx.warn(problem);return;}
            if(!applied || activeMeasurementModel()!=md || vehicle==Trial::VehicleObjects::section(ctx.doc))return;
            auto now=measurementDocument();
            if(Trial::VehicleObjects::section(now)!=Trial::VehicleObjects::section(ctx.doc) || now.collection("bodies")!=bodies){
                ctx.warn("轮胎、道面或运动体已更改，请重新打开。");return;
            }
            problem=Trial::VehicleObjects::merge(now,vehicle,kind,itemId);
            if(!problem.isEmpty()){ctx.warn(problem);return;}
            commitTrialEdit(md,now,"轮胎与道面");
        }
    } else if(command=="assembly" || command.startsWith("assembly:"))
        Trial::selectAssemblyMate(ctx,command=="assembly"?-1:command.mid(9).toInt());
    else if(key=="datum") Trial::datumPanel(ctx,command=="datum"?-1:command.mid(6).toInt());
    else if(command=="references") Trial::referencesPanel(ctx);
    else if(command=="aero" || command.startsWith("aero:"))Trial::aeroPanel(ctx,command=="aero"?-1:command.mid(5).toInt());
    else if(command=="pressure") Trial::pressurePanel(ctx);
    else if(command.startsWith("pressure:")) Trial::pressurePanel(ctx,command.mid(9).toInt());
    else if(command=="geometry" || command=="sweep") Trial::geometryPanel(ctx,command=="sweep");
    else if(command=="referenceGeometry" || command.startsWith("referenceGeometry:"))
        Trial::referencePanel(parent,command.contains(':')?command.section(':',1).toInt():-1);
    else if(command=="flex") Trial::flexPanel(ctx);
    else if(command=="flexDeck" || command=="flexGroups") Trial::flexExchange(ctx,command=="flexGroups");
    else if(command=="study") Trial::studyPanel(ctx);
}
}
