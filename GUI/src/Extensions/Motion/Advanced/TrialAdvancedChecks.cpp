#include "TrialDesktopActions.h"
#include "TrialPanels.h"
#include "TrialReferenceGeometry.h"
#include "MxSweepDisplay.h"
#include "mxr/label/mSymbolController.h"
#include "MotionPanelHub.h"
#include "MotionMeasurementPanels.h"
#include "TrialAssemblyMap.h"
#include "TrialMates.h"
#include "TrialMateModel.h"
#include "MxMotionCadLinks.h"
#include <BRepPrimAPI_MakeCylinder.hxx>
#include <BRep_Builder.hxx>
#include <TopoDS_Compound.hxx>
#include <QTemporaryDir>
#include <QJsonDocument>
#include "mGeoManager.h"
#include "mGeoPartManager.h"
#include "mGeoNeutralDataManager.h"
#include "mxr/view/CCSMPreRender.h"
#include "mxr/view/CCSMRendWidget.h"
#include <QOpenGLWidget>
#include <QToolButton>
#include <QComboBox>
#include <QDialog>
#include <QTableWidget>
#include <QShortcut>
#include <QTreeWidget>
#include <QLineEdit>
#include <QPushButton>
#include <QMouseEvent>
#include <QElapsedTimer>
#include <QPointer>
#include <QRegularExpression>
#include "MotionViewportNavigation.h"
#include <QPainter>
#include "MxMotionGeometry.h"
#include "MxFlexStressRecovery.h"
#include "NativeMotionLoadExport.h"
#include "NativeKinematicStudy.h"
#include "NativeMotionGeometry.h"
#include "NativeFlexSettings.h"
#include "NativeFlexInterfaces.h"
#include "NativeReducedAutoFlex.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"
#include <QApplication>
#include <QTextStream>
#include <QTreeWidget>
#include <QTableView>
#include <QPlainTextEdit>
#include <QTabWidget>
#include "TrialStudySolver.h"
#include "TrialMates.h"
#include <cmath>

