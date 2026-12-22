#pragma once
#pragma execution_character_set("utf-8")

#include "TrialNativeAssemblyChecks.h"
#include "MxMotionGeometry.h"
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <BRep_Builder.hxx>
#include <TopExp_Explorer.hxx>
#include <TopoDS_Compound.hxx>
#include <QLineEdit>

namespace MxMotionExt::Trial {
// 仅供隔离桌面的空白工程使用。四个面均由视口点选，验收读取宿主实际离散几何。
inline bool verifyWidthPick(QWidget* main,const QDir& out,QString& detail){
    DesktopActions ui(main,out,"width-pick",detail);
    auto* hub=MotionPanelHub::instance();
    auto* tree=MechMainWindow::mBrowserWindow::getInstance()->getBrowserTree();
    QPointer<QWidget> panel;
    const auto shot=[&](const QString& tag){
        return trialWindowImage(main).save(out.filePath("width-pick-"+tag+".png"));
    };
    const auto fail=[&](const QString& reason){
        detail+=" · "+reason;
        if(panel){
            detail+=QString(" · 选取角色 %1").arg(panel->property("activeSide").toInt());
            if(auto* label=panel->findChild<QLabel*>("mxMateStatus"))detail+=" · "+label->text().simplified();
        }
        shot("failure");return false;
    };
    hub->uneditAll(true);
    MechMainWindow::mViewTreeFunction::newViewportModel();
    if(tree)tree->addModelBrowserTree();
    ui.wait(170);
    auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
    auto* model=vm?vm->getModelData():nullptr;
    auto* view=vm?vm->getPreRenderWidget():nullptr;
    auto* canvas=view?view->getOsgWidget():nullptr;
    if(!model || !model->getGeoManager() || !canvas || !view->getCameraController() ||
       !sourcePartMap(model,{}).isEmpty())return fail("未获得空白工程");
    const auto path=out.absoluteFilePath("width-pick.step");
    try{
        const auto box=[](double x,double y,double z,double w,double d,double h){
            return BRepPrimAPI_MakeBox(gp_Pnt(x,y,z),w,d,h).Shape();
        };
        // 内壁位于 x=-15、15，插片位于 x=-7、13。高出耳板的部分方便两侧分别选取。
        const auto fork=BRepAlgoAPI_Cut(box(-24,-20,-10,48,40,38),box(-15,-22,-2,30,44,33)).Shape();
        TopExp_Explorer solid(fork,TopAbs_SOLID);
        if(!solid.More())return fail("双耳座建模失败");
        BRep_Builder builder;TopoDS_Compound assembly;
        builder.MakeCompound(assembly);builder.Add(assembly,solid.Current());
        builder.Add(assembly,box(-7,-8,4,20,16,44));
        QString reason;
        if(!MxMotionCore::writeMotionStep(assembly,path,reason))return fail("临时装配写出失败 "+reason);
    }catch(const Standard_Failure&){return fail("双耳座造型异常");}
    QElapsedTimer timer;timer.start();
    model->getGeoManager()->slotImportGeoFiles(path);
    while(timer.elapsed()<16000 && sourcePartMap(model,{}).size()<2)ui.wait(70);
    ui.wait(360);
    const auto map=sourcePartMap(model,measurementDocument());
    if(map.size()!=2)return fail(QString("临时装配应有两件，实际 %1").arg(map.size()));
    const auto open=[&](){
        if(!ui.tap(ui.ribbon("装配","mxAssemblyAdvanced")))return false;
        timer.restart();
        while(timer.elapsed()<16000){
            ui.wait(50);panel=ui.visible("mxAssemblyOffset");
            if(!panel || !panel->property("ready").toBool())continue;
            const auto* type=panel->findChild<QComboBox*>("mxMateType");
            return type && type->currentData().toInt()==MxGeo::Width;
        }
        return false;
    };
    if(!open())return fail("高级配合未进入居中");
    const auto pick=[&](glm::vec3 point,double eyeX,int current,int next){
        if(!panel || panel->property("activeSide").toInt()!=current ||
           !fitExerciseGeometry(eyeX,1.,-.35))return false;
        ui.wait(210);
        const auto cam=view->getCameraController();
        const auto xy=cam->worldToScreen(point);
        const MotionViewportPixels px(view,cam->getCameraState());
        const QPoint at(qRound(xy.x/px.xScale),qRound(xy.y/px.yScale));
        const auto pos=canvas->mapFromGlobal(view->mapToGlobal(at));
        detail+=QString(" · %1 (%2, %3)").arg(current).arg(pos.x()).arg(pos.y());
        if(!canvas->rect().contains(pos) || !ui.hover(canvas,pos) || !ui.tap(canvas,pos))return false;
        ui.wait(130);
        return panel && panel->property("activeSide").toInt()==next;
    };
    if(!pick({-7,0,39},.85,0,2))return fail("插入件第一外面");
    if(!pick({-7,0,39},.85,2,2))return fail("同面重复应留在另一外面");
    const auto* duplicate=panel->findChild<QLabel*>("mxMateStatus");
    if(!duplicate || !duplicate->text().contains("不重合"))return fail("重复外面没有提示");
    if(!pick({13,0,39},-.85,2,1))return fail("插入件第二外面");
    if(!pick({-15,-14,12},-.85,1,3))return fail("耳座第一内面");
    if(!pick({15,-14,12},.85,3,-1))return fail("耳座第二内面");
    if(qEnvironmentVariableIsSet("MX_MATE_CLOSE_CHECK"))return shot("pending");
    const auto commit=[&](const QString& expected,const QString& tag){
        ui.wait(160);
        if(!panel || panel->property("previewCount").toInt()!=1)return false;
        auto* ok=panel->findChild<QPushButton*>("mxMateOk");
        auto* status=panel->findChild<QLabel*>("mxMateStatus");
        if(!ok || !status || !ok->isEnabled() || !status->text().contains(expected) ||
           !shot(tag) || !ui.tap(ok))return false;
        ui.wait(320);
        return !panel || !panel->isVisible();
    };
    const auto rows=[](){return measurementDocument().root["assemblyOffsets"].toArray();};
    if(!rows().isEmpty() || !commit("5 / 5 mm","preview"))return fail("四面居中预览或确认");
    const auto verify=[&](double center){
        const auto all=rows();
        if(all.size()!=1)return false;
        const auto row=all.first().toObject();
        const auto moving=row["moving"].toInt(),ref=row["reference"].toInt();
        if(row["type"].toInt()!=MxGeo::Width || row["widthTarget"]!="faces" || moving==ref ||
           moving!=row["movingSecond"].toInt() || ref!=row["referenceSecond"].toInt() ||
           std::abs(row["movingWidth"].toDouble()-20.)>=1.e-3 ||
           std::abs(row["referenceWidth"].toDouble()-30.)>=1.e-3)return false;
        for(const auto& base:{QString("moving"),QString("reference")}){
            const int first=row[base+"Index"].toInt(),second=row[base+"SecondIndex"].toInt();
            if(first<1 || second<1 || first==second)return false;
        }
        auto* mgr=model->getGeoManager()->getGeoPartMgr();
        if(!mgr)return false;
        for(int slot:{moving,ref}){
            auto* part=mgr->getPartPtrById(map.key(slot,-1));
            if(!part || part->getGeoDiscreteData().globalPoints.empty())return false;
            double lo=1.e30,hi=-1.e30;
            for(const auto& entry:part->getGeoDiscreteData().globalPoints){
                const double x=entry.second.x();
                lo=qMin(lo,x);hi=qMax(hi,x);
            }
            detail+=QString(" · 实体 X [%1, %2] mm").arg(lo).arg(hi);
            if(std::abs(lo-(slot==moving?center-10.:-24.))>=1.e-3 ||
               std::abs(hi-(slot==moving?center+10.:24.))>=1.e-3)return false;
        }
        return true;
    };
    if(!verify(0.))return fail("未实际居中");
    const auto initial=rows();
    if(!open())return fail("再次打开高级配合");
    auto* record=panel->findChild<QComboBox*>("mxMateRecord");
    auto* mode=panel->findChild<QComboBox*>("mxMateWidthMode");
    auto* value=panel->findChild<QLineEdit*>("mxMateOffset");
    if(!record || record->count()!=2 || !mode || !value)return fail("编辑控件未就绪");
    record->setCurrentIndex(1);ui.wait(160);
    mode->setCurrentIndex(mode->findData("offset"));ui.wait(130);
    if(!ui.replaceText(value,"0.2 cm") || rows()!=initial || !commit("7 / 3 mm","offset"))
        return fail("按原四面编辑偏置");
    const auto edited=rows();
    if(!verify(2.) || edited.first().toObject()["widthMode"]!="offset" ||
       edited.first().toObject()["id"]!=initial.first().toObject()["id"])return fail("偏置后实体或配合不符");
    if(!undoTrialEdit(model) || rows()!=initial || !verify(0.) ||
       !undoTrialEdit(model,true) || rows()!=edited || !verify(2.))return fail("撤销与重做");
    detail+=" · 四面居中 5/5 mm，重编辑 7/3 mm，撤销重做后实体位置正确";
    return shot("edited");
}
}
