#pragma once

#include "GeometryWorkbench/MxComponentPlacement.h"
#include "MotionCore/MxMotionPackage.h"
#include "MotionCore/MxMateJointAdapter.h"
#include "UiShell/MxMainWindow.h"
#include "UiShell/MxParamWidgets.h"
#include "InputUiChecks.h"
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRepPrimAPI_MakeBox.hxx>
#include <QTemporaryDir>
#include <QTreeWidget>

namespace MxAssemblyChecks {
using Mate=MxGeo::AssemblyMateConstraint;
using Kind=MxGeo::AssemblyMateKind;
template<typename Check> void run(MxUi::MxMainWindow& w,const QDir& out,Check test) {
    using namespace MxInputChecks;
    auto& a=w.assemblyDocument();
    auto* tree=w.modelBrowser();
    auto* vp=w.primaryViewport();
    auto* wb=w.motionWorkbench();
    auto reset=[&](QString name) {
        w.unEditInfoWindow();
        w.setTransformGizmoEnabled(false);
        w.sceneSelection().selectedHits.clear();
        w.sceneSelection().activeAssemblyId=0;
        w.undoStack().clear();
        a.resetToEmptyAssembly(name);
    };
    auto add=[&](const QString& name,const TopoDS_Shape& shape,float x,float y,float z,const char* color) {
        QMatrix4x4 p;p.translate(x,y,z);
        return a.addCustomShapePart(0,name,shape,p,QColor(color));
    };
    auto pos=[&](uint32_t id,QVector3D p=QVector3D()){return a.node(id)->worldTransform.map(p);};
    QString issue;
    auto constrain=[&](uint32_t left,uint32_t right,QVector3D p={},QVector3D q={},bool point=false) {
        Mate m;
        m.kind=right?(point?Kind::PointCoincidence:Kind::Concentric):Kind::FixComponent;
        m.axialOffsetEnabled=right && !point;
        m.movingNodeId=left;m.referenceNodeId=right;
        m.movingLocalPoint=p;m.referenceLocalPoint=q;
        return a.addAssemblyMate(m,issue);
    };
    auto freedom=[&](uint32_t id,int expected) {
        return a.assemblyFreedom(id).contains(QString("剩余自由度 %1").arg(expected));
    };
    auto fit=[&] {
        w.refreshAssemblyTree();pumpUi();
        const auto b=a.computeSceneWorldBounds();
        vp->camera().setStandardView(MxRender::StandardView::IsometricZUp,&b);
        MxRender::MxBgfxContext::instance().requestFrame();pumpUi(120);
    };
    auto capture=[&](QString file) {
        pumpUi(110);w.captureCompositeScreenshot().save(out.filePath(file+".png"));
    };
    auto click=[&](QWidget* widget) {
        pointAt(widget,widget->rect().center());
        clickUi(widget,widget->rect().center());pumpUi();
    };
    auto tick=[&](QCheckBox* check) {
        clickUi(check,QPoint(check->style()->pixelMetric(QStyle::PM_IndicatorWidth)/2,check->height()/2));
        pumpUi();
    };
    reset("双销试装");
    const auto cylinder=BRepPrimAPI_MakeCylinder(8.,30.).Shape();
    const auto ground=add("支座",cylinder,0,0,0,"#568aa0");
    QMatrix4x4 pinPose;pinPose.translate(40,0,33);
    const auto pin=a.createPrimitivePart(0,"销轴",{MxGeo::PrimitiveKind::Cylinder,8.,30.},pinPose,QColor("#df9a50"),issue);
    if(!pin){test("自建圆柱加入装配",false,issue);return;}
    const auto extra=add("销轴",cylinder,85,0,42,"#85ad9c");
    const auto group=a.createSubAssembly(a.rootNodeId(),"组件");
    const auto root=a.rootNodeId();
    bool hierarchy=tree->moveComponentToAssembly(ground,group) && tree->moveComponentToAssembly(pin,group) &&
        pos(pin)==QVector3D(40,0,33) && !tree->moveComponentToAssembly(group,group) && tree->activateAssembly(group);
    const auto orig=pos(ground);
    hierarchy=hierarchy && tree->toggleAssemblyFixation(ground) && freedom(ground,0) && freedom(pin,6);
    const auto initial=a.node(group)->worldTransform;
    auto shift=initial;shift.translate(20,0,0);
    const auto blocked=MxUi::commitGizmoPlacement(&w,group,initial,shift);
    test("装配层级、固定支座、含固定件的子装配拒绝整组移动",hierarchy &&
        blocked.contains("固定") && pos(ground)==orig && pos(pin)==QVector3D(40,0,33),blocked);
    w.switchToPage("装配");
    fit();
    auto* create=MxUi::openAdvancedCadModelingPanel(&w,MxUi::ModelingCommandKind::AssemblyMate);
    if(!create){test("装配配合面板",false,"未能打开");return;}
    auto* left=create->findChild<MxUi::MxTopoPickRowWidget*>("mate_moving");
    auto* right=create->findChild<MxUi::MxTopoPickRowWidget*>("mate_reference");
    auto* diag=create->findChild<QLabel*>("mate_diagnosis");
    auto* flip=create->findChild<QCheckBox*>("mate_flip");
    auto* mode=create->findChild<QComboBox*>("mate_mode");
    auto* keep=create->findChild<QCheckBox*>("mate_continue");
    if(!left||!right||!diag||!flip||!mode||!keep){test("装配配合字段",false,"缺少控件");return;}
    const auto dpr=vp->devicePixelRatioF();
    const int width=qRound(vp->width()*dpr),height=qRound(vp->height()*dpr);
    auto& renderer=MxRender::MxBgfxContext::instance();
    auto pixel=[&](const QVector3D& p) {
        QPointF pt;vp->camera().worldToScreen(p,width,height,pt,nullptr,renderer.homogeneousDepth());
        return (pt/dpr).toPoint();
    };
    auto hit=[&](uint32_t id) {
        MxGeo::SmartPickHit h;h.instanceNodeId=id;h.protoId=a.node(id)->protoId;h.topoKind=MxGeo::TopoKind::Face;
        const auto& faces=a.prototype(h.protoId)->faceMeta;
        for(size_t i=1;i<faces.size();++i)if(faces[i].kind==MxGeo::AnalyticFeatureMeta::FeatureKind::Cylinder) {
            h.subShapeIndex=uint32_t(i);h.worldHitPoint=pos(id,faces[i].origin);break;
        }
        return h;
    };
    auto pick=[&](uint32_t id) {
        const auto p=pixel(pos(id,{0,0,15}));
        pointAt(vp,p);pumpUi();
        const auto actual=w.sceneSelection().hoveredHit;
        clickUi(vp,p);pumpUi();
        return actual==hit(id);
    };
    auto mouse=[&](QEvent::Type type,QPoint p,Qt::KeyboardModifiers mods=Qt::NoModifier) {
        const bool move=type==QEvent::MouseMove;
        QMouseEvent event(type,p,vp->mapToGlobal(p),move?Qt::NoButton:Qt::LeftButton,
            type==QEvent::MouseButtonRelease?Qt::NoButton:Qt::LeftButton,mods);
        QApplication::sendEvent(vp,&event);pumpUi();
    };
    auto editDimension=[&](const QString& text) {
        QRect r;
        auto& fp=w.sceneSelection().featurePreview;
        if(!fp.onDimensionEntered || !renderer.computeFeatureHandleLabelScreenRect(vp->camera(),fp,
           qRound(vp->width()*dpr),qRound(vp->height()*dpr),r))return false;
        const auto p=(QPointF(r.center())/dpr).toPoint();
        clickUi(vp,p);
        mouse(QEvent::MouseButtonDblClick,p);mouse(QEvent::MouseButtonRelease,p);
        auto* edit=vp->dynamicInputHudEdit();
        if(!edit || !vp->isDynamicInputHudVisible())return false;
        keyUi(edit,Qt::Key_A,Qt::ControlModifier);
        for(auto ch:text) {
            QKeyEvent key(QEvent::KeyPress,ch.unicode(),Qt::NoModifier,QString(ch));
            QApplication::sendEvent(edit,&key);
        }
        keyUi(edit,Qt::Key_Return);pumpUi();
        return !vp->isDynamicInputHudVisible();
    };
    fit();pumpUi(110);
    const auto p=pixel(pos(pin,{0,0,29}));
    int index=0,countHits=0;
    const auto hoverSignal=QObject::connect(vp,&MxRender::MxBgfxViewport::hoverHitChanged,vp,
        [&](const MxGeo::SmartPickHit&,int i,int count){index=i;countHits=count;});
    pointAt(vp,p);
    keyUi(vp,Qt::Key_Tab);
    const auto firstLayer=w.sceneSelection().hoveredHit;
    const bool tab=index>1 && countHits>1 && firstLayer.isValid();
    mouse(QEvent::MouseButtonPress,p,Qt::AltModifier);
    mouse(QEvent::MouseButtonRelease,p,Qt::AltModifier);
    QObject::disconnect(hoverSignal);
    test("Tab 与 Alt 加左键切换遮挡候选，不提交",tab && left->hits().empty() && right->hits().empty() &&
        w.sceneSelection().hoveredHit.isValid() && !(firstLayer==w.sceneSelection().hoveredHit),
        QString("候选 %1/%2").arg(index).arg(countHits));
    const bool first=pick(ground);
    const bool switched=right->hits().size()==1 && right->hits().front().instanceNodeId==ground &&
        left->hits().empty() && MxUi::MxPickTargetHub::instance().isActiveOwner(left);
    const bool second=pick(pin);
    test("先选固定件再选自建圆柱销，真实视口拾取并自动交换",first && switched && second &&
         create->okButton()->isEnabled() && pos(ground)==orig && qAbs(pos(pin).x())<1.e-5,
         QString("%1 / %2 / %3  ").arg(first).arg(switched).arg(second)+diag->text());
    if(!switched || !second) {
        left->setHits({hit(pin)},&a,true);right->setHits({hit(ground)},&a,true);
    }
    capture("mate-fixed-first");
    auto clickArrow=[&] {
        QRect rect;
        if(!renderer.computeFeatureHandleLabelScreenRect(vp->camera(),w.sceneSelection().featurePreview,width,height,rect))return false;
        clickUi(vp,(QPointF(rect.center())/dpr).toPoint());pumpUi();
        return true;
    };
    const bool turned=clickArrow() && flip->isChecked() && clickArrow() && !flip->isChecked();
    test("视口点击方向手柄，翻向再恢复",turned,diag->text());
    mode->setCurrentIndex(1);
    tick(keep);
    click(create->applyButton());
    test("临时吸附、连续沿用参考件、保留六自由度",a.assemblyMates().size()==1 && freedom(pin,6) &&
        qAbs(pos(pin).x())<1.e-5 && !right->hits().empty() && left->hits().empty(),diag->text());
    w.unEditInfoWindow();w.undoStack().undo();
    test("撤销临时吸附",pos(pin)==QVector3D(40,0,33) && pos(ground)==orig);
    w.sceneSelection().selectedHits.clear();
    create=MxUi::openAdvancedCadModelingPanel(&w,MxUi::ModelingCommandKind::AssemblyMate);
    auto* lhs=create->findChild<MxUi::MxTopoPickRowWidget*>("mate_moving");
    auto* rhs=create->findChild<MxUi::MxTopoPickRowWidget*>("mate_reference");
    lhs->setHits({hit(pin)},&a,true);rhs->setHits({hit(extra)},&a,true);
    test("拒绝在激活层级以外配合",!create->okButton()->isEnabled());
    rhs->setHits({hit(ground)},&a,true);
    click(create->okButton());
    test("先销后座，保存同轴后保留两个自由度",a.assemblyMates().size()==2 && freedom(pin,2) &&
        qAbs(pos(pin).x())<1.e-5 && pos(ground)==orig,a.assemblyFreedom(pin));
    const auto p0=a.node(pin)->worldTransform;
    auto p1=p0;p1.translate(3,8,5);
    const auto dragged=MxUi::commitGizmoPlacement(&w,pin,p0,p1);
    test("斜拖投影至轴线，保留允许的轴向行程",qAbs(pos(pin).x())<1.e-4 &&
        qAbs(pos(pin).y())<1.e-4 && qAbs(pos(pin).z()-38)<1.e-4,dragged+" "+QString::number(pos(pin).z()));
    tree->activateAssembly(root);
    auto tilted=a.node(extra)->worldTransform;
    tilted.rotate(39,1,0,0);
    a.setNodeWorldTransform(extra,tilted);
    fit();
    tree->selectNodeById(pin);
    w.sceneSelection().selectedHits.clear();
    w.setTransformGizmoEnabled(true);pumpUi();
    const auto from=pixel(w.transformGizmo().pivotWorld());
    const auto to=pixel(pos(extra,{0,0,15}));
    mouse(QEvent::MouseButtonPress,from);
    mouse(QEvent::MouseMove,to);
    mouse(QEvent::MouseButtonRelease,to);
    const auto axis=w.transformGizmo().zDirection();
    test("操纵器中心吸附到斜轴，不移动零件",w.transformGizmo().targetNodeId()==extra &&
        qAbs(QVector3D::dotProduct(axis,tilted.mapVector({0,0,1})))>.999f && a.node(extra)->worldTransform==tilted,
        QString("目标 %1，Z=(%2,%3,%4)").arg(w.transformGizmo().targetNodeId()).arg(axis.x()).arg(axis.y()).arg(axis.z()));
    capture("gizmo-attach");w.setTransformGizmoEnabled(false);
    if(a.assemblyMates().size()==2) {
        const auto id=a.assemblyMates().back().mateId;
        auto* panel=MxUi::openEditAssemblyMatePanel(&w,id);
        auto* axial=panel->findChild<QCheckBox*>("mate_axial");
        tick(axial);
        const bool changed=editDimension("1.2 cm");
        const auto label=w.sceneSelection().featurePreview.handleLabel;
        if(panel->okButton()->isEnabled())click(panel->okButton());else w.unEditInfoWindow();
        test("双击视口偏置，带单位输入并提交",changed && a.assemblyMate(id) && a.assemblyMate(id)->axialOffsetEnabled &&
            qAbs(a.assemblyMate(id)->offsetOrAngle-12.)<1.e-6,label);
    }
    reset("闭环四杆");
    const auto block=BRepPrimAPI_MakeBox(20.,200.,12.).Shape();
    const auto base=add("机架",block,0,0,0,"#8D9CA9");
    const auto arm=add("左臂",block,0,0,0,"#3B98A7");
    const auto link=add("连杆",block,0,200,0,"#E6994B");
    const auto follower=add("右臂",block,400,0,0,"#3B98A7");
    const QVector3D span{400,0,0},up{0,200,0};
    const bool assembled=constrain(base,0) && constrain(arm,base) && constrain(link,arm,{},up) &&
        constrain(follower,base,{},span) && constrain(link,follower,span,up);
    test("平行四边形四铰闭环，活动臂保留一个自由度",assembled && freedom(arm,1),issue+a.assemblyFreedom(arm));
    const auto neutral=a.node(arm)->worldTransform;
    auto desired=neutral;desired.rotate(-30,0,0,1);
    const auto motion=MxUi::commitGizmoPlacement(&w,arm,neutral,desired);
    const auto c=pos(link,span);
    const double residual=(c-pos(follower,up)).length();
    test("四杆联动，固定端不动且孔心重合",pos(base)==QVector3D() && (pos(follower)-span).length()<1.e-4 &&
        (pos(arm,up)-pos(link)).length()<1.e-4 && (c-QVector3D(500,173.20508f,0)).length()<1.e-4 && residual<1.e-4,
        QString("C=(%1,%2,%3) mm，孔心误差 %4 mm  ").arg(c.x(),0,'f',6).arg(c.y(),0,'f',6).arg(c.z()).arg(residual)+motion);
    reset("球心定位");
    const auto ref=add("支座",block,0,0,0,"#6794A7");
    const auto rod=add("拉杆",block,20,10,15,"#D08A42");
    const bool firstBall=constrain(ref,0) && constrain(rod,ref,{},{},true) && freedom(rod,3);
    const bool both=constrain(rod,ref,up,up,true) && freedom(rod,1);
    test("单球心剩三转动，两球心剩绕连线转动",firstBall && both,a.assemblyFreedom(rod));
    const auto folder=qEnvironmentVariable("MX_ASSEMBLY_CASE_DIR");
    if(!folder.isEmpty()) {
        QDir cases(folder);
        const auto files=cases.entryList({"*.zip"},QDir::Files,QDir::Name);
        test("试装工程包数量",files.size()>=4,QString::number(files.size()));
        for(const auto& file:files) {
            issue.clear();const auto path=cases.absoluteFilePath(file);
            bool loaded=wb->importMotionModelFile(path,&issue);
            const auto count=a.assemblyMates().size();
            bool fixed=false;
            for(const auto& mate:a.assemblyMates())if(mate.kind==Kind::FixComponent && !mate.suppressed)fixed=true;
            bool ok=loaded && fixed && a.solveAssemblyMates(&issue);
            const int caseId=file.left(2).toInt();
            if(ok && caseId>=1 && caseId<=4) {
                auto preview=wb->motionDocument();
                const auto bindings=preview.bodyPartBindings;
                const auto list=MxMateJoints::fromAssembly(a,preview);
                QVector<int> chosen;QStringList skipped;
                for(int i=0;i<list.size();++i) {
                    if(list[i].allowed())chosen<<i;
                    else skipped<<list[i].label+" "+list[i].reason;
                }
                QString notes;
                const bool appended=MxMateJoints::appendSelected(preview,list,chosen,notes);
                QStringList types;
                for(const auto& v:preview.collection("joints"))types<<v.toObject().value("jointType").toString();
                int duplicates=0;
                for(const auto& p:MxMateJoints::fromAssembly(a,preview))if(p.allowed())++duplicates;
                const int revolute=caseId==1?1:caseId==2?4:caseId==3?0:6;
                const int cylindrical=caseId==4?1:0;
                const int spherical=caseId==3?2:0;
                const bool verified=appended && !duplicates && preview.bodyPartBindings==bindings &&
                    types.size()==revolute+cylindrical+spherical &&
                    types.count("Revolute")==revolute && types.count("Cylindrical")==cylindrical &&
                    types.count("Spherical")==spherical;
                test("装配原工程转副、保留绑定并拒绝重复 "+file,verified,
                     QString("绑定 %1，新增 %2 · ").arg(bindings.size()).arg(types.size())+types.join(", ")+
                     (verified?QString():notes+skipped.join(" / ")));
            }
            QString detail=QString("%1 零件，%2 配合").arg(a.totalLeafInstanceCount()).arg(count);
            if(file.startsWith("02")) {
                ok=ok && a.totalLeafInstanceCount()==4 && count>=5 && freedom(3,1);
                detail+=" "+a.assemblyFreedom(3);
            }
            if(file.startsWith("03")) {
                ok=ok && a.totalLeafInstanceCount()==3 && count==4 && freedom(4,1);
                detail+=" "+a.assemblyFreedom(4);
            }
            if(loaded) {
                w.switchToPage("装配");fit();capture("case-"+file.left(2));
                if(caseId==1 && a.node(2) && a.node(3) && a.node(4)) {
                    // 原工程中两根销同名。直接投递视口点击，禁止用预设拾取结果代替。
                    for(int pass=0;pass<3;++pass) {
                        w.sceneSelection().selectedHits.clear();
                        auto* panel=MxUi::openAdvancedCadModelingPanel(&w,MxUi::ModelingCommandKind::AssemblyMate);
                        auto* mov=panel?panel->findChild<MxUi::MxTopoPickRowWidget*>("mate_moving"):nullptr;
                        auto* ref=panel?panel->findChild<MxUi::MxTopoPickRowWidget*>("mate_reference"):nullptr;
                        auto* kind=panel?panel->findChild<QComboBox*>("mate_kind"):nullptr;
                        auto* msg=panel?panel->findChild<QLabel*>("mate_diagnosis"):nullptr;
                        if(!mov || !ref || !kind || !msg){test("01 装配面板",false,"字段缺失");w.unEditInfoWindow();break;}
                        kind->setCurrentIndex(kind->findData(int(Kind::Concentric)));
                        fit();
                        if(pass==0) {
                            test("01 空配合面板无常驻说明",msg->text().isEmpty() && !msg->isVisible(),msg->text());
                            capture("case-01-pick");
                        }
                        auto pickWall=[&](QVector3D point,uint32_t id,double radius) {
                            QPointF pt;
                            vp->camera().worldToScreen(point,qRound(vp->width()*dpr),qRound(vp->height()*dpr),pt,nullptr,renderer.homogeneousDepth());
                            const auto p=(pt/dpr).toPoint();
                            pointAt(vp,p);pumpUi(100);
                            const auto h=w.sceneSelection().hoveredHit;
                            clickUi(vp,p);pumpUi(100);
                            return h.instanceNodeId==id && h.topoKind==MxGeo::TopoKind::Face &&
                                qAbs(h.worldFeature.radius-radius)<1.e-3;
                        };
                        const auto before=a.capturePositions();
                        const auto home=pos(3);
                        if(pass==1)click(mov->findChild<QPushButton*>());
                        bool picked=pickWall({-43,0,20},2,14) && ref->primaryNodeId()==2 && !mov->primaryNodeId();
                        if(pass!=0)click(ref->findChild<QPushButton*>());
                        if(pass==2) {
                            picked=pickWall({-27,-18,16},2,24) && picked && ref->primaryNodeId()==2 &&
                                qAbs(ref->hits().front().worldFeature.radius-24)<1.e-3;
                        }
                        picked=pickWall({-62,-58,70},3,13.8) && picked;
                        const auto displacement=pos(3)-home;
                        const auto preview=msg->text();
                        const bool aligned=picked && mov->primaryNodeId()==3 && ref->primaryNodeId()==2 &&
                            panel->okButton()->isEnabled() && (displacement-QVector3D(19,58,0)).length()<1.e-4;
                        if(pass==1) {
                            const auto movable=mov->findChild<QPushButton*>()->text();
                            const auto fixed=ref->findChild<QPushButton*>()->text();
                            test("01 配合显示零件名称和实际位移",movable=="台阶销" && fixed=="双孔轴承座" &&
                                !preview.contains('#') && preview.contains("19") && preview.contains("58"),
                                movable+" / "+fixed+"  "+preview);
                            capture("case-01-fixed-first");
                        }
                        if(aligned)click(panel->okButton());else w.unEditInfoWindow();
                        const auto after=a.capturePositions();
                        const bool committed=aligned && a.assemblyMates().size()==count+1 && freedom(3,2) &&
                            before.localPoses.at(2)==after.localPoses.at(2) && before.localPoses.at(4)==after.localPoses.at(4);
                        if(aligned)w.undoStack().undo();
                        test(pass==0?"01 孔壁后直接选橙销":pass==1?"01 孔壁后单击参考件再选橙销":"01 重选固定参考面再选橙销",
                             committed && pos(3)==home && a.assemblyMates().size()==count,
                             QString("拾取 %1，预览位移 %2 %3 %4 mm  ").arg(picked).arg(displacement.x()).arg(displacement.y()).arg(displacement.z())+preview);
                    }
                }
                if(file.startsWith("02") || file.startsWith("04")) {
                    const bool four=file.startsWith("02");
                    uint32_t id=0;
                    for(const auto& m:a.assemblyMates())if(m.kind==Kind::Angle && m.suppressed)id=m.mateId;
                    const auto before=a.capturePositions();
                    auto* panel=id?MxUi::openEditAssemblyMatePanel(&w,id):nullptr;
                    auto* enabled=panel?panel->findChild<QCheckBox*>("mate_enabled"):nullptr;
                    pumpUi();
                    if(enabled && !enabled->isChecked())tick(enabled);
                    const bool edited=editDimension(four?"60":"80");
                    if(panel)capture("case-"+file.left(2)+"-angle");
                    if(panel && panel->okButton()->isEnabled())click(panel->okButton());else w.unEditInfoWindow();
                    const auto active=id?*a.assemblyMate(id):Mate{};
                    const bool accepted=edited && !active.suppressed && qAbs(active.offsetOrAngle-(four?60.:80.))<1.e-7;
                    int moved=0;double error=0;
                    for(const auto& n:a.nodes())if(!n.isSubAssembly && before.localPoses.at(n.nodeId)!=n.localTransform)++moved;
                    for(const auto& m:a.assemblyMates())if(!m.suppressed)error=std::max(error,double(m.maxError));
                    test("安装角修改并启用 "+file,accepted && moved>0 && error<1.e-4,
                        QString("角度 %1°，随动 %2，最大偏差 %3  ").arg(active.offsetOrAngle).arg(moved).arg(error)+issue);
                    if(accepted)capture("case-"+file.left(2)+"-committed");
                }
                ok=ok && wb->importMotionModelFile(path,&issue) && count==a.assemblyMates().size();
            }
            test("工程导入、约束重算与重开 "+file,ok,detail+" "+issue);
        }
    }
}
}