namespace MxMotionExt {
namespace Trial {bool editFlexInterfaces(QWidget*,Model*,const NativeMotionDocument&,QJsonObject&);}
namespace {
using namespace MotionOcc;
QPushButton* commandButton(QWidget* dlg,const QString& label){
    for(auto* b:dlg->findChildren<QPushButton*>())
        if(b->text().remove('&')==label || b->property("mxActionId")==label || b->objectName()==label)return b;
    return nullptr;
}
bool press(QWidget* dlg,const QString& label) {
    auto* b=commandButton(dlg,label);
    if(!b || !b->isEnabled())return false;
    QPointer<QWidget> guard(dlg);b->click();
    if(label=="生成") {
        QElapsedTimer t;t.start();
        while(guard && dlg->property("calculating").toBool() && t.elapsed()<90000){
            QEventLoop loop;QTimer::singleShot(20,&loop,&QEventLoop::quit);loop.exec();
        }
        return guard && !dlg->property("calculating").toBool();
    }
    return true;
}
// 空间四杆练习的三个活动构件。按原始 STEP 实体边界复核，最长边约 146.389 mm，
// 底座长 281 mm，参考系为地面时不参与自适应网格定标。旧 5.62 mm 档另作定长复算。
bool completeFourbarSweep(const MxMotionCore::SweepResult& s) {
    constexpr double cell=2.928;
    if(s.included.size()!=3 || s.skipped.size()!=1 || !s.skipped.front().startsWith("B0 ") ||
       std::abs(s.cellMm-cell)>1.e-9 || s.partial || s.safetyMm!=0. ||
       !(s.stepBoundMm>0. && s.stepBoundMm<=cell) || s.samples.size()!=s.poses ||
       s.voxels!=25894 || std::abs(s.volumeMm3-25894*cell*cell*cell)>1.e-6)return false;
    const std::array<size_t,3> expected{36,31,25};
    std::array<size_t,3> count{},last{};
    std::array<double,3> time{};
    for(const auto& at:s.samples){
        if(at.body<1 || at.body>3 || at.first>at.last || at.last>200)return false;
        const size_t i=size_t(at.body-1);
        if(!count[i] && (at.first!=0 || std::abs(at.seconds)>1.e-9))return false;
        if(count[i] && (at.seconds<=time[i] || at.last>last[i]+10))return false;
        ++count[i];last[i]=at.last;time[i]=at.seconds;
    }
    for(size_t i=0;i<expected.size();++i)
        if(count[i]!=expected[i] || last[i]!=200 || std::abs(time[i]-.4)>1.e-9)return false;
    return true;
}
double firstSample(const RigidResult& r,const QString& type,int id,const QString& variable) {
    for(const auto& c:r.channels) if(c.sourceType==type&&c.sourceId==id&&c.variable==variable&&!c.values.empty())return c.values.front();
    return std::numeric_limits<double>::quiet_NaN();
}
}
bool verifyPlacement(QWidget*,QString&,const std::function<bool(const QString&,bool)>&,const std::function<double(int,int)>&);
bool verifyFreePlacement(QWidget*,const QDir&,QString&,const std::function<double(int,int)>&,const std::function<bool()>&);
bool verifyFlexExchange(QWidget*,const QDir&,QString&,const std::function<bool(const QString&,bool)>&);
bool verifyAdvancedTrial(QWidget* main,int exercise,const QString& out,QString& details) {
    using namespace MxMotionCore;
    auto* view=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
    auto* md=view?view->getModelData():nullptr;
    if(!md)return false;
    auto& rec=MotionModelStore::instance().ensure(md);
    if(rec.solvedResults.empty())return false;
    auto before=rec.solvedResults.begin()->second;
    int scenario=rec.solvedResults.begin()->first;
    if(!before||!rec.solvedInputs.count(scenario))return false;
    auto input=rec.solvedInputs.at(scenario);
    if(!input)return false;
    QDir dir(out);QString why;
    auto shot=[&](QWidget* w,const QString& name){
        return w&&w->grab().save(dir.filePath(name+".png"));
    };
    // 自检在独立后台窗口中同时抓取 Qt 界面与 OpenGL 视口，保留实际像素，禁止拉伸。
    auto capture=[&](const QString& name,bool fit){
        auto* pre=view->getPreRenderWidget();
        if(!main || !pre)return false;
        auto* gl=qobject_cast<QOpenGLWidget*>(pre->getOsgWidget());
        if(!gl)return false;
        const auto scale=main->devicePixelRatioF();
        main->resize(Trial::trialWindowPixels()/scale);
        bool iso=true;
        if(fit){
            auto cam=pre->getCameraController();
            if(!cam)return false;
            const auto axis=cam->getCameraState().eye_dir;
            // 与工作台的标准视图 1 一致。ISO1 为水平、仰角各 45°，Y 轴竖直。
            iso=std::abs(axis.x+.5)<1.e-4 && std::abs(axis.y+std::sqrt(.5))<1.e-4 &&
                std::abs(axis.z+.5)<1.e-4;
            if(input->document.root.value("geometryExchange").toObject().value("upAxis")=="Z")
                iso=glm::length(axis-glm::normalize(glm::dvec3(-1.05,1.15,-.82)))<1.e-4;
            details+=QString("首屏视轴 (%1, %2, %3) · ").arg(axis.x,0,'g',4).arg(axis.y,0,'g',4).arg(axis.z,0,'g',4);
        }
        pre->updatePaint();gl->update();
        QEventLoop settle;QTimer::singleShot(180,&settle,&QEventLoop::quit);settle.exec();
        const auto canvas=Trial::trialWindowImage(main);
        if(canvas.isNull() || !Trial::trialWindowSizeMatches(canvas.size())) {
            details+=QString("窗口实际像素 %1×%2。").arg(canvas.width()).arg(canvas.height());
            return false;
        }
        return canvas.save(dir.filePath(name+".png")) && iso;
    };
    auto geometryCenter=[&](int instance,int axis=2){
        const int pid=sourcePartMap(md,rec.extDoc).key(instance,-1);
        auto* mgr=md->getGeoManager()?md->getGeoManager()->getGeoPartMgr():nullptr;
        auto* part=mgr&&pid>=0?mgr->getPartPtrById(pid):nullptr;
        if(!part || part->getGeoDiscreteData().globalPoints.empty())return std::numeric_limits<double>::quiet_NaN();
        double lo=1.e50,hi=-1.e50;
        for(const auto& p:part->getGeoDiscreteData().globalPoints){
            const auto pos=axis==2?p.second.z():axis==1?p.second.y():p.second.x();
            lo=std::min(lo,double(pos));hi=std::max(hi,double(pos));
        }
        return (lo+hi)/2.;
    };
    bool interacted=false;
    auto panel=[&](const QString& key,std::function<void(QDialog*)> action){
        QObject timer;
        QTimer::singleShot(120,&timer,[&]{
            auto* d=qobject_cast<QDialog*>(QApplication::activeModalWidget());if(!d)return;
            action(d);
            if(d->isVisible())d->reject();
        });
        openAdvanced(key,main);
    };
    const auto waitUi=[](int ms){
        QEventLoop loop;QTimer::singleShot(ms,&loop,&QEventLoop::quit);loop.exec();
    };
    auto findDock=[&](const QString& name,bool awaitLoad=false)->QPointer<QWidget>{
        QElapsedTimer elapsed;elapsed.start();
        while(elapsed.elapsed()<(awaitLoad?10000:2000)) {
            waitUi(25);
            for(auto* w:main->findChildren<QWidget*>(name))if(w->isVisible() && (!awaitLoad || w->property("ready").toBool()))return w;
        }
        details+=" 未找到属性面板 "+name;return {};
    };
    auto property=[&](const QString& key,const QString& name,const QString& cancel,const std::function<void(QWidget*)>& action,bool awaitLoad=false){
        openAdvanced(key,main);
        auto w=findDock(name,awaitLoad);
        if(!w || QApplication::activeModalWidget())return;
        action(w);
        if(w && w->isVisible())press(w,cancel);
        waitUi(85);
    };
    auto onGeometry=[&](const QString& key,const std::function<void(QWidget*)>& action){
        openAdvanced(key,main);
        QEventLoop open;QTimer::singleShot(100,&open,&QEventLoop::quit);open.exec();
        for(auto* d:main->findChildren<QWidget*>("mxMotionGeometryPanel"))if(d->isVisible()){
            QPointer<QWidget> guard(d);
            action(d);
            if(guard && d->isVisible())press(d,"mxPropertyClose");
            QEventLoop close;QTimer::singleShot(75,&close,&QEventLoop::quit);close.exec();
            return;
        }
        details+="未能打开"+key+"属性面板。";
    };
    auto solve=[&](RigidResult& r) {
        NativeMotionInput in;
        bool ok=prepareBaseNativeMotion(md,rec,scenario,in,why) && solveNativeMotion(in,r,why)==SolveStatus::Completed && r.complete();
        if(!ok)details+=" "+why;
        return ok;
    };
    auto rollback=[&](const QString& domain){
        const auto edited=rec.extDoc.root.value(domain);
        return undoTrialEdit(md) && rec.extDoc.root.value(domain)!=edited && undoTrialEdit(md,true)
            &&rec.extDoc.root.value(domain)==edited &&undoTrialEdit(md);
    };
    if(exercise==18){
        const bool rendered=capture("sleeves-geometry",true);
        auto* pre=view->getPreRenderWidget();
        auto* canvas=pre->getOsgWidget();
        const auto cam=pre->getCameraController();
        const auto originalState=cam->getCameraState();
        const auto originalMode=viewNavigation();
        auto* prefs=main->findChild<QDialog*>("mxPreferencesDialog");
        auto* mouse=prefs ? prefs->findChild<QComboBox*>("mxPrefNavPresetCombo") : nullptr;
        auto* apply=prefs ? prefs->findChild<QPushButton*>("mxPrefApply") : nullptr;
        if(mouse && apply) {
            mouse->setCurrentIndex(mouse->findData(int(ViewNavigation::MiddleChord)));
            apply->click();
        }
        const bool menu=mouse && apply && viewNavigation()==ViewNavigation::MiddleChord &&
            !main->findChild<QToolButton*>("mxViewportMouse");
        canvas->setFocus();
        auto sendKey=[&](int key,Qt::KeyboardModifiers mods){
            QKeyEvent event(QEvent::KeyPress,key,mods);
            QApplication::sendEvent(canvas,&event);
        };
        auto sendMouse=[&](QEvent::Type t,const QPoint& pt){
            QMouseEvent e(t,pt,canvas->mapToGlobal(pt),Qt::MiddleButton,t==QEvent::MouseButtonRelease?Qt::NoButton:Qt::MiddleButton,Qt::NoModifier);
            QApplication::sendEvent(canvas,&e);
        };
        const auto reservedDelete=[](QWidget* target,bool repeat=false) {
            QKeyEvent key(QEvent::ShortcutOverride,Qt::Key_Delete,Qt::NoModifier,QString(),repeat);
            key.ignore();
            QApplication::sendEvent(target,&key);
            return key.isAccepted();
        };
        bool localDelete=false;
        {
            QTableWidget table(2,2,main);
            QTreeWidget tree(main);
            QLineEdit line("ABC",main);
            // 只切换本次试用进程的 Qt 活动窗口，不调用系统激活接口。
            QApplication::setActiveWindow(main->window());
            table.show();tree.show();line.show();
            const auto canUse=[&](const QKeySequence& key) {
                for (auto* s:main->window()->findChildren<QShortcut*>())
                    if (s->context()==Qt::WindowShortcut && s->key()==key && s->isEnabled()) return true;
                return false;
            };
            table.setFocus();
            const bool tableOk=reservedDelete(&table) && reservedDelete(table.viewport()) &&
                !canUse(QKeySequence("Ctrl+C")) && !canUse(QKeySequence("Ctrl+A")) && !canUse(QKeySequence("Delete"));
            tree.setFocus();
            const bool treeOk=reservedDelete(&tree) && reservedDelete(tree.viewport()) &&
                !canUse(QKeySequence("Ctrl+C")) && !canUse(QKeySequence("Ctrl+Z"));
            line.setFocus();
            line.setCursorPosition(1);
            const bool guarded=tableOk && treeOk && reservedDelete(&line);
            QKeyEvent key(QEvent::KeyPress,Qt::Key_Delete,Qt::NoModifier);
            QApplication::sendEvent(&line,&key);
            canvas->setFocus();
            const auto oldPicking=qApp->property("mxTrialPicking");
            qApp->setProperty("mxTrialPicking",true);
            const bool picking=reservedDelete(canvas);
            qApp->setProperty("mxTrialPicking",oldPicking);
            const bool repeated=reservedDelete(canvas,true);
            const bool active=QApplication::focusWidget()==canvas || QApplication::focusWidget()==pre;
            const bool routed=!reservedDelete(canvas) && canUse(QKeySequence("Ctrl+C"))
                && canUse(QKeySequence("Ctrl+A")) && canUse(QKeySequence("Delete"));
            localDelete=guarded && line.text()=="AC" && picking && repeated && active && routed;
            details+=QString("Delete 保护 %1，本地编辑 %2，拾取 %3，长按 %4，画布焦点 %5、放行 %6。")
                .arg(guarded).arg(line.text()).arg(picking).arg(repeated).arg(active).arg(routed);
        }
        const auto projected=cam->worldToScreen({108.f,0,0});
        const auto screenScale=canvas->devicePixelRatioF();
        const QPoint pt(qRound(projected.x/screenScale),qRound(projected.y/screenScale));
        const auto click=pre->mapFromGlobal(canvas->mapToGlobal(pt));
        const auto center=cam->getRotateCenter();
        details+=QString("视口 %1×%2 画布 %3×%4 相机 %5×%6 缩放 %7/%8；投影 (%9,%10) 点击 (%11,%12)。")
            .arg(pre->width()).arg(pre->height()).arg(canvas->width()).arg(canvas->height())
            .arg(originalState.window_width).arg(originalState.window_height)
            .arg(canvas->devicePixelRatioF()).arg(originalState.device_pixel_ratio)
            .arg(projected.x).arg(projected.y).arg(click.x()).arg(click.y());
        sendMouse(QEvent::MouseButtonPress,pt);sendMouse(QEvent::MouseButtonRelease,pt);
        const auto pivot=cam->getRotateCenter();
        const auto after=cam->worldToScreen({pivot.x(),pivot.y(),pivot.z()});
        const bool tapped=(pivot-center).length()>1 && std::hypot(after.x-projected.x,after.y-projected.y)<4 &&
            std::abs(pivot.x()-108.f)<12 && std::abs(pivot.y())<10 && std::abs(pivot.z())<10;
        const QPoint panDelta(40,-24);
        const auto at=canvas->rect().center();
        sendMouse(QEvent::MouseButtonPress,at);
        sendMouse(QEvent::MouseButtonRelease,at+panDelta);
        const auto shifted=cam->worldToScreen({pivot.x(),pivot.y(),pivot.z()});
        const QPointF panShift((shifted.x-after.x)/screenScale,(shifted.y-after.y)/screenScale);
        const bool follows=std::hypot(panShift.x()-panDelta.x(),panShift.y()-panDelta.y())<1.5;
        details+=QString("中键平移 (40,-24)，投影位移 (%1,%2)。").arg(panShift.x()).arg(panShift.y());
        sendKey(Qt::Key_3,Qt::ControlModifier);
        details+=QString("俯视命令 %1 视向 z=%2。").arg(pre->property("mxLastViewCommand").toInt()).arg(cam->getCameraState().eye_dir.z);
        const bool top=cam->getCameraState().eye_dir.z<-.999;
        sendKey(Qt::Key_Home,Qt::ControlModifier);
        details+=QString("轴测命令 %1 竖向 z=%2。").arg(pre->property("mxLastViewCommand").toInt()).arg(cam->getCameraState().up.z);
        const bool zUp=cam->getCameraState().up.z>.75;
        sendKey(Qt::Key_Home,Qt::NoModifier);
        const bool yUp=cam->getCameraState().up.y>.6;
        sendMouse(QEvent::MouseButtonDblClick,pt);sendMouse(QEvent::MouseButtonRelease,pt);
        setViewNavigation(originalMode,true);cam->setCameraState(originalState);cam->applyStateToCamera();cam->update();pre->updatePaint();
        const bool navigation=localDelete && menu && tapped && follows && top && zUp && yUp;
        details+=QString("首选项鼠标设置 %1，点选中心 (%2, %3, %4)，重投影差 (%5, %6)，三视向 %7%8%9。")
            .arg(menu).arg(pivot.x()).arg(pivot.y()).arg(pivot.z()).arg(after.x-projected.x).arg(after.y-projected.y)
            .arg(top).arg(zUp).arg(yUp);
        const auto& doc=input->document;
        const QJsonArray ports{QJsonArray{0},QJsonArray{1,2}};
        const auto def=doc.collection("autoFlexBodies").first().toObject();
        auto draft=def;
        QObject tick;
        QString feedback;
        QTimer::singleShot(180,&tick,[&]{
            auto* dlg=qobject_cast<QDialog*>(QApplication::activeModalWidget());if(!dlg)return;
            auto* smart=dlg->findChild<QCheckBox*>("mxFlexAutoGroup");
            auto* grid=dlg->findChild<QTableWidget*>("mxInterfaceAssignments");
            auto* label=dlg->findChild<QLabel*>("mxInterfaceFeedback");
            if(smart && smart->isChecked() && grid && grid->rowCount()==3 && label && press(dlg,"mxCheckFlexGroups")) {
                feedback=label->text();
                auto group=[&](int row){auto* s=qobject_cast<QSpinBox*>(grid->cellWidget(row,4));return s?s->value():-1;};
                interacted=group(0)==1 && group(1)==2 && group(2)==2 && feedback.contains("组 2 有") && shot(dlg,"sleeves-groups");
            }
            dlg->reject();
        });
        Trial::editFlexInterfaces(main,md,doc,draft);
        const auto perturbed=[&](double dx,double ax,int other=3,bool active=true){
            auto copy=doc;auto joint=copy.entity("joints",2);
            joint["origin"]=QJsonObject{{"x",64.+dx},{"y",0},{"z",0}};
            joint["axis"]=QJsonObject{{"x",ax},{"y",ax==0.?1.:0.},{"z",0}};
            joint["actionBodyId"]=other;joint["enabled"]=active;
            Trial::updateRow(copy,"joints",joint);
            return planFlexInterfaces(copy,def);
        };
        const auto nearPlan=perturbed(.0009,-1.);
        const bool checks=nearPlan.ports==ports && nearPlan.error.isEmpty() && perturbed(.0011,1.).ports.isEmpty() &&
            !perturbed(.0,0.).error.isEmpty() && !perturbed(0.,1.,2).error.isEmpty() && perturbed(0.,1.,3,false).attachments.size()==2;
        NativeMotionInput reduced;
        const bool ready=prepareReducedAutoFlexInput(*input,reduced,{});
        QJsonObject bindings;
        for(int jid:{0,1,2}){
            const auto joint=reduced.document.entity("joints",jid);
            bindings[QString::number(jid)]=joint[jid==0?"actionBodyId":"baseBodyId"].toInt(-1);
        }
        const bool mapped=ready && reduced.geometry && reduced.geometry->flexBodies.size()==1 &&
            reduced.geometry->flexBodies.front().interfaceBodyIds.size()==2 && bindings["1"]==bindings["2"] &&
            bindings["0"]!=bindings["1"] && doc.entity("joints",1).value("baseBodyId")==1;
        RigidFlexResult modes;
        auto mixed=*input;
        Trial::updateRow(mixed.document,"importedMnfBodies",{{"id",def["id"]},{"targetBodyId",3},{"mnfFile","other.mnf"},{"enabled",false}});
        const bool inspected=inspectNativeFlexModes(mixed,def["id"].toInt(),modes,why)==SolveStatus::Completed &&
            modes.referenceNodes.size()==3*255 && modes.interfaceCount==2 && modes.modalBasis.frequenciesHz.size()==6 &&
            exportFlexModesCsv(dir.filePath("sleeves-mixed-modes.csv"),modes,why);
        const bool viaCommand=verifyFlexExchange(main,dir,details,capture);
        details+=QString("内存模态 %1 阶 %2，").arg(modes.modalBasis.frequenciesHz.size()).arg(why);
        auto old=*input;
        auto geo=std::make_shared<NativeMotionGeometry>(*old.geometry);
        geo->flexBodies.front().definition["reductionMethod"]="ExternalMnf";old.geometry=geo;
        RigidResult ext;
        const bool compared=solveNativeMotion(old,ext,why)==SolveStatus::Completed && ext.frames.size()==before->frames.size();
        QSaveFile report(dir.filePath("sleeves-routes.csv"));
        if(!report.open(QIODevice::WriteOnly))return false;
        QTextStream stream(&report);stream.setRealNumberPrecision(16);
        stream<<"method,joint,frame,time_s,Fx_N,Fy_N,Fz_N,norm_N\n";
        for(const auto* res:std::array<const RigidResult*,2>{before.get(),&ext})for(const auto& c:res->channels)
            if(c.sourceType=="joints" && (c.sourceId==1 || c.sourceId==2) && c.variable=="ReactionForce" &&
                c.values.size()==3*res->frames.size())
                for(size_t j=0;j<res->frames.size();++j){
                    const double x=c.values.at(3*j),y=c.values.at(3*j+1),z=c.values.at(3*j+2);
                    stream<<(res==before.get()?"memory":"mnf")<<','<<c.sourceId<<','<<j<<','<<res->frames[j].seconds<<','
                        <<x<<','<<y<<','<<z<<','<<std::hypot(x,y,z)<<'\n';
                }
        stream.flush();if(!report.commit())return false;
        QSaveFile convergence(dir.filePath("sleeves-time-step.csv"));
        if(!convergence.open(QIODevice::WriteOnly))return false;
        QTextStream log(&convergence);log.setRealNumberPrecision(16);
        log<<"step_s,time_s,A_N,B_N,A_balance_N,B_balance_N\n";
        bool balanced=true;
        for(int level=0;level<=2;++level){
            auto test=*input;
            test.scenario.step=.002/double(1<<level);
            auto scenarioRow=test.document.entity("scenarios",scenario);
            scenarioRow["stepSize"]=test.scenario.step;
            Trial::updateRow(test.document,"scenarios",scenarioRow);
            RigidResult result;
            if(solveNativeMotion(test,result,why)!=SolveStatus::Completed || int(result.frames.size())!=100*(1<<level)+1){
                details+="步长复核未完成。"+why;return false;
            }
            double peak=0;
            auto series=[&](const QString& group,int key,const QString& name)->const ResultChannel*{
                for(const auto& c:result.channels)
                    if(c.sourceType==group && c.sourceId==key && c.variable==name && c.components==3 &&
                       c.values.size()==3*result.frames.size())return &c;
                return nullptr;
            };
            for(size_t j=0;j<result.frames.size();++j){
                double forces[2]{},errors[2]{};
                for(int i=0;i<2;++i){
                    const auto* f=series("joints",i+1,"ReactionForce");
                    const auto* acc=series("bodies",i+2,"Acceleration");
                    if(!f || !acc)return false;
                    const double mass=test.document.entity("bodies",i+2)["mass"].toDouble();
                    for(int k=0;k<3;++k){
                        const double force=f->values[3*j+k];
                        const auto d=force+mass*(acc->values[3*j+k]+(k==2?9810.:0.))*.001;
                        forces[i]=std::hypot(forces[i],force);errors[i]=std::hypot(errors[i],d);
                    }
                    if(!std::isfinite(errors[i]))balanced=false;
                    peak=std::max(peak,errors[i]);
                }
                log<<test.scenario.step<<','<<result.frames[j].seconds<<','<<forces[0]<<','<<forces[1]<<','<<errors[0]<<','<<errors[1]<<'\n';
            }
            details+=QString("步长 %1 ms 最大不平衡力 %2 N。").arg(1000*test.scenario.step).arg(peak,0,'g',6);
            balanced=balanced && peak<.01;
        }
        log.flush();if(!convergence.commit())return false;
        auto manual=rec.extDoc;draft=def;draft["interfaceJointGroups"]=ports;
        Trial::updateRow(manual,"autoFlexBodies",draft);
        commitTrialEdit(md,manual,"手动指定同轴接口");
        RigidResult reference;
        const bool rerun=solve(reference) && reference.frames.size()==before->frames.size();
        double diff=0.,magnitude=0.;int n=0;
        for(const auto& c:before->channels)if(c.sourceType=="joints" && (c.sourceId==1 || c.sourceId==2) && c.variable=="ReactionForce")
            for(const auto& ref:reference.channels)if(c.sourceType==ref.sourceType && c.sourceId==ref.sourceId && c.variable==ref.variable && c.values.size()==ref.values.size())
                for(size_t i=0;i<c.values.size();++i){++n;diff=std::max(diff,std::abs(c.values[i]-ref.values[i]));magnitude=std::max(magnitude,std::abs(ref.values[i]));}
        const bool undo=undoTrialEdit(md) && rec.extDoc.collection("autoFlexBodies")==doc.collection("autoFlexBodies");
        // 重复初始化时模态质量块必须有效。检验实际初速度与两副全时程反力，不只检查振型。
        int matched=0;
        double velocityGap=0.,forceGap=0.;
        for(int round=0;round<3;++round){
            RigidResult other;
            if(solveNativeMotion(*input,other,why)!=SolveStatus::Completed || other.frames.size()!=101)return false;
            for(const auto& c:before->channels){
                const bool reaction=c.sourceType=="joints" && (c.sourceId==1 || c.sourceId==2) && c.variable=="ReactionForce";
                const bool init=c.sourceType=="bodies" && (c.sourceId==2 || c.sourceId==3) && c.variable=="Velocity";
                if(!init && !reaction)continue;
                for(const auto& v:other.channels)if(v.sourceId==c.sourceId && v.variable==c.variable && v.sourceType==c.sourceType){
                    if(c.values.size()!=303 || v.values.size()!=303)return false;
                    for(int i=0;i<(init?3:303);++i) {
                        double deviation=std::abs(c.values[i]-v.values[i]);
                        if(!std::isfinite(deviation))return false;
                        double& gap=init?velocityGap:forceGap;
                        gap=std::max(gap,deviation);
                    }
                    ++matched;
                }
            }
        }
        details+=QString("复算三次 %1 通道，初速度差 %2 mm/s，反力差 %3 N。").arg(matched).arg(velocityGap,0,'g',7).arg(forceGap,0,'g',7);
        if(matched!=12 || velocityGap>1.e-10 || forceGap>1.e-6)return false;
        details+=QString("渲染 %1，面板 %2，边界 %3，主节点 %4，复算 %5，撤销 %6，%7 个反力分量最大偏差 %8 N。")
            .arg(rendered).arg(interacted).arg(checks).arg(QString::fromUtf8(QJsonDocument(bindings).toJson(QJsonDocument::Compact)))
            .arg(rerun).arg(undo).arg(n).arg(diff,0,'g',8)+feedback;
        return rendered && navigation && balanced && interacted && checks && mapped && compared && inspected && viaCommand && rerun && undo && n==606 && magnitude>1. && diff<1.e-6;
    }
    if(exercise==8) {
        auto matePanel=[&](const QString& key,const std::function<void(QWidget*)>& action){
            property(key,"mxAssemblyOffset","mxMateCancel",action,true);
        };
        bool geo=false;
        const auto start=geometryCenter(2);
        const auto baselineBody=rec.extDoc.entity("bodies",1);
        const bool initialShot=capture("assembly-before",true);
        const bool placement=verifyPlacement(main,details,capture,geometryCenter);
        // 在同一份源模型上检查固定次序、连续配合与只存位姿的吸附，随后恢复原始文档。
        const auto initialMates=rec.extDoc.root.value("assemblyOffsets");
        const auto initialPositions=rec.extDoc.root.value("assemblyPositions");
        const auto undoDepth=rec.undoEdits.size();
        Trial::setAssemblyFixed(md->getModelDataID(),{1},true);
        const auto lockedMates=rec.extDoc.root.value("assemblyOffsets");
        bool switchOk=false,nextOk=false,snapOk=false;
        if(Trial::fixedInstance(lockedMates.toArray(),1))matePanel("assembly",[&](QWidget* d){
            auto* moving=d->findChild<QComboBox*>("mxMateMovingInstance");
            auto* reference=d->findChild<QComboBox*>("mxMateReferenceInstance");
            auto* repeat=d->findChild<QCheckBox*>("mxMateContinuous");
            auto* state=d->findChild<QLabel*>("mxMateStatus");
            if(!moving || !reference || !repeat || !state)return;
            auto* surface=view->getPreRenderWidget();auto* canvas=surface->getOsgWidget();
            auto click=[&](float z){
                const auto xy=surface->getCameraController()->worldToScreen({100.f,0.f,z});
                const auto ratio=canvas->devicePixelRatioF();
                const QPoint p(qRound(xy.x/ratio),qRound(xy.y/ratio));
                for(auto kind:{QEvent::MouseButtonPress,QEvent::MouseButtonRelease}){
                    QMouseEvent event(kind,p,canvas->mapToGlobal(p),Qt::LeftButton,
                        kind==QEvent::MouseButtonPress?Qt::LeftButton:Qt::NoButton,Qt::NoModifier);
                    QApplication::sendEvent(canvas,&event);
                }
            };
            click(-3.f);click(9.f);waitUi(80);
            switchOk=moving->currentData()==2 && reference->currentData()==1 &&
                !state->text().contains("#") && state->text().contains("自由度");
            repeat->setChecked(true);
            if(!switchOk || !press(d,"mxMateApply"))return;
            auto next=findDock("mxAssemblyOffset",true);
            if(!next)return;
            auto* other=next->findChild<QComboBox*>("mxMateReferenceInstance");
            nextOk=other && other->currentData()==1 && next->property("activeSide").toInt()==0 &&
                rec.extDoc.root.value("assemblyOffsets").toArray().size()==lockedMates.toArray().size()+1;
            if(next!=d)press(next,"mxMateCancel");
        });
        if(rec.undoEdits.size()>undoDepth+1)undoTrialEdit(md);
        Trial::setAssemblyFixed(md->getModelDataID(),{1},false);
        const auto unfixOk=rec.extDoc.root.value("assemblyOffsets")==initialMates;
        while(rec.undoEdits.size()>undoDepth)if(!undoTrialEdit(md))break;
        matePanel("assembly",[&](QWidget* d){
            auto* operation=d->findChild<QComboBox*>("mxMateOperation");
            auto* kind=d->findChild<QComboBox*>("mxMateType");
            auto* moving=d->findChild<QComboBox*>("mxMateMovingInstance");
            auto* offset=d->findChild<QLineEdit*>("mxMateOffset");
            if(!operation || !kind || !moving || !offset)return;
            operation->setCurrentIndex(1);kind->setCurrentIndex(kind->findData(int(MxGeo::Translation)));
            moving->setCurrentIndex(moving->findData(3));offset->setText("1.2 cm");waitUi(120);
            if(!press(d,"mxMateOk"))return;
            MxGeo::Poses poses;QString problem;
            snapOk=rec.extDoc.root.value("assemblyOffsets")==initialMates &&
                MxGeo::solveMates(rec.extDoc,23,poses,problem) && std::abs(poses.value(3)(2,3)-12.f)<1.e-4;
        });
        while(rec.undoEdits.size()>undoDepth)if(!undoTrialEdit(md))break;
        const bool mateWorkflow=switchOk && nextOk && unfixOk && snapOk &&
            rec.extDoc.root.value("assemblyPositions")==initialPositions && rec.extDoc.root.value("assemblyOffsets")==initialMates;
        details+=QString(" · 固定件先选 %1 连续装配 %2 解除固定 %3 临时吸附 %4 撤销恢复 %5 ")
            .arg(switchOk).arg(nextOk).arg(unfixOk).arg(snapOk).arg(mateWorkflow);
        bool pathOk=false;
        onGeometry("geometry",[&](QWidget* d){
            pathOk=press(d,"生成") && commandButton(d,"导出 CSV") && commandButton(d,"导出 CSV")->isEnabled() &&
                !d->findChild<QComboBox*>("mxGeometryMode") && shot(d,"trajectory");
        });
        onGeometry("sweep",[&](QWidget* d){
            const bool sweep=press(d,"生成") && commandButton(d,"导出 STEP") && commandButton(d,"导出 STEP")->isEnabled();
            geo=shot(d,"geometry") && pathOk && sweep && press(d,"mxInsertMotionGeometry");
        });
        bool persisted=false;
        if(geo)property("referenceGeometry:0","mxMotionReferences","mxPropertyClose",[&](QWidget* d){
            auto* show=d->findChild<QCheckBox*>("mxReferenceVisible");
            auto* smooth=d->findChild<QCheckBox*>("mxReferenceSmooth");
            auto* wire=d->findChild<QCheckBox*>("mxReferenceWire");
            if(!show || !smooth || !wire || !show->isChecked() || !shot(d,"geometry-saved"))return;
            wire->click();
            const bool ready=!smooth->isEnabled() && press(d,"mxReferenceApply");
            details+=QString(" 参考应用 %1 线框 %2").arg(ready).arg(wire->isChecked());if(!ready)return;
            auto item=[&]{return rec.extDoc.root.value("motionReferenceGeometry").toArray().at(0).toObject();};
            const bool applied=item()["wire"].toBool() && !item()["grid"].toArray().isEmpty();
            const auto changed=item();
            const auto undoEdit=applied && rollback("motionReferenceGeometry");
            const auto undoAdd=undoEdit && rollback("motionReferenceGeometry");
            details+=QString(" 写回 %1 网格 %2 撤销编辑 %3 撤销添加 %4 ").arg(changed["wire"].toBool()).arg(changed["grid"].toArray().size()).arg(undoEdit).arg(undoAdd);
            persisted=applied && undoEdit && undoAdd;
        });
        geo=geo && persisted;
        details+=QString(" 装配参考几何编辑与撤销 %1 ").arg(persisted);
        matePanel("assembly:1",[&](QWidget* d){
            auto* offset=d->findChild<QLineEdit*>("mxMateOffset");if(!offset)return;
            const bool correct=offset->text().toDouble()==6.;
            auto* surface=view->getPreRenderWidget();auto* canvas=surface->getOsgWidget();
            // 后台隐藏宿主不会主动合成叠加层。先抓实际合成帧，再按绘制所得坐标投递双击。
            if(!capture("mate-dimension",false))return;
            QWidget* labels=nullptr;
            for(auto* layer:surface->findChildren<QWidget*>("mxMateHighlights"))
                if(layer->isVisible()){labels=layer;break;}
            if(!labels){details+=" · 配合标注层未显示 ";return;}
            labels->grab();waitUi(50);
            const auto point=labels->property("dimensionLabel");
            if(!point.isValid()){
                auto* text=d->findChild<QLabel*>("mxMateStatus");
                details+=QString(" · 装配尺寸标注不可见 %1×%2 %3 ").arg(labels->width()).arg(labels->height())
                    .arg(text?text->text():QString());return;
            }
            const auto pos=canvas->mapFromGlobal(labels->mapToGlobal(point.toPoint()));
            QMouseEvent dbl(QEvent::MouseButtonDblClick,pos,canvas->mapToGlobal(pos),
                Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
            QApplication::sendEvent(canvas,&dbl);
            auto* edit=surface->findChild<QLineEdit*>("mxMateInlineValue");
            if(!edit || !edit->isVisible()){details+=" · 双击尺寸未进入编辑 ";return;}
            edit->setText("1.2 cm");
            QKeyEvent enter(QEvent::KeyPress,Qt::Key_Return,Qt::NoModifier);
            QApplication::sendEvent(edit,&enter);
            waitUi(130);
            const bool preview=d->property("previewCount").toInt()>0 &&
                offset->text()=="1.2 cm" && rec.extDoc.root["assemblyOffsets"].toArray().at(0).toObject()["value"].toDouble()==6.;
            details+=QString(" · 双击标注改偏置 %1（预览 %2 件，输入 %3，原值 %4）")
                .arg(preview).arg(d->property("previewCount").toInt()).arg(offset->text())
                .arg(rec.extDoc.root["assemblyOffsets"].toArray().at(0).toObject()["value"].toDouble());
            interacted=correct && preview && shot(d,"mate-edit") && capture("mate-preview",false) && press(d,"mxMateOk");
        });
        const auto end=geometryCenter(2);
        const bool changedShot=capture("assembly-after",false);
        const auto val=rec.extDoc.root["assemblyOffsets"].toArray().at(0).toObject()["value"].toDouble();
        RigidResult after;bool ran=solve(after);
        double front=firstSample(*before,"sensors",13,"SensorValue"),changed=firstSample(after,"sensors",13,"SensorValue");
        bool undo=rollback("assemblyOffsets");
        details+=QString("轨迹及包络 %1 · 轴向偏置 %2 mm · 有限面距离 %3 → %4 mm · 撤销重做 %5").arg(geo).arg(val).arg(front).arg(changed).arg(undo);
        const auto restored=geometryCenter(2);
        details+=QString(" · 销轴中心 z %1 → %2 → %3 mm · 视口 %4 / %5").arg(start).arg(end).arg(restored).arg(initialShot).arg(changedShot);
        const double reference=geometryCenter(1);
        const auto mateBefore=rec.extDoc.root["assemblyOffsets"].toArray();
        bool rejected=false;
        matePanel("assembly",[&](QWidget* d) {
            auto* pick=d->findChild<QComboBox*>("mxMateRecord");
            auto* axial=d->findChild<QCheckBox*>("mxMateAxial");
            auto* value=d->findChild<QLineEdit*>("mxMateOffset");
            if(!pick || !value || !axial)return;
            pick->setCurrentIndex(0);
            auto* pre=view->getPreRenderWidget();
            auto* canvas=pre->getOsgWidget();const auto cam=pre->getCameraController();
            auto send=[&](QEvent::Type type,float z){
                const auto xy=cam->worldToScreen({100.f,0.f,z});
                const auto scale=canvas->devicePixelRatioF();
                const QPoint q(qRound(xy.x/scale),qRound(xy.y/scale));
                QMouseEvent m(type,q,canvas->mapToGlobal(q),type==QEvent::MouseMove?Qt::NoButton:Qt::LeftButton,
                    type==QEvent::MouseButtonRelease?Qt::NoButton:Qt::LeftButton,Qt::NoModifier);
                QApplication::sendEvent(canvas,&m);
                waitUi(45);
            };
            const auto clickPart=[&](float z){send(QEvent::MouseButtonPress,z);send(QEvent::MouseButtonRelease,z);};
            auto* label=d->findChild<QLabel*>("mxMateStatus");
            auto* ok=commandButton(d,"mxMateOk");
            auto* moving=d->findChild<QComboBox*>("mxMateMovingInstance");
            auto* fixed=d->findChild<QComboBox*>("mxMateReferenceInstance");
            if(!label || !ok || !moving || !fixed)return;
            const bool empty=!ok->isEnabled() && d->property("activeSide").toInt()==0;
            const auto pixel=cam->worldToScreen({100.f,0.f,9.f});
            const auto ratio=canvas->devicePixelRatioF();
            const QPoint loc(qRound(pixel.x/ratio),qRound(pixel.y/ratio));
            QMouseEvent hover(QEvent::MouseMove,loc,canvas->mapToGlobal(loc),Qt::NoButton,Qt::NoButton,Qt::NoModifier);
            QApplication::sendEvent(canvas,&hover);
            QKeyEvent tab(QEvent::KeyPress,Qt::Key_Tab,Qt::NoModifier);
            QApplication::sendEvent(canvas,&tab);
            QElapsedTimer t;t.start();
            while(!d->property("layerCount").toInt() && t.elapsed()<3000)waitUi(30);
            const int layerCount=d->property("layerCount").toInt();
            const int initialSteps=d->property("layerSteps").toInt();
            QKeyEvent altDown(QEvent::KeyPress,Qt::Key_Alt,Qt::AltModifier);
            QKeyEvent altUp(QEvent::KeyRelease,Qt::Key_Alt,Qt::NoModifier);
            QApplication::sendEvent(canvas,&altDown);
            const bool deferred=d->property("layerSteps").toInt()==initialSteps;
            QApplication::sendEvent(canvas,&altUp);
            const bool altCycle=deferred && d->property("layerSteps").toInt()==initialSteps+1;
            details+=QString(" · 射线候选面 %1，单按 Alt 切换 %2 ").arg(layerCount).arg(altCycle);
            // 用装配中真实螺钉、衬圈和支柱的视口投影找贯穿射线。连续 Tab 后，点选编号必须落在相应零件和面上。
            QEvent leave(QEvent::Leave);QApplication::sendEvent(canvas,&leave);
            if(d->findChild<QSpinBox*>("mxMateMovingIndex"))return;
            const auto liveToSlot=sourcePartMap(md,rec.extDoc);
            auto candidate=[&]{
                return qMakePair(d->property("candidatePart").toInt(),d->property("candidateFace").toInt());
            };
            const auto nextLayer=[&]{
                QKeyEvent down(QEvent::KeyPress,Qt::Key_Tab,Qt::NoModifier);
                QKeyEvent up(QEvent::KeyRelease,Qt::Key_Tab,Qt::NoModifier);
                QApplication::sendEvent(canvas,&down);QApplication::sendEvent(canvas,&up);
            };
            bool differentFace=false;
            for(int slot:{9,13,7,11,17,5,14,3}){
                const auto xy=cam->worldToScreen({float(geometryCenter(slot,0)),float(geometryCenter(slot,1)),float(geometryCenter(slot,2))});
                if(!std::isfinite(xy.x) || !std::isfinite(xy.y))continue;
                const QPoint pos(qRound(xy.x/ratio),qRound(xy.y/ratio));
                if(!canvas->rect().contains(pos))continue;
                int topIndex=0;
                const int topPart=placementTopologyAt(pre,pre->mapFromGlobal(canvas->mapToGlobal(pos)),2,topIndex);
                const auto top=qMakePair(liveToSlot.value(topPart),topIndex);
                if(top.first<=0 || top.second<=0)continue;
                QMouseEvent move(QEvent::MouseMove,pos,canvas->mapToGlobal(pos),Qt::NoButton,Qt::NoButton,Qt::NoModifier);
                QApplication::sendEvent(canvas,&move);nextLayer();t.restart();
                while(!d->property("layerCount").toInt() && label->text().contains("正在检查") && t.elapsed()<3000)waitUi(20);
                const int count=d->property("layerCount").toInt();
                if(count<2){QApplication::sendEvent(canvas,&leave);continue;}
                const auto first=candidate();
                nextLayer();
                const auto second=candidate();
                // 恰好两层时第二次 Tab 回到可见面，再切一次并选中背面。
                if(second==top)nextLayer();
                const auto selected=candidate();
                const bool switched=first.first>0 && first.second>0 && second.first>0 && second.second>0 &&
                    first!=second && selected!=top && selected.first>0 && selected.second>0;
                const bool frame=capture("mate-occluded-face",false);
                for(auto type:{QEvent::MouseButtonPress,QEvent::MouseButtonRelease}){
                    QMouseEvent hit(type,pos,canvas->mapToGlobal(pos),Qt::LeftButton,
                                    type==QEvent::MouseButtonPress?Qt::LeftButton:Qt::NoButton,Qt::NoModifier);
                    QApplication::sendEvent(canvas,&hit);
                }
                differentFace=switched && frame && moving->property("featureDimension").toInt()==2 &&
                    d->property("activeSide").toInt()==1 && moving->currentData()==selected.first && moving->property("featureIndex").toInt()==selected.second;
                details+=QString(" · 贯穿射线 %1 面，首命中 #%2/%3，Tab #%4/%5 → #%6/%7，点选 #%8/%9 ")
                    .arg(count).arg(top.first).arg(top.second).arg(first.first).arg(first.second).arg(second.first).arg(second.second)
                    .arg(moving->currentData().toInt()).arg(moving->property("featureIndex").toInt());
                differentFace=press(d,"mxMateClear") && differentFace;
                QApplication::sendEvent(canvas,&leave);break;
            }
            if(!differentFace)details+=" · 未能切换并选中遮挡面 ";
            // 清空候选层，再检验普通的第一命中拾取。
            clickPart(9.f);const bool one=moving->currentData()==2 && d->property("activeSide").toInt()==1;
            clickPart(9.f);
            const bool same=!ok->isEnabled() && moving->currentData()==2 && label->text().contains("同一零件");
            clickPart(-3.f);
            const bool pair=ok->isEnabled() && moving->currentData()==2 && fixed->currentData()==1 &&
                      label->text().contains("同轴") && capture("mate-two-picks",false);
            auto* flip=d->findChild<QCheckBox*>("mxMateFlip");
            QWidget* overlay=nullptr;
            for(auto* layer:pre->findChildren<QWidget*>("mxMateHighlights"))if(layer->isVisible()){overlay=layer;break;}
            if(!flip || !overlay)return;
            const auto arrow=overlay->property("movingArrow");
            const bool was=flip->isChecked();
            if(arrow.isValid()){
                const auto xy=canvas->mapFromGlobal(overlay->mapToGlobal(arrow.toPoint()));
                for(auto type:{QEvent::MouseButtonPress,QEvent::MouseButtonRelease}){
                    QMouseEvent m(type,xy,canvas->mapToGlobal(xy),Qt::LeftButton,
                        type==QEvent::MouseButtonPress?Qt::LeftButton:Qt::NoButton,Qt::NoModifier);
                    QApplication::sendEvent(canvas,&m);
                }
            }
            const bool reversed=flip->isChecked()!=was;
            details+=QString(" · 视口方向切换 %1 ").arg(reversed);
            flip->setChecked(was);
            const bool swapped=press(d,"mxMateSwap") && moving->currentData()==1 && fixed->currentData()==2;
            const bool cleared=press(d,"mxMateClear") && !ok->isEnabled();
            send(QEvent::MouseButtonPress,9.f);send(QEvent::MouseMove,4.f);send(QEvent::MouseButtonRelease,-3.f);
            const bool drag=ok->isEnabled() && moving->currentData()==2 && fixed->currentData()==1;
            const auto before=label->text();
            axial->setChecked(true);value->setText("12 N");waitUi(100);
            const bool units=!ok->isEnabled() && !label->text().isEmpty();
            value->setText("12 mm");waitUi(115);
            const bool invalid=!ok->isEnabled() && label->text().contains("冲突");
            rejected=d->isVisible() && empty && one && same && pair && swapped && cleared && drag && units && invalid && layerCount>0 &&
                altCycle && differentFace && reversed;
            details+=QString(" · 视口配合 初始%1 首选%2 同件拦截%3 自动%4 交换%5 清除%6 拖放%7 量纲%8 冲突%9 ")
                .arg(empty).arg(one).arg(same).arg(pair).arg(swapped).arg(cleared).arg(drag).arg(units).arg(invalid)
                +before+" "+label->text();
            if(!rejected)capture("mate-failed",false);
        });
        const bool conflict=rejected && rec.extDoc.root["assemblyOffsets"]==mateBefore &&
                            std::abs(geometryCenter(2)-start)<1.e-5 && std::abs(reference+8.)<1.e-5;
        bool editedDatum=false;
        property("datum:1","mxAssemblyDatum","mxDatumCancel",[&](QWidget* d){
            auto* origin=d->findChild<QLineEdit*>("mxDatumOrigin");
            if(!origin)return;
            origin->setText("10 cm, 0, 8 mm");
            editedDatum=shot(d,"datum-edit")&&press(d,"mxDatumOk");
        },true);
        const bool datum=editedDatum && rec.extDoc.root["assemblyDatums"].toArray()[0].toObject()["origin"].toArray()[2].toDouble()==8.
                         && rollback("assemblyDatums");
        details+=QString(" · 同名件保持 %1 mm · 冲突回退 %2 · 基准 %3").arg(reference).arg(conflict).arg(datum);
        auto link=[&](const QString& key,const QString& group,int id,const QString& field,bool bind) {
            bool submitted=false;
            int expectedFace=-1;
            property("references","mxCadReferences","mxLinkCancel",[&](QWidget* d){
                auto* target=d->findChild<QComboBox*>("mxLinkTarget");
                auto* instance=d->findChild<QComboBox*>("mxLinkInstance");
                auto* method=d->findChild<QComboBox*>("mxLinkMethod");
                auto* pos=d->findChild<QLineEdit*>("mxLinkPosition");
                auto* owner=d->findChild<QCheckBox*>("mxLinkBody");
                if(!target || !instance || !method || !pos || !owner || target->findData(key)<0)return;
                target->setCurrentIndex(target->findData(key));instance->setCurrentIndex(instance->findData(2));
                auto* surface=view->getPreRenderWidget();
                auto* canvas=surface->getOsgWidget();
                auto* selector=commandButton(d,"mxLinkPick");
                if(!selector || !canvas || !press(d,"mxLinkPick"))return;
                const auto cam=surface->getCameraController();
                const auto xy=cam->worldToScreen({100.f,0.f,9.f});
                const auto scale=canvas->devicePixelRatioF();
                const QPoint at(qRound(xy.x/scale),qRound(xy.y/scale));
                const int live=placementTopologyAt(surface,surface->mapFromGlobal(canvas->mapToGlobal(at)),2,expectedFace);
                if(expectedFace<1 || sourcePartMap(md,rec.extDoc).value(live)!=2)return;
                for(auto kind:{QEvent::MouseButtonPress,QEvent::MouseButtonRelease}){
                    QMouseEvent click(kind,at,canvas->mapToGlobal(at),Qt::LeftButton,
                        kind==QEvent::MouseButtonPress?Qt::LeftButton:Qt::NoButton,Qt::NoModifier);
                    QApplication::sendEvent(canvas,&click);
                }
                waitUi(50);
                method->setCurrentIndex(2);pos->setText("100 mm, 0, 6 mm");owner->setChecked(bind);
                submitted=shot(d,"links-"+group) && press(d,"mxLinkOk");
            },true);
            syncRecordToDocument(md,rec);
            const auto obj=rec.extDoc.entity(group,id);
            const auto ref=obj["cadReferences"].toObject()[field].toObject();
            return submitted && ref["nodeId"].toInt()==2 && ref["faceId"].toInt()==expectedFace &&
                ref["owner"].toInt(-1)==1 && (!bind || obj["bodyIId"].toInt(-1)==1) &&
                obj[field].toObject()["z"].toDouble()==6.;
        };
        const bool originLinked=link("joints/0/origin","joints",0,"origin",false);
        const bool loadLinked=link("scalarForces/4/localI","scalarForces",4,"localI",true);
        const auto attached=rec.extDoc;
        auto movedCorrectly=[&](double z) {
            return rec.extDoc.entity("joints",0)["origin"].toObject()["z"].toDouble()==z &&
                   rec.extDoc.entity("scalarForces",4)["localI"].toObject()["z"].toDouble()==z &&
                   std::abs(geometryCenter(1)-reference)<1.e-5 && std::abs(geometryCenter(2)-z-14.)<1.e-5;
        };
        matePanel("assembly:1",[&](QWidget* d){
            if(auto* v=d->findChild<QLineEdit*>("mxMateOffset")) {v->setText("1.2 cm");waitUi(100);press(d,"mxMateOk");}
        });
        NativeMotionInput prepared;
        RigidResult r;
        bool valid=prepareBaseNativeMotion(md,rec,scenario,prepared,why) && solveNativeMotion(prepared,r,why)==SolveStatus::Completed &&
                   r.complete() && r.frames.size()==51 && movedCorrectly(12.);
        const auto k=trialSourceKey(rec.extDoc,scenario);
        const bool rebound=undoTrialEdit(md) && movedCorrectly(6.) && trialSourceKey(rec.extDoc,scenario)!=k &&
            undoTrialEdit(md,true) && movedCorrectly(12.) && trialSourceKey(rec.extDoc,scenario)==k;
        details+=QString(" · A03 运动副与载荷联动 %1/%2 · 复算 %3 帧 · 历史切换 %4 %5")
            .arg(originLinked).arg(loadLinked).arg(r.frames.size()).arg(rebound).arg(why);
        auto diagnose=[&](bool deleted) {
            BRep_Builder builder;
            TopoDS_Compound shape;builder.MakeCompound(shape);
            const gp_Dir z(0,0,1);
            builder.Add(shape,BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(100,0,0),z),3.,28.).Shape());
            if(!deleted)builder.Add(shape,BRepPrimAPI_MakeCylinder(gp_Ax2(gp_Pnt(100,0,6),z),4.,28.).Shape());
            const auto stem=deleted?"deleted":"replaced";
            QString diagnostic;
            const auto path=dir.absoluteFilePath(QString(stem)+".step");
            if(!writeMotionStep(shape,path,diagnostic))return false;
            auto bad=prepared;
            auto exchange=bad.document.root["geometryExchange"].toObject();
            exchange["stepFile"]=path;
            bad.document.root["geometryExchange"]=exchange;
            const auto refused=!prepareAdvanced(md,bad,diagnostic);
            QFile log(dir.filePath(QString(stem)+".txt"));
            if(log.open(QIODevice::WriteOnly))log.write(diagnostic.toUtf8());
            return refused && diagnostic.contains("锁销导轨") && diagnostic.contains("AC 载荷") && diagnostic.contains("轴端间隙");
        };
        const bool replaced=diagnose(false),deleted=diagnose(true);
        const auto body=rec.extDoc.entity("bodies",1);
        const auto custom=body["isCustomMassProps"].toBool() && body["mass"]==baselineBody["mass"] &&
              body["inertia"]==baselineBody["inertia"] &&
              std::abs(body["centerOfMass"].toObject()["z"].toDouble()-
                       baselineBody["centerOfMass"].toObject()["z"].toDouble()-6.)<1.e-5;
        const auto filename=dir.filePath("同名销轴 重开.motion.json");
        auto saved=rec.extDoc;
        auto gx=saved.root["geometryExchange"].toObject();
        const auto stepName=gx["stepFile"].toString();
        const auto localPath=dir.filePath(QFileInfo(stepName).fileName());
        const auto originalPath=QDir(saved.baseDirectory).filePath(stepName);
        if(!QFileInfo::exists(localPath))QFile::copy(originalPath,localPath);
        gx["stepFile"]=QFileInfo(localPath).fileName();saved.root["geometryExchange"]=gx;
        NativeMotionDocument reopened;
        MxGeo::MxAssemblyDocument ass;
        bool read=writeNativeMotionDocument(filename,saved,why,false) && readNativeMotionDocument(filename,reopened,why) &&
            reopened.root["assemblyOffsets"]==saved.root["assemblyOffsets"] &&
            reopened.root["assemblyDatums"]==saved.root["assemblyDatums"] &&
            ass.load(localPath,reopened,why) &&
            ass.node(1) && ass.node(2) && ass.node(1)->name==ass.node(2)->name &&
            std::abs(ass.effectiveWorldMatrix(2).map(QVector3D(100,0,6)).z()-12.)<1.e-6 &&
            refreshMotionCadLinks(ass,reopened).isEmpty();
        auto mapped=saved;
        const bool mappingOk=sourceBindings(md,mapped,ass,why) && reopened.bodyPartBindings==mapped.bodyPartBindings;
        const auto explainMap=[](const NativeMotionDocument& d) {
            QStringList parts;
            for(auto it=d.bodyPartBindings.cbegin();it!=d.bodyPartBindings.cend();++it)
                for(int part:it.value())parts<<QString("%1→%2").arg(it.key()).arg(part);
            return parts.join(",");
        };
        details+=QString(" · 读档 %1 映射 %2 宿主 %3 实例 %4 读回 %5 %6").arg(read).arg(mappingOk)
            .arg(explainMap(saved),explainMap(mapped),explainMap(reopened),why);
        read=read && mappingOk;
        bool recovered=undoTrialEdit(md) && movedCorrectly(6.) &&
            prepareBaseNativeMotion(md,rec,scenario,prepared,why) && rec.extDoc.entity("bodies",1)==attached.entity("bodies",1);
        details+=QString(" · 换面 %1 删除 %2 自定义质量 %3 重开 %4 恢复 %5 %6")
            .arg(replaced).arg(deleted).arg(custom).arg(read).arg(recovered).arg(why);
        // 使用实际菜单的导入/导出通路，预放一份同名而内容不同的 STEP，检验不会误绑或覆盖。
        const auto portable=QDir(dir.filePath("跨目录重开"));
        QDir().mkpath(portable.absolutePath());
        const auto foreign=portable.filePath(QFileInfo(localPath).fileName());
        const bool collision=QFile::copy(dir.filePath("replaced.step"),foreign);
        const auto foreignSize=QFileInfo(foreign).size();
        auto* hub=MotionPanelHub::instance();
        commitTrialEdit(md,saved,"复核跨目录装配");
        const auto exportPath=portable.filePath("换机重开.motion.json");
        hub->exportMotionJsonInteractive(exportPath);
        NativeMotionDocument exported;
        const bool savedMenu=readNativeMotionDocument(exportPath,exported,why);
        auto exchange=exported.root["geometryExchange"].toObject();
        const auto step=exchange["stepFile"].toString();
        const bool protectedOriginal=collision && QFileInfo(foreign).size()==foreignSize &&
                      !step.isEmpty() && QDir::isRelativePath(step) && portable.filePath(step)!=foreign &&
                      !exchange.contains("sourceCadHint") && QFileInfo::exists(portable.filePath(step));
        const bool menuMap=exported.bodyPartBindings==mapped.bodyPartBindings;
        auto reload=[&]() {
            hub->importMotionJsonInteractive(exportPath);
            QApplication::processEvents();
            auto actual=rec.extDoc;
            if(!sourceBindings(md,actual,ass,why) || actual.bodyPartBindings!=mapped.bodyPartBindings || !movedCorrectly(12.))return false;
            RigidResult current;
            return solve(current) && current.frames.size()==51 && std::abs(firstSample(current,"sensors",13,"SensorValue")-changed)<1.e-6;
        };
        const bool reopenedMenu=savedMenu && protectedOriginal && menuMap && reload() && reload();
        details+=QString(" · 菜单导出 %1 同名保护 %2 绑定 %3 连续两次导入 %4 中心 Z %5 %6")
            .arg(savedMenu).arg(protectedOriginal).arg(menuMap).arg(reopenedMenu).arg(geometryCenter(2)).arg(why);
        const bool freePlacement=reopenedMenu && verifyFreePlacement(main,dir,details,geometryCenter,[&]{
            RigidResult current;
            return movedCorrectly(12.) && solve(current) && current.frames.size()==51 &&
                   std::abs(firstSample(current,"sensors",13,"SensorValue")-changed)<1.e-6;
        });
        return placement && mateWorkflow && freePlacement && reopenedMenu && conflict && datum && originLinked && loadLinked && valid && rebound && replaced && deleted && custom && read && recovered &&
            std::abs(end-start-6.)<1.e-5 && std::abs(restored-start)<1.e-5 &&
            initialShot && changedShot && geo && interacted && ran && val==12. && std::abs(front-6.)<1.e-6 && std::abs(changed-12.)<1.e-6 && undo;
    }
    if(exercise==9 || exercise==22) {
        const bool spatial=exercise==22;
        const auto stem=spatial?QString("fourbar"):QString("rod");
        const int pin=spatial?12:9;
        const double pin0=geometryCenter(pin,0),tip0=geometryCenter(33);
        const auto initialView=capture(stem+"-before",true);
        bool sweepChecks=!spatial,clicked=!spatial;
        if(spatial){
            using namespace Trial;
            auto* pre=view->getPreRenderWidget();
            auto* surface=pre->getOsgWidget();
            const auto baseHash=trialSourceKey(rec.extDoc,scenario);
            const auto countGeometry=[&]{return rec.extDoc.root.value("motionReferenceGeometry").toArray().size();};
            auto status=[&](QWidget* d){
                auto* label=d->findChild<QLabel*>("mxGeometryDetails");return label?label->text():QString();
            };
            auto fresh=[&](ReferenceGeometry& geo){
                const auto object=rec.extDoc.root.value("motionReferenceGeometry").toArray().last().toObject();
                const auto encoded=QJsonDocument(object).toJson(QJsonDocument::Compact);
                return !object.isEmpty() && geo.restore(QJsonDocument::fromJson(encoded).object(),true,why);
            };
            const auto save=[&](const ReferenceGeometry& item,GeometryFile f,const QString& file){
                return item.save(f,dir.filePath(file),why);
            };
            const auto visible=[&]{return pre->property("mxTransparentSweep").toBool() ||
                (pre->GetSymbolController() && pre->GetSymbolController()->isExistSymbol("mxMotionPreviewGeometry"));};
            auto changedPixels=[&](const QString& name) {
                const QImage src(dir.filePath("fourbar-before.png")),dst(dir.filePath(name+".png"));
                if(src.size()!=dst.size() || src.isNull())return -1;
                const auto dpr=surface->devicePixelRatioF();
                const auto viewport=QRect(surface->mapTo(main,QPoint(0,0))*dpr,surface->size()*dpr).intersected(src.rect());
                int pixels=0;
                for(int y=viewport.top()+5;y<viewport.bottom()-5;++y)for(int x=viewport.left()+5;x<viewport.right()-5;++x) {
                    const auto a=src.pixel(x,y),b=dst.pixel(x,y);
                    if(std::max({std::abs(qRed(a)-qRed(b)),std::abs(qGreen(a)-qGreen(b)),std::abs(qBlue(a)-qBlue(b))})>30)++pixels;
                }
                return pixels;
            };
            PointTrack track;track.marker=1;PathGeometry standard;
            if(!buildMotionPath(*before,track,{},standard,why) || standard.points.size()!=201){details+=why;return false;}
            const auto& pt=standard.points.front().positionMm;
            const auto camera=pre->getCameraController();const auto ratio=pre->devicePixelRatioF();
            const auto projected=camera->worldToScreen({float(pt[0]),float(pt[1]),float(pt[2])});
            bool atCenter=false;
            for(bool takeCenter:{true,false}) {
            const QPoint pos(qRound(projected.x/ratio)+(takeCenter?0:6),qRound(projected.y/ratio));
            bool hitSent=false;
                onGeometry("geometry",[&](QWidget* d){
                auto* which=d->findChild<QComboBox*>("mxPathTopology");
                if(!which || !d->findChild<QPushButton*>("mxPathPick")->isEnabled()) {details+="不可拾取 "+status(d);return;}
                auto* snap=d->findChild<QCheckBox*>("mxPathSnap");
                if(!snap)return;
                snap->setChecked(takeCenter);
                which->setCurrentIndex(2);
                    if(!press(d,"mxPathPick"))return;

                    for(auto type:{QEvent::MouseMove,QEvent::MouseButtonPress,QEvent::MouseButtonRelease}) {
                        const auto button=type==QEvent::MouseMove?Qt::NoButton:Qt::LeftButton;
                        QMouseEvent e(type,pos,surface->mapToGlobal(pos),button,type==QEvent::MouseButtonPress?Qt::LeftButton:Qt::NoButton,Qt::NoModifier);
                        QApplication::sendEvent(surface,&e);
                    }
                    hitSent=true;

                    auto* kind=d->findChild<QComboBox*>("mxPathPoint");
                    auto* body=d->findChild<QComboBox*>("mxGeometryBody");
                    const bool picked=hitSent && kind && kind->currentData().toInt()==-1 && body && body->currentData().toInt()==2;
                    details+=QString("触球拾取 %1 (%2,%3) %4 ").arg(picked).arg(pos.x()).arg(pos.y()).arg(status(d));
                    const auto built=picked && press(d,"生成") && visible();
                    const QString display=takeCenter?"track-display":"track-surface-display";
                    const auto shown=shot(d,takeCenter?"track-picked":"track-surface-picked") && capture(display,false) && changedPixels(display)>24;
                    const auto inserted=built && press(d,"mxInsertMotionGeometry") && countGeometry()==1;
                    ReferenceGeometry geom;
                    bool loaded=inserted && fresh(geom) && !geom.envelope && geom.path.points.size()==standard.points.size();
                    double delta=0;
                    double projection=0;
                    if(loaded)for(size_t i=0;i<standard.points.size();++i) {
                        double dist=0.;
                        const auto& at=geom.path.points[i].positionMm;
                        for(int j=0;j<3;++j)dist=std::hypot(dist,at[j]-standard.points[i].positionMm[j]);
                        if(!i) {
                            const auto screen=camera->worldToScreen({float(at[0]),float(at[1]),float(at[2])});
                            projection=std::hypot(screen.x/ratio-pos.x(),screen.y/ratio-pos.y());
                        }
                        delta=std::max(delta,std::abs(dist-(takeCenter?0.:5.7)));
                    }
                    const QString stem=takeCenter?"probe":"probe-face";
                    bool files=loaded && save(geom,GeometryFile::Step,stem+".step") && save(geom,GeometryFile::Table,stem+".csv")
                        && (!takeCenter || exportPathCsv(standard,dir.filePath("probe-marker.csv"),why));
                    const bool checked=built && shown && loaded && files && delta<2.e-5 && projection<1.5 &&
                        trialSourceKey(rec.extDoc,scenario)==baseHash && rollback("motionReferenceGeometry");
                    if(takeCenter)atCenter=checked;
                    else clicked=atCenter && checked;
                    details+=QString("测点重投影 %1 像素。").arg(projection);
                    details+=QString("轨迹显示 %1 保存 %2 还原 %3 文件 %4 坐标最大差 %5 mm %6 %7 ")
                        .arg(built).arg(inserted).arg(loaded).arg(files).arg(delta,0,'g',10).arg(status(d),why);
                    if(countGeometry()>0)undoTrialEdit(md);

            });
            }
            onGeometry("sweep",[&](QWidget* d){
                auto* scope=d->findChild<QComboBox*>("mxSweepSource");
                auto* tree=d->findChild<QTreeWidget*>("mxSweepParts");
                auto* show=d->findChild<QCheckBox*>("mxSweepPreview");
                auto* appearance=d->findChild<QComboBox*>("mxSweepDisplayMode");
                auto* precision=d->findChild<QComboBox*>("mxSweepAccuracy");
                auto* csv=commandButton(d,"mxGeometryTable");
                if(!scope || !tree || !precision || !show || !appearance || !csv){details+=" 遗漏包络控件。";return;}
                scope->setCurrentIndex(1);precision->setCurrentIndex(1);
                const QSet<int> ids{10,18,19,23,24,25,32};
                int count=0;
                for(QTreeWidgetItemIterator i(tree);*i;++i)if(ids.contains((*i)->data(0,Qt::UserRole).toInt())) {
                    (*i)->setCheckState(0,Qt::Checked);++count;
                }
                const bool done=count==ids.size() && press(d,"生成") && csv->isEnabled() && visible();
                auto* contacts=d->findChild<QCheckBox*>("mxSweepContacts");
                auto* seal=d->findChild<QCheckBox*>("mxSweepSeal");
                if(!contacts || !seal)return;
                const auto marked=[&]{return pre->GetSymbolController()->isExistSymbol("mxMotionPreviewContacts");};
                const bool usable=appearance->width()>appearance->fontMetrics().horizontalAdvance("半透明")+24 &&
                    appearance->height()>14 && appearance->isVisible();
                bool shown=capture("sweep-transparent",false)&&shot(d,"sweep-panel") && usable;
                details+=QString("显示方式宽 %1，可操作 %2。").arg(appearance->width()).arg(usable);
                const bool located=marked() && contacts->isVisible() && contacts->isChecked();
                contacts->click();
                const bool hidden=!marked();
                contacts->click();
                details+=QString("共边定位 %1，隐藏 %2，恢复 %3。").arg(located).arg(hidden).arg(marked());
                shown=shown && located && hidden && marked() && appearance->currentData()=="Transparent";
                appearance->setCurrentIndex(appearance->findData("Shaded"));
                shown=shown && capture("sweep-display",false);
                const int opaque=changedPixels("sweep-display"),transparent=changedPixels("sweep-transparent");
                shown=shown && opaque>1000 && transparent>1000;
                details+=QString("视口差异 %1/%2 像素。").arg(opaque).arg(transparent);
                auto* smooth=d->findChild<QCheckBox*>("mxSweepSmooth");
                if(!smooth || !smooth->isChecked())return;
                smooth->click();shown=shown && capture("sweep-exact",false) && csv->isEnabled();
                smooth->click();
                appearance->setCurrentIndex(appearance->findData("Edges"));
                const bool edge=capture("sweep-edges",false) && visible() && !smooth->isEnabled();
                appearance->setCurrentIndex(appearance->findData("Shaded"));
                show->click();const bool off=!visible() && !marked();show->click();
                details+=" 组合包络 "+status(d);
                const bool inserted=done && visible() && press(d,"mxInsertMotionGeometry") && countGeometry()==1;
                ReferenceGeometry g;
                bool loaded=inserted && fresh(g) && g.envelope && g.smooth && g.sweep.included.size()==3 && g.sweep.poses==117;
                if(loaded){
                    const auto points=g.sweep.vertices;
                    const MxMotionCore::SweepDisplay display(g.sweep);
                    double radius=0.;
                    for(size_t j=0;j<points.size();++j){
                        double d=0.;
                        for(int i=0;i<3;++i)d=std::hypot(d,points[j][i]-display.points[j][i]);
                        radius=std::max(radius,d);
                    }
                    loaded=g.sweep.vertices==points && radius>0. && radius<=.350001*g.sweep.cellMm;
                    details+=QString("显示最大偏移 %1 mm，原始坐标保留 %2。").arg(radius).arg(loaded);
                }
                const bool files=loaded && save(g,GeometryFile::Stl,"fourbar.stl") && save(g,GeometryFile::Faces,"fourbar-surface.csv") &&
                    save(g,GeometryFile::Poses,"fourbar-poses.csv") && save(g,GeometryFile::Info,"fourbar-info.json") &&
                    save(g,GeometryFile::Table,"fourbar-check.csv") && save(g,GeometryFile::Step,"fourbar-envelope.step") &&
                    save(g,GeometryFile::Contacts,"fourbar-contacts.csv");
                if(loaded) {
                    const auto original=g.pack();
                    auto probe=g;
                    const auto reject=[&](QJsonObject bad,bool solid) {
                        QString error;
                        return !probe.restore(bad,solid,error) && !error.isEmpty() && probe.sweep.vertices.empty() &&
                            probe.sweep.shape.IsNull() && probe.sweep.volumeMm3==0. && probe.sweep.contacts.empty();
                    };
                    bool valid=true;
                    for(bool solid:{false,true}) {
                        auto bad=original;bad["volume_mm3"]=0.;
                        valid=valid && reject(bad,solid);
                        bad=original;auto poses=bad["samples"].toArray();auto sample=poses.first().toArray();
                        for(int k=7;k<=10;++k)sample[k]=0.;
                        poses[0]=sample;bad["samples"]=poses;
                        valid=valid && reject(bad,solid);
                        bad=original;bad["blocks"]=0;valid=valid && reject(bad,solid);
                        valid=valid && probe.restore(original,solid,why) && probe.sweep.contacts.size()==2;
                    }
                    details+=QString("六个损坏记录无残留，再恢复有效记录 %1。").arg(valid);
                    loaded=loaded && valid;
                }
                const auto state=trialSourceKey(rec.extDoc,scenario)==baseHash;
                precision->setCurrentIndex(0);
                const bool stale=!visible() && !csv->isEnabled();
                const bool undo=countGeometry()==1 && rollback("motionReferenceGeometry");
                precision->setCurrentIndex(1);seal->setChecked(true);
                ReferenceGeometry closed;
                const bool repaired=press(d,"生成") && !marked() && !contacts->isVisible() &&
                    press(d,"mxInsertMotionGeometry") && countGeometry()==1 && fresh(closed) &&
                    closed.sweep.filledCells>0 && !closed.sweep.edgeContacts && !closed.sweep.cornerContacts &&
                    closed.sweep.volumeMm3>=g.sweep.volumeMm3 && save(closed,GeometryFile::Stl,"sealed.stl") &&
                    save(closed,GeometryFile::Poses,"sealed-poses.csv") && save(closed,GeometryFile::Faces,"sealed-surface.csv") &&
                    save(closed,GeometryFile::Info,"sealed-info.json") && save(closed,GeometryFile::Step,"sealed.step") &&
                    save(closed,GeometryFile::Contacts,"sealed-contacts.csv");
                bool removed=countGeometry()==1 && rollback("motionReferenceGeometry");
                details+=QString("封合 %1，原始 %2 条多面共边、%3 个角接触，补入 %4 格，体积 %5。%6")
                    .arg(repaired).arg(g.sweep.edgeContacts).arg(g.sweep.cornerContacts).arg(closed.sweep.filledCells)
                    .arg(closed.sweep.volumeMm3,0,'g',11).arg(status(d));
                details+=QString(" 条目 %1 计算 %2 预览 %3/%4/%5 保存 %6 还原 %7 文件 %8 原模型 %9 过期 %10 撤销 %11 体积 %12 %13 %14 ")
                    .arg(count).arg(done).arg(shown).arg(edge).arg(off).arg(inserted).arg(loaded).arg(files).arg(state).arg(stale).arg(undo)
                    .arg(g.sweep.volumeMm3,0,'g',11).arg(why,g.sweep.included.join("/"));
                // 全部活动件采用同一精度与世界坐标，单独验证，不与前面选取七个零件的体积混用。
                seal->setChecked(false);
                scope->setCurrentIndex(2);
                ReferenceGeometry all;
                const bool produced=press(d,"生成") && visible() && capture("sweep-all",false) && shot(d,"sweep-all-panel")
                    && press(d,"mxInsertMotionGeometry") && countGeometry()==1 && fresh(all);
                const bool allFiles=produced && save(all,GeometryFile::Stl,"assembly.stl")
                    && save(all,GeometryFile::Poses,"assembly-poses.csv") && save(all,GeometryFile::Info,"assembly-info.json")
                    && save(all,GeometryFile::Faces,"assembly-surface.csv") && save(all,GeometryFile::Step,"assembly-envelope.step");
                const bool reverted=countGeometry()==1 && rollback("motionReferenceGeometry");
                details+=QString("全机构 %1，导出 %2，撤销 %3，%4 个运动体，%5 个姿态，网格 %6 mm，体积 %7 mm³。%8 %9。")
                .arg(produced).arg(allFiles).arg(reverted).arg(all.sweep.included.size()).arg(all.sweep.poses)
                .arg(all.sweep.cellMm).arg(all.sweep.volumeMm3,0,'g',12).arg(status(d),why);
                const bool full=produced && allFiles && reverted && completeFourbarSweep(all.sweep);
                ReferenceGeometry fixed;
                auto* cell=d->findChild<QLineEdit*>("mxSweepCell");
                precision->setCurrentIndex(precision->findData(0.));
                if(cell)cell->setText("5.62 mm");
                const bool manual=cell && cell->isVisible() && press(d,"生成") && visible() &&
                    press(d,"mxInsertMotionGeometry") && countGeometry()==1 && fresh(fixed) &&
                    fixed.sweep.included==all.sweep.included && std::abs(fixed.sweep.cellMm-5.62)<1.e-9 &&
                    fixed.sweep.poses==64 && std::abs(fixed.sweep.volumeMm3-1078339.)<1. &&
                    save(fixed,GeometryFile::Info,"assembly-5.62-info.json") &&
                    save(fixed,GeometryFile::Stl,"assembly-5.62.stl");
                const bool manualUndo=countGeometry()==1 && rollback("motionReferenceGeometry");
                details+=QString("常规 %1，指定边长 %2 mm，%3 个姿态，体积 %4 mm³，撤销 %5。%6")
                    .arg(full).arg(fixed.sweep.cellMm).arg(fixed.sweep.poses)
                    .arg(fixed.sweep.volumeMm3,0,'g',12).arg(manualUndo).arg(why);
                sweepChecks=full && manual && manualUndo && removed && repaired && done && shown && edge && off && loaded && files && state && stale && undo && std::abs(g.sweep.volumeMm3-395140.)<1.;
            });
            details+=QString("C06 拾取 %1 组合包络 %2。").arg(clicked).arg(sweepChecks);
        }
        bool library=false,curve=false,blocked=false;
        panel("study",[&](QDialog* d) {
            auto* tabs=d->findChild<QTabWidget*>("mxSpatialStudyTabs");if(!tabs)return;
            auto* button=commandButton(d,"复算选中项");auto* write=commandButton(d,"写回候选");
            auto* saved=d->findChild<QTableWidget*>("mxOptTrials");
            // 分层取样和提前收敛都会改变评价次数。界面应完整显示工程保存的每次评价。
            Trial::SpatialResult stored;
            const auto savedStudy=rec.extDoc.root["motionData"].toObject()["designOptimization"].toObject();
            const bool loadedStudy=stored.load(savedStudy["result"].toObject()) && !stored.history.isEmpty()
                && stored.evaluations>12 && stored.trials.size()==stored.evaluations
                && stored.history.back().evalCount==stored.evaluations;
            library=loadedStudy && button && write && !write->isEnabled() && button->isEnabled()
                && tabs->currentIndex()==2 && saved && saved->rowCount()==stored.evaluations;
            details+=QString("评价记录 表格 %1，工程 %2，末轮 %3。").arg(saved?saved->rowCount():-1)
                .arg(stored.evaluations).arg(stored.history.isEmpty()?-1:stored.history.back().evalCount);
            auto show=[&](int index,QString name){
                tabs->setCurrentIndex(index);QApplication::processEvents();
                return shot(d,stem+"-"+name);
            };
            show(0,"variables");show(1,"constraints");
            auto* count=d->findChild<QSpinBox*>("mxStudyIterations");
            if(count){count->stepUp();blocked=!button->isEnabled() && !write->isEnabled();count->stepDown();}
            bool calc=press(d,"开始寻优");
            if(!calc || tabs->count()<4){shot(d,stem+"-error");return;}
            show(3,"trials");
            curve=!spatial || (tabs->count()==5 && show(4,"path") && d->findChild<QTableWidget*>("mxSpatialPosition"));
            show(2,"optimization");
            bool reviewed=press(d,"复算选中项");
            interacted=shot(d,stem+"-review")&&reviewed&&press(d,"写回候选");
        });
        double x=rec.extDoc.entity("joints",1)["origin"].toObject()["x"].toDouble();
        const auto definition=rec.extDoc.root["motionData"].toObject()["designOptimization"].toObject();
        Trial::SpatialResult reviewed;
        const auto afterView=capture(stem+"-after",false);
        const double px=geometryCenter(pin,0),pz=geometryCenter(33);
        const double oldX=spatial?55.:60.;
        const auto newZ=rec.extDoc.entity("joints",2)["origin"].toObject()["z"].toDouble();
        const bool moved=std::abs(px-pin0-x+oldX)<.0002 && (!spatial || std::abs(pz-tip0-newZ+60.)<.0002);
        bool valid=reviewed.load(definition["result"].toObject()) && reviewed.applied && reviewed.candidate.feasible;
        const bool prepared=initialView && afterView && moved && curve && valid && library && blocked;
        details+=QString("结果 %1 写回 %2 历史保护 %3 视图 %4/%5 坐标 %6→%7, %8→%9 变换 %10。")
            .arg(library).arg(valid).arg(blocked).arg(initialView).arg(afterView).arg(pin0).arg(px).arg(tip0).arg(pz).arg(moved);
        RigidResult finalResult;
        if(spatial){
            StudyRequest req;req.sensor=1;req.boundSensor=true;req.sensorMin=-45.;req.sensorMax=10.;
            req.transmission=true;req.jointA=1;req.jointB=2;req.jointO4=3;req.minAngleDeg=45.;
            req.track=true;req.tracked.marker=1;req.maxRmseMm=.5;
            QFile csv(QDir(trialFolder()).filePath("spatial-fourbar-target.csv"));
            bool target=csv.open(QIODevice::ReadOnly) && parseStudyTargets(csv.readAll(),req.target,why);
            auto check=[&]{
                RigidResult r;StudyMetrics metrics;
                return target && solve(r) && r.frames.size()==201 && analyzeKinematicStudy(rec.extDoc,r,req,metrics,why)
                    && metrics.feasible() && metrics.rmseMm<.0002 && std::abs(px-geometryCenter(pin,0))<.0001 && std::abs(pz-geometryCenter(33))<.0001;
            };
            const bool ran=check();
            const bool undo=undoTrialEdit(md) && std::abs(geometryCenter(pin,0)-pin0)<.0001 && std::abs(geometryCenter(33)-tip0)<.0001;
            const bool redo=undoTrialEdit(md,true) && check();
            auto* hub=MotionPanelHub::instance();
            const auto folder=dir.filePath("四杆装配");QDir().mkpath(folder);
            const auto json=QDir(folder).filePath("调节后.motion.json");
            hub->exportMotionJsonInteractive(json);
            auto reload=[&]{
                if(!QFileInfo::exists(json))return false;
                hub->importMotionJsonInteractive(json);QApplication::processEvents();
                return check();
            };
            bool twice=reload() && reload();
            details+=QString("复算 %1 撤销 %2 重做 %3 重开两次 %4 X=%5 Z=%6 %7").arg(ran).arg(undo).arg(redo).arg(twice).arg(x).arg(newZ).arg(why);
            return prepared && interacted && ran && undo && redo && twice && clicked && sweepChecks;
        }
        StudyRequest req;req.sensor=1;req.boundSensor=true;req.sensorMax=20.;
        StudyMetrics base,final;
        bool ran=solve(finalResult)&&analyzeKinematicStudy(input->document,*before,req,base,why) &&
            analyzeKinematicStudy(rec.extDoc,finalResult,req,final,why);
        PointTrack track;track.joint=1;PathGeometry path;
        curve=buildMotionPath(*before,track,{},path,why) && exportPathCsv(path,dir.filePath("随体点轨迹.csv"),why)
            && writeMotionStep(path.shape,dir.filePath("随体点轨迹.step"),why);
        bool undo=rollback("motionData");
        details+=QString("X %1 mm · 摆角 %2° → %3° · 撤销重做 %4 · 轨迹导出 %5 ").arg(x).arg(base.sensorMax)
            .arg(final.sensorMax).arg(undo).arg(curve)+why;
        return prepared&&interacted&&ran&&curve&&std::abs(x-42.)<1.e-7 && !base.feasible()&&final.feasible()&&undo;
    }
    if(exercise==10) {
        panel("flex",[&](QDialog* d){
            bool modal=press(d,"检查频率与阻尼"),env=press(d,"计算逐节点包络");
            interacted=modal&&env&&shot(d,"stress-panel")&&press(d,"定位峰值帧");
        });
        if(before->flexBodies.size()!=1 || !input->geometry || input->geometry->flexBodies.size()!=1){
            details="归档缺少梁几何或柔性结果。";return false;
        }
        const auto& beam=input->geometry->flexBodies.front();
        const double young=beam.youngModulus/1000.;
        auto scan=[&](const RigidResult& r,FlexFieldEnvelope& envelope){
            std::vector<MxFlexStressEvaluator> evaluators(r.flexBodies.size());
            for(size_t i=0;i<evaluators.size();++i)evaluators[i].build(r.flexBodies[i],young,beam.poissonRatio);
            envelope.scan(r,evaluators,FlexDynamicQuantity::VonMisesStress);
            return envelope.peak(r,evaluators,-1);
        };
        FlexFieldEnvelope envelope,rerunEnvelope,dampedEnvelope;
        auto peak=scan(*before,envelope);
        NativeLoadExportOptions opts;opts.frames=NativeLoadFrames::Specified;opts.frameIndex=peak.peakFrameIndex;
        bool saved=envelope.exportCsv(*before,-1,dir.filePath("峰值包络.csv"),why)
            &&exportNativeLoads(dir.filePath("峰值帧载荷.csv"),*input,*before,{"joints",0},opts,why);
        RigidResult rerun;
        if(!solve(rerun)){details+=" 无阻尼复算失败。";return false;}
        const auto fresh=scan(rerun,rerunEnvelope);
        // 练习 10 显式设置 α=β=0。对照工况 F03 则使用默认瑞利阻尼，不限截止频率。
        auto compare=*input;
        auto geo=std::make_shared<NativeMotionGeometry>(*input->geometry);
        auto& config=geo->flexBodies.front().definition;
        NativeFlexSettings defaults;defaults.write(config);
        Trial::updateRow(compare.document,"autoFlexBodies",config);
        compare.geometry=geo;
        const bool same=peak.valid&&fresh.valid&&peak.nodeNumber==fresh.nodeNumber&&peak.peakFrameIndex==fresh.peakFrameIndex &&
            std::abs(peak.peakAbsSignedValue-fresh.peakAbsSignedValue)<1.e-7;
        // 由试件四面体单元独立组装 K、M 并对规定基座加速度分段求解，见 tests/check_beam_response.py。
        constexpr double exact=.04801635002;
        double lastError=1.,firstValue=0.,finalValue=0.;
        bool converged=true;
        auto series=[&](const RigidResult& result,const QString& filename){
            if(result.flexBodies.size()!=1)return false;
            const auto& flex=result.flexBodies.front();
            if(flex.modalCoordinates.size()!=result.frames.size())return false;
            QSaveFile file(dir.filePath(filename));if(!file.open(QIODevice::WriteOnly))return false;
            QTextStream s(&file);s.setRealNumberPrecision(17);s.setLocale(QLocale::c());
            for(size_t k=0;k<result.frames.size();++k){
                s<<result.frames[k].seconds;
                for(double q:flex.modalCoordinates[k])s<<','<<q;
                s<<'\n';
            }
            s.flush();return s.status()==QTextStream::Ok && file.commit();
        };
        saved=saved && series(*before,"beam-undamped.csv");
        for(int i=0;i<=5;++i){
            auto scheme=compare.document.entity("scenarios",scenario);
            compare.scenario.step=.0001/(1<<i);
            scheme["stepSize"]=compare.scenario.step;
            Trial::updateRow(compare.document,"scenarios",scheme);
            RigidResult damped;
            if(solveNativeMotion(compare,damped,why)!=SolveStatus::Completed || !damped.complete()){
                details="默认瑞利阻尼复算失败。"+why;return false;
            }
            const auto reference=scan(damped,dampedEnvelope);
            if(i==0) {
                firstValue=reference.peakAbsSignedValue;
                saved=saved && dampedEnvelope.exportCsv(damped,-1,dir.filePath("瑞利阻尼峰值包络.csv"),why);
            }
            saved=saved && series(damped,QString("beam-rayleigh-%1.csv").arg(i));
            finalValue=reference.peakAbsSignedValue;
            const double rel=std::abs(finalValue/exact-1.);
            converged=converged && reference.valid && reference.nodeNumber==2 &&
                std::abs(reference.peakTimeSec-.01114)<.00011 && rel<lastError;
            lastError=rel;
        }
        details=QString("界面检查 %1 · E=%2 MPa · 无阻尼峰值 %3 MPa @ %4 s · 归档复算一致 %5 · 瑞利阻尼 100 至 3.125 μs 峰值 %6 → %7 MPa · 闭式解误差 %8% · 导出 %9 ")
            .arg(interacted).arg(young).arg(peak.peakAbsSignedValue,0,'g',10).arg(peak.peakTimeSec)
            .arg(same).arg(firstValue,0,'g',10).arg(finalValue,0,'g',10).arg(100*lastError,0,'g',5).arg(saved)+why;
        return interacted && same && saved && std::abs(young-206.)<1.e-6 && converged && lastError<.003;
    }
    if(exercise==14) {
        if(!capture("wheel-rig",true))return false;
        auto doc=rec.extDoc;
        auto ext=doc.root["pluginExtensions"].toObject(),section=ext["vehicle"].toObject();
        auto objects=section["entities"].toArray();auto tire=objects[0].toObject();auto params=tire["params"].toObject();
        params["bench"]=QJsonObject{{"sweep","Compression"},{"from",0.},{"to",20.},{"samples",41},{"output","Fz"},
            {"fitFrom",0.},{"fitTo",10.},{"reference",QJsonArray{QJsonArray{0.,0.},QJsonArray{5.,600.},QJsonArray{10.,1200.},
            QJsonArray{15.,1800.},QJsonArray{20.,2400.}}}};
        tire["params"]=params;objects[0]=tire;section["entities"]=objects;ext["vehicle"]=section;doc.root["pluginExtensions"]=ext;
        commitTrialEdit(md,doc,"试验台参考数据");
        auto inspect=[&](int kind,const QString& name,bool bench) {
            openAdvanced("vehicle",main);
            auto w=findDock("mxVehicleManager");
            if(!w || QApplication::activeModalWidget())return false;
            auto* table=w->findChild<QTableWidget*>("mxVehicleTable");
            auto* remove=w->findChild<QPushButton*>("mxVehicleDelete");
            if(!table || table->rowCount()!=2 || !remove)return false;
            for(int row=0;row<table->rowCount();++row)
                if(table->item(row,0)->data(Qt::UserRole+1).toInt()==kind)table->setCurrentCell(row,0);
            if(table->currentRow()<0)return false;
            waitUi(45);
            if(kind==2 && (!shot(w,"vehicle-manager") || remove->isEnabled()))return false;
            if(!bench) {
                if(!press(w,"mxVehicleEdit"))return false;
                auto p=findDock("mxVehicleProperties");
                if(!p || QApplication::activeModalWidget())return false;
                const bool tested=shot(p,name) && press(p,"mxVehicleCancel");
                waitUi(85);
                return tested;
            }
            QObject timer;
            QTimer::singleShot(160,&timer,[&]{
                auto* b=qobject_cast<QDialog*>(QApplication::activeModalWidget());
                if(!b)return;
                QPointer<QDialog> alive=b;
                auto* samples=b->findChild<QTableView*>("mxTireSamples");
                if(samples && samples->model() && samples->model()->rowCount()==41) {
                    auto value=[&]{return samples->model()->index(20,3).data().toDouble();};
                    interacted=shot(b,"tire-bench") && value()==1000. && press(b,"mxTireFit") && value()==1200.
                        && shot(b,"tire-calibration") && press(b,"mxTireKeep");
                }
                if(alive && b->isVisible())b->reject();
            });
            const bool opened=press(w,"mxVehicleBench");
            if(w && w->isVisible())press(w,"mxPropertyClose");
            return opened && interacted;
        };
        const bool tireUi=inspect(1,"tire-editor",false);
        const bool roadUi=inspect(2,"road-editor",false);
        const bool rigUi=inspect(1,"tire-bench",true);
        details+=QString("轮胎 %1 道面 %2 台架 %3 ").arg(tireUi).arg(roadUi).arg(rigUi);
        interacted=tireUi && roadUi && rigUi;
        RigidResult r;bool ran=solve(r);
        double value=firstSample(r,"tires",1,"Fz");
        bool undo=rollback("pluginExtensions");
        details+=QString("台架标定 %1 · 轮胎法向力 %2 N · 撤销重做 %3").arg(interacted).arg(value).arg(undo);
        return interacted&&ran&&std::abs(value-1200.)<1.e-6&&undo;
    }
    if(exercise==16) {
        const auto targetFace=rec.extDoc.entity("vectorForces",5)["pressureFace"].toObject()["signature"].toString();
        const bool geometryVisible=capture("pressure-geometry",true) && std::abs(geometryCenter(1)-1.)<1.e-6;
        // 异步几何就绪后，折叠组仍可能在重排。先核对整行可见及命中对象，再截图和投递鼠标事件。
        auto pressureClick=[&](QWidget* dock,const QString& id,bool save=false){
            QPointer<QWidget> panel(dock);
            QPointer<QAbstractButton> button=dock->findChild<QAbstractButton*>(id);
            if(!button)return false;
            const bool reversing=id=="mxPressureReverse";
            auto reachable=[](QWidget* w,const QPoint& at){
                if(!w || !w->isVisible() || !w->isEnabled() || !w->visibleRegion().contains(at))return false;
                auto* top=w->window();
                for(auto* p=w->parentWidget();p;p=p->parentWidget()){
                    if(!p->rect().contains(QRect(w->mapTo(p,QPoint()),w->size())))return false;
                    if(p==top)break;
                }
                return top->childAt(w->mapTo(top,at))==w;
            };
            QVector<QRect> previous;
            int stable=0;
            QElapsedTimer elapsed;elapsed.start();
            while(elapsed.elapsed()<2500){
                waitUi(25);
                if(!panel || !button || !panel->isVisible() || QApplication::activeModalWidget())return false;
                auto at=button->rect().center();
                if(reversing)at.setX(qMin(at.x(),button->height()/2));
                bool visible=reachable(button,at);
                QVector<QRect> rects{panel->geometry(),QRect(button->mapToGlobal(QPoint()),button->size())};
                if(!reversing){
                    for(auto* name:{"mxPressureAccept","mxPressureCancel","mxPressureToVector"}){
                        auto* b=panel->findChild<QPushButton*>(name);
                        if(!b)return false;
                        if(b->objectName()=="mxPressureToVector" && !b->isVisible() && !save)continue;
                        visible=visible && reachable(b,b->rect().center());
                        rects.append(QRect(b->mapToGlobal(QPoint()),b->size()));
                    }
                }
                if(!visible){
                    auto* row=reversing?static_cast<QWidget*>(button.data()):panel->findChild<QPushButton*>("mxPressureAccept");
                    for(auto* p=row->parentWidget();p;p=p->parentWidget())
                        if(auto* scroll=qobject_cast<QScrollArea*>(p)){scroll->ensureWidgetVisible(row,0,row->height());break;}
                    stable=0;continue;
                }
                if(rects!=previous){previous=rects;stable=0;continue;}
                if(++stable<3)continue;
                if(save && !shot(panel,"pressure"))return false;
                const auto global=button->mapToGlobal(at);
                QMouseEvent down(QEvent::MouseButtonPress,at,global,Qt::LeftButton,Qt::LeftButton,Qt::NoModifier);
                QMouseEvent up(QEvent::MouseButtonRelease,at,global,Qt::LeftButton,Qt::NoButton,Qt::NoModifier);
                QApplication::sendEvent(button,&down);
                if(!button || !button->isDown())return false;
                QApplication::sendEvent(button,&up);
                return true;
            }
            details+=" 面压操作区未完整显示或无法点击 "+id;
            if(panel && button){
                shot(panel,"pressure-clipped-"+id);
                for(QWidget* w=button;w;w=w->parentWidget()){
                    const QRect bounds(button->mapTo(w,QPoint()),button->size());
                    details+=QString(" %1[%2x%3,建议%4,上限%5,范围%6-%7]")
                        .arg(w->metaObject()->className()).arg(w->width()).arg(w->height())
                        .arg(w->sizeHint().height()).arg(w->maximumHeight())
                        .arg(bounds.top()).arg(bounds.bottom());
                    if(w==panel)break;
                }
            }
            return false;
        };
        property("pressure","mxPlanarPressure","mxPressureCancel",[&](QWidget* d){
            interacted=pressureClick(d,"mxPressureReverse") && pressureClick(d,"mxPressureAccept",true);
        },true);
        RigidResult r;bool ran=solve(r);
        double fz=firstSample(r,"sensors",41,"SensorValue");
        double area=rec.extDoc.entity("vectorForces",5)["pressureAreaMm2"].toDouble();
        bool undo=rollback("motionData");
        details+=QString("面积 %1 mm² · 反向力 %2 N · 撤销重做 %3").arg(area).arg(fz).arg(undo);
        details+=QString(" · 平板中心 z %1 mm · 视口 %2").arg(geometryCenter(1)).arg(geometryVisible);
        auto* hub=MotionPanelHub::instance();
        bool pinned=false;
        hub->openEditVectorForce(5);
        if(auto d=findDock("mxPlanarPressure",true)){
            auto* item=d->findChild<QComboBox*>("mxPressureRecord");
            pinned=item && !item->isEnabled() && item->currentData().toInt()==5 && pressureClick(d,"mxPressureToVector");
            if(d && d->isVisible())press(d,"mxPressureCancel");
            waitUi(80);
        }
        const bool vector=pinned && !rec.extDoc.entity("vectorForces",5).contains("pressureFace");
        RigidResult equivalent;
        const bool equal=vector && solve(equivalent) && std::abs(firstSample(equivalent,"sensors",41,"SensorValue")+20.)<1.e-6;
        auto asLoad=[&](bool accept) {
            hub->openEditVectorForce(5);
            QApplication::processEvents();
            QComboBox* types=nullptr;
            for(auto* widget:QApplication::allWidgets())if(widget->isVisible() && widget->objectName()=="mxMotionLoadKind")
                types=qobject_cast<QComboBox*>(widget);
            if(!types || types->findText("平面压力")<0)return false;
            bool opened=false;
            types->setCurrentIndex(types->findText("平面压力"));
            auto d=findDock("mxPlanarPressure",true);
            if(d && !QApplication::activeModalWidget()){
                auto* face=d->findChild<QComboBox*>("mxPressureFace");
                auto* def=d->findChild<QComboBox*>("mxPressureDefinition");
                const int index=face?face->findData(targetFace):-1;
                if(index>=0 && def) {
                    face->setCurrentIndex(index);def->setCurrentIndex(1);
                    auto* edit=d->findChild<QPlainTextEdit*>("mxMotionExprEdit");
                    if(edit){
                        edit->setPlainText("0.02[MPa]");
                        opened=pressureClick(d,accept?"mxPressureAccept":"mxPressureCancel");
                    }
                }
                if(d && d->isVisible())press(d,"mxPressureCancel");
                waitUi(75);
            }
            return opened;
        };
        const bool cancel=equal && asLoad(false) && !rec.extDoc.entity("vectorForces",5).contains("pressureFace");
        RigidResult doubled;
        const bool back=cancel && asLoad(true) && rec.extDoc.collection("vectorForces").size()==1 &&
                       rec.extDoc.entity("vectorForces",5).contains("pressureFace") && solve(doubled);
        const auto after=firstSample(doubled,"sensors",41,"SensorValue");
        details+=QString(" · 树入口 %1 等效转换 %2 取消 %3 原位改回 %4 函数 %5 N").arg(pinned).arg(equal).arg(cancel).arg(back).arg(after);
        return geometryVisible&&interacted&&ran&&std::abs(fz-20.)<1.e-6&&std::abs(area-2000.)<1.e-6&&undo&&
            back && std::abs(after+40.)<1.e-6;
    }
    return false;
}
}

