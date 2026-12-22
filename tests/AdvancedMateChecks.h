#pragma once

#include "MateRecognitionChecks.h"
#include "MotionCore/MxMateJointChecks.h"
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepPrimAPI_MakeSphere.hxx>

namespace MxAdvancedMateChecks {
using namespace MxUi::AdvancedMate;
using namespace MxUi::MateRecognition;
template<typename Check>
void run(MxUi::MxMainWindow& w,const QDir& output,Check test){
    using namespace MxInputChecks;
    QString error;
    auto at=[](float x,float y=0,float z=0) {QMatrix4x4 pose;pose.translate(x,y,z);return pose;};
    auto box=[](double x,double y,double z,double w,double d,double h){
        return BRepPrimAPI_MakeBox(gp_Pnt(x,y,z),w,d,h).Shape();
    };
    auto cylinder=[](double x,double r){return BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(x,0,0),gp_Dir(0,0,1)),r,12).Shape();};
    auto nearTo=[](double a,double b){return std::abs(a-b)<.0001;};
    const auto tongue=box(-10,-8,0,20,16,15);
    const auto fork=BRepAlgoAPI_Cut(box(-20,-12,-10,40,24,30),box(-15,-14,-5,30,28,28)).Shape();
    auto assemble=[&](Doc& doc,const TopoDS_Shape& shape,const QString& name,const QMatrix4x4& pose={},QString color="#9bb5c7"){
        return doc.addCustomShapePart(0,name,shape,pose,QColor(color));
    };
    auto& doc=w.assemblyDocument();
    auto* wb=w.motionWorkbench();
    w.unEditInfoWindow();w.setTransformGizmoEnabled(false);
    w.sceneSelection().selectedHits.clear();w.sceneSelection().activeAssemblyId=0;
    w.undoStack().clear();doc.resetToEmptyAssembly("耳座居中");
    const auto base=assemble(doc,fork,"双耳支座");
    const auto insert=assemble(doc,tongue,"插入连杆",{},"#d6a45e");
    auto find=[&](const Doc& scene,K k) {
        for(const auto& c:candidates(scene,0.))if(c.mate.kind==k)return c.mate;
        return Mate{};
    };
    const auto original=doc.capturePositions();
    auto width=find(doc,K::Width);
    const bool recognized=width.kind==K::Width && width.movingNodeId==insert && width.referenceNodeId==base &&
        width.parameters.value("movingSecond").toInt()==int(insert) && width.parameters.value("referenceSecond").toInt()==int(base) &&
        nearTo(width.parameters.value("movingWidth").toDouble(),20.) && nearTo(width.parameters.value("referenceWidth").toDouble(),30.);
    test("实体四面居中候选",recognized);
    if(!recognized)return;
    auto obstruction=[&](const TopoDS_Shape& item,const QString& name) {
        Doc temp;temp.resetToEmptyAssembly("遮挡");
        const auto shell=assemble(temp,fork,"双耳座");
        const auto part=assemble(temp,item,name);
        auto has=[&]() {
            for(const auto& candidate:candidates(temp,0.)){
                const auto& m=candidate.mate;
                if(m.kind==K::Width && m.movingNodeId==part && m.referenceNodeId==shell)return true;
            }
            return false;
        };
        const bool visible=has();
        assemble(temp,box(-13,-10,-1,1,20,17),"遮挡板");
        test(name+" 与内壁间新增隔板后不误识别居中",visible && !has());
    };
    obstruction(tongue,"平面插入件");obstruction(cylinder(0,8),"销轴");
    const auto sign=width.referenceLocalAxis.x();
    auto x=[&](){return doc.node(insert)->worldTransform(0,3)*sign;};
    test("居中确认保持位置并排除重复",commit(doc,{width},error) && nearTo(x(),0) &&
         find(doc,K::Width).kind!=K::Width && !doc.addAssemblyMate(width,error),error);
    doc.restorePositions(original);
    for(QString mode:{"center","ratio","offset","free"}){
        auto draft=width;
        draft.parameters["widthMode"]=mode;
        draft.offsetOrAngle=mode=="ratio"?.75:mode=="offset"?2.:0.;
        doc.setNodeWorldTransform(insert,at(sign*4));
        const bool ok=doc.addAssemblyMate(draft,error)!=0;
        const double expected=mode=="ratio"?2.5:mode=="offset"?2.:mode=="free"?4.:0.;
        test("宽度定位 "+mode,ok && nearTo(x(),expected),QString::number(x())+" "+error);
        doc.setNodeWorldTransform(insert,at(sign*11,3));
        const bool drag=doc.solveDrivenMates({insert},true,&error);
        test("试拖至边界与沿面移动 "+mode,drag && nearTo(x(),mode=="free"?5.:expected) &&
             nearTo(doc.node(insert)->worldTransform(1,3),3),QString::number(x())+" "+error);
        doc.restorePositions(original);
    }
    auto tooLarge=width;tooLarge.parameters["movingWidth"]=31.;
    test("插入件过宽不写入",!doc.addAssemblyMate(tooLarge,error) && doc.assemblyMates().empty() &&
         original.localPoses==doc.capturePositions().localPoses,error);
    w.switchToPage("装配");w.refreshAssemblyTree();
    auto* viewport=w.primaryViewport();
    const auto bounds=doc.computeSceneWorldBounds();
    viewport->camera().setStandardView(MxRender::StandardView::IsometricZUp,&bounds);
    MxRender::MxBgfxContext::instance().requestFrame();pumpUi(150);
    auto* command=w.findChild<QToolButton*>("mxAssemblyAdvancedMates");
    if(command)command->click();pumpUi();
    auto* panel=w.findChild<MxUi::MxActionPanelFrame*>("mate_create");
    test("装配页高级配合入口",panel && panel->isVisible());if(!panel)return;
    auto* kind=panel->findChild<QComboBox*>("mate_kind");
    auto* widthMode=panel->findChild<QComboBox*>("mate_width_mode");
    auto* diagnosis=panel->findChild<QLabel*>("mate_diagnosis");
    bool types=kind && kind->currentData().toInt()==int(K::Width);
    for(int k=int(K::Width);types && k<=int(K::EqualSpacing);++k){
        kind->setCurrentIndex(kind->findData(k));types=kind->currentData().toInt()==k && !kind->currentText().isEmpty();
    }
    test("高级方式与选择区切换",types);
    if(!types || !widthMode || !diagnosis)return;
    kind->setCurrentIndex(kind->findData(int(K::Width)));
    auto fill=[&](const char* field,QString prefix){
        auto* pick=panel->findChild<MxUi::MxTopoPickRowWidget*>(field);
        if(!pick || !pick->isVisible())return false;
        auto& hub=MxUi::MxPickTargetHub::instance();
        const auto hit=restore(doc,width,prefix);
        const bool received=hub.dispatchViewportHit(doc,hit,0.);
        pumpUi();
        return received && !pick->hits().empty() && pick->hits().front()==hit;
    };
    const bool pickedFirst=fill("mate_moving","moving");
    const bool duplicate=fill("mate_moving_second","moving");
    test("重复选同一面立即提示并保留当前行",pickedFirst && !duplicate && !panel->okButton()->isEnabled() &&
         diagnosis->text().contains("不重合"),diagnosis->text());
    const bool four=pickedFirst && fill("mate_moving_second","movingSecond") &&
                    fill("mate_reference","reference") && fill("mate_reference_second","referenceSecond");
    test("四行几何输入预览等隙",four && panel->okButton()->isEnabled() &&
        diagnosis->text().contains("5 / 5 mm") && doc.assemblyMates().empty(),diagnosis->text());
    pumpUi(200);panel->grab().save(output.filePath("width.png"));
    viewport->grabFramebufferImage().save(output.filePath("fork.png"));
    widthMode->setCurrentIndex(widthMode->findData("offset"));
    auto* offset=panel->findChild<QLineEdit*>("mate_offset");
    auto change=[&](QString value){
        offset->setText(value);QMetaObject::invokeMethod(offset,"editingFinished",Qt::DirectConnection);pumpUi();
    };
    if(!offset)return;
    change("6 mm");test("偏置越界拒绝",!panel->okButton()->isEnabled() && nearTo(x(),0),diagnosis->text());
    change("0.2 cm");test("偏置换算后预览两侧间隙",panel->okButton()->isEnabled() && nearTo(x(),2.) &&
                        diagnosis->text().contains("7 / 3 mm"),diagnosis->text());
    if(!panel->okButton()->isEnabled())return;
    panel->okButton()->click();pumpUi(100);
    test("确认建立一项",doc.assemblyMates().size()==1 && nearTo(x(),2.));
    if(doc.assemblyMates().empty())return;
    const auto id=doc.assemblyMates().front().mateId;
    w.undoStack().undo();const bool undone=doc.assemblyMates().empty() && nearTo(x(),0.);
    w.undoStack().redo();test("撤销重做恢复姿态和四面",undone && nearTo(x(),2.) && doc.assemblyMate(id));
    QTemporaryDir tmp;const auto saved=tmp.filePath("centering.zip");
    const bool reload=wb->exportMotionModelFile(saved,&error) && wb->importMotionModelFile(saved,&error);
    const auto* restored=doc.assemblyMate(id);
    test("工程重开与宽度参数",reload && restored && restored->parameters.value("movingSecond").toInt()==int(insert) &&
         nearTo(x(),2.) && doc.solveAssemblyMates(&error),error);
    if(!restored)return;
    panel=MxUi::openEditAssemblyMatePanel(&w,id);pumpUi();
    auto* mode=panel->findChild<QComboBox*>("mate_width_mode");
    test("双击编辑回读偏置",mode && mode->currentData().toString()=="offset" && panel->okButton()->isEnabled());
    if(!mode)return;
    mode->setCurrentIndex(mode->findData("center"));pumpUi();
    const bool preview=nearTo(x(),0.);w.unEditInfoWindow();pumpUi();
    test("取消编辑恢复原有偏置",preview && nearTo(x(),2.));
    panel=MxUi::openEditAssemblyMatePanel(&w,id);pumpUi();
    panel->findChild<QComboBox*>("mate_width_mode")->setCurrentIndex(0);
    panel->okButton()->click();pumpUi();
    test("重新提交保留原配合",doc.assemblyMates().size()==1 && nearTo(x(),0.) && doc.assemblyMate(id));

    Doc scene;scene.resetToEmptyAssembly("数值试验");
    const auto a=assemble(scene,tongue,"左件"),b=assemble(scene,fork,"参考件"),c=assemble(scene,tongue,"右件",at(20));
    const auto initial=scene.capturePositions();
    auto prepare=[&](K k,float x0=10.f,float y=0.f,float z=0.f){
        scene.restorePositions(initial);
        scene.setNodeWorldTransform(a,at(x0,y,z));
        Mate m;m.kind=k;m.movingNodeId=a;m.referenceNodeId=b;return m;
    };
    auto pos=[&]{return scene.node(a)->worldTransform.map(V());};
    auto run=[&](const Mate& m,V goal) {
        const auto result=scene.addAssemblyMate(m,error);
        test(MxGeo::advancedMateLabel(m.kind)+" 几何位置",result && (pos()-goal).length()<1.e-4f,
             QString("(%1, %2, %3) ").arg(pos().x()).arg(pos().y()).arg(pos().z())+error);
    };
    auto m=prepare(K::PointOnLine,10,2,3);run(m,{0,0,3});
    m=prepare(K::PointOnPlane,1,2,3);run(m,{1,2,0});
    m=prepare(K::LineOnPlane,1,2,3);m.movingLocalAxis=V(1,0,0);run(m,{1,2,0});
    m=prepare(K::DistanceRange,1,2,8);m.parameters={{"min",1},{"max",5}};run(m,{1,2,5});
    scene.setNodeWorldTransform(a,at(2,0,-1));
    test("距离下限试拖",scene.solveDrivenMates({a},true,&error) && nearTo(pos().z(),1.),error);
    m=prepare(K::AngleRange,0);m.parameters={{"min",15},{"max",25}};
    auto angle=[&](){const auto v=scene.node(a)->worldTransform.mapVector({0,0,1});return std::atan2(std::hypot(v.x(),v.y()),v.z())*180./3.141592653589793;};
    test("平行起步角度下限",scene.addAssemblyMate(m,error) && nearTo(angle(),15.),error);
    QMatrix4x4 turn;turn.rotate(52,1,0,0);scene.setNodeWorldTransform(a,turn);
    test("角度上限试拖",scene.solveDrivenMates({a},true,&error) && nearTo(angle(),25.),error);
    m=prepare(K::Symmetry,3);m.parameters={{"third",int(c)},{"thirdPoint",xyz({})},{"thirdAxis",xyz({1,0,0})}};
    run(m,{40,0,0});
    m=prepare(K::EqualSpacing,3);m.parameters={{"third",int(c)},{"thirdPoint",xyz({})}};run(m,{10,0,0});
    m=prepare(K::SlotMate,10,5,2);m.parameters={{"min",-5},{"max",5},{"referenceX",xyz({1,0,0})}};run(m,{5,0,0});
    m=prepare(K::Tangent,1,0,5);m.parameters={{"tangentKind","spherePlane"},{"movingRadius",2.}};run(m,{1,0,2});
    m=prepare(K::Tangent,1,0,5);m.movingLocalAxis={1,0,0};m.parameters={{"tangentKind","cylinderPlane"},{"movingRadius",2.}};run(m,{1,0,2});
    m=prepare(K::Tangent,1);m.parameters={{"tangentKind","cylinderCylinder"},{"movingRadius",2.},{"referenceRadius",3.}};run(m,{5,0,0});
    m=prepare(K::FrameAlign,5);m.parameters={{"movingX",xyz({1,0,0})},{"referenceX",xyz({1,0,0})}};
    scene.setNodeWorldTransform(a,turn);run(m,{});test("坐标系角度对齐",nearTo(angle(),0.));
    m=prepare(K::Concentric,5,0,8);lock(scene,m);
    test("锁定旋转仍可滑动",scene.addAssemblyMate(m,error) && nearTo(pos().z(),8.) && nearTo(pos().x(),0.),error);
    QMatrix4x4 axial;axial.translate(0,0,11);axial.rotate(40,0,0,1);scene.setNodeWorldTransform(a,axial);
    test("同轴锁转试拖",scene.solveDrivenMates({a},true,&error) && nearTo(scene.node(a)->worldTransform(0,0),1.) && nearTo(pos().z(),11.),error);
    auto motion=MxMateJoints::fixture(int(a),int(b));
    const auto proposal=MxMateJoints::fromAssembly(scene,motion);
    test("锁转同轴转移动副",proposal.size()==1 && proposal.first().type=="Translational" &&
         proposal.first().title()=="移动副" && MxMateJoints::appendSelected(motion,proposal,{0},error) &&
         motion.collection("joints").at(0).toObject()["jointType"]=="Translational",error);
    motion=MxMateJoints::fixture(int(a),int(b));
    scene.setNodeWorldTransform(a,axial);
    const auto mismatch=MxMateJoints::fromAssembly(scene,motion);
    test("实际锁转角不符拒绝转换",mismatch.size()==1 && !mismatch.first().allowed() && mismatch.first().reason.contains("锁转"));
    if(scene.solveDrivenMates({a},true,&error)){
        m.axialOffsetEnabled=true;m.offsetOrAngle=11.;
        const auto id0=scene.assemblyMates().front().mateId;
        const bool full=scene.updateAssemblyMate(id0,m,error);
        const auto denied=MxMateJoints::fromAssembly(scene,motion);
        test("锁转并指定轴向位置不转副",full && denied.size()==1 && !denied.first().allowed(),error);
    }
    m=prepare(K::RigidGroup,3);m.parameters={{"relativeTransform",QJsonArray{1,0,0,3,0,1,0,0,0,0,1,0,0,0,0,1}}};
    const bool rigid=scene.addAssemblyMate(m,error);scene.setNodeWorldTransform(a,at(12));
    test("刚性组合反向带动参考件",rigid && scene.solveDrivenMates({a},true,&error) && nearTo(scene.node(b)->worldTransform(0,3),9.),error);
    scene.resetToEmptyAssembly("圆柱相切");assemble(scene,cylinder(0,5),"左");assemble(scene,cylinder(8,3),"右");
    m=find(scene,K::Tangent);
    test("相切候选确认",m.kind==K::Tangent && commit(scene,{m},error),error);
    scene.resetToEmptyAssembly("镜像");assemble(scene,tongue,"左",at(-20));assemble(scene,tongue,"右",at(20));
    assemble(scene,box(0,-10,0,3,20,15),"中面");
    m=find(scene,K::Symmetry);
    test("对称候选确认",m.kind==K::Symmetry && commit(scene,{m},error),error);
}
}
