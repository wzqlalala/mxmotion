#pragma execution_character_set("utf-8")
#include "TrialPanels.h"
#include "TrialDesktopActions.h"
#include <QToolButton>
#include <QDockWidget>
#include "TrialAssemblyMap.h"
#include "TrialPlacementPlan.h"
#include "TrialAssemblyKinematicsChecks.h"
#include "TrialMateJointChecks.h"
#include "MotionPanelHub.h"
#include "MotionMeasurementPanels.h"
#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mTreeModel.h"
#include "mxr/view/CCSMRendWidget.h"
#include "mxr/view/CCSMPreRender.h"
#include "mMechMainWindow.h"
#include "IRibbonHost.h"
#include <QElapsedTimer>
#include <QMouseEvent>
#include <QListWidget>
#include <QTreeView>
#include <QApplication>

namespace MxMotionExt {
using namespace MotionOcc;
using namespace Trial;
namespace {
void waitPlacement(int ms=60){
    QEventLoop loop;QTimer::singleShot(ms,&loop,&QEventLoop::quit);loop.exec();
}
void keyPlacement(QWidget* receiver,int k,Qt::KeyboardModifiers mods=Qt::NoModifier){
    QKeyEvent down(QEvent::KeyPress,k,mods);
    QKeyEvent up(QEvent::KeyRelease,k,mods);
    QApplication::sendEvent(receiver,&down);QApplication::sendEvent(receiver,&up);
}
void dragPlacement(QWidget* dest,QPoint from,QPoint to,bool undo=false) {
    auto send=[&](QEvent::Type e,QPoint p){
        QMouseEvent move(e,p,dest->mapToGlobal(p),e==QEvent::MouseMove?Qt::NoButton:Qt::LeftButton,
                         e==QEvent::MouseButtonRelease?Qt::NoButton:Qt::LeftButton,Qt::NoModifier);
        QApplication::sendEvent(dest,&move);
    };
    send(QEvent::MouseButtonPress,from);
    for(int i=1;i<=8;++i)send(QEvent::MouseMove,from+(to-from)*i/8);
    if(undo)keyPlacement(dest,Qt::Key_Escape);
    else send(QEvent::MouseButtonRelease,to);
    waitPlacement();
}
}
bool verifyPlacement(QWidget* main,QString& log,const std::function<bool(const QString&,bool)>& capture,
                     const std::function<double(int,int)>& center) {
    if(!Trial::checkAssemblyKinematics(log)) return false;
    QString conversionError;
    if(!Trial::checkMateJointProposals(conversionError)){log+=conversionError;return false;}
    log+=QStringLiteral("配合转副、停用过滤和重复检查通过。");
    auto* vm=MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel();
    auto* view=vm?vm->getPreRenderWidget():nullptr;
    if(!view || !view->getOsgWidget())return false;
    auto* canvas=view->getOsgWidget();
    auto* model=vm->getModelData();
    if(!model)return false;
    const int activeModel=model->getModelDataID();
    auto& record=mxMotionRecord(model);
    const auto snapshot=measurementDocument();
    const auto restore=record.undoEdits.size();
    auto* host=MechMainWindow::mMechMainWindow::getInstance()->getRibbonHost();
    if(host)host->switchToPage("装配");
    waitPlacement(150);
    auto* mate=main->findChild<QToolButton*>("mxAssemblyPageMate");
    auto* snap=main->findChild<QToolButton*>("mxAssemblySnap");
    if(!mate || !mate->isVisible() || !snap || !snap->isVisible()){
        capture("assembly-toolbar-error",false);log+="装配页签或配合命令不可见。";return false;
    }
    int leafCount=0,roleCount=0;
    for(auto* tree:main->findChildren<QTreeView*>()){
        if(!tree->isVisible() || !tree->model())continue;
        auto* data=tree->model();
        std::function<void(const QModelIndex&,int,bool)> visit=[&](const QModelIndex& at,int depth,bool assembly){
            if(depth>24)return;
            for(int row=0;row<data->rowCount(at);++row){
                auto item=data->index(row,0,at);
                if(!item.isValid())continue;
                const auto name=item.data().toString();
                // 工作台允许同时打开多个工程。只统计当前工程的装配结构和配合节点。
                if((name=="装配结构" || name=="装配配合") &&
                   item.data(MechPreData::Roles::ModelRole).toInt()!=activeModel)continue;
                if(name=="轴向偏置")roleCount=data->rowCount(item);
                if(assembly && !name.trimmed().isEmpty() && !name.contains('#') && !data->rowCount(item))++leafCount;
                if(depth<2 || assembly || name=="装配结构" || name=="装配配合")
                    visit(item,depth+1,assembly || name=="装配结构");
            }
        };
        visit({},0,false);
        if(leafCount>0)break;
    }
    log+=QString("装配结构 %1 个零件，配合对象 %2 个。").arg(leafCount).arg(roleCount);
    if(!capture("assembly-toolbar",false) || leafCount!=23 || roleCount!=2)return false;
    snap->click();QElapsedTimer waiting;waiting.start();
    QPointer<QWidget> panel;
    while(waiting.elapsed()<8000 && !panel){
        waitPlacement(35);
        for(auto* w:main->findChildren<QWidget*>("mxAssemblyOffset"))
            if(w->isVisible() && w->property("ready").toBool()){panel=w;break;}
    }
    auto* op=panel?panel->findChild<QComboBox*>("mxMateOperation"):nullptr;
    auto* cancel=panel?panel->findChild<QPushButton*>("mxMateCancel"):nullptr;
    const bool snapMode=op && op->currentText()=="临时吸附";
    if(cancel)cancel->click();
    waitPlacement();
    if(!snapMode || !cancel || record.undoEdits.size()!=restore){log+="临时吸附入口失败。";return false;}
    if(host)host->switchToPage("几何");
    canvas->setFocus();waitPlacement();
    keyPlacement(canvas,Qt::Key_T,Qt::ControlModifier|Qt::AltModifier);
    QPointer<QWidget> p=main->findChild<QWidget*>("mxComponentPlacement");
    if(!p){log+="未找到精确移动面板。";return false;}
    auto press=[&](const char* name){
        if(!p)return false;
        auto* button=p->findChild<QPushButton*>(name);
        if(!button || !button->isEnabled())return false;
        button->click();waitPlacement();return true;
    };
    auto fail=[&](const QString& why) {
        auto* message=p?p->findChild<QLabel*>("mxMoveStatus"):nullptr;
        log+=why+" "+(message?message->text():QString());
        capture("placement-error",false);
        press("mxMoveCancel");
        if(record.undoEdits.size()>restore)undoTrialEdit(model);
        return false;
    };
    QElapsedTimer timer;timer.start();
    while(p && !p->property("ready").toBool() && timer.elapsed()<8000)waitPlacement(20);
    if(!p || !p->property("ready").toBool())return fail("装配未就绪");
    auto* list=p->findChild<QListWidget*>("mxMoveInstances");
    auto* dx=p->findChild<QLineEdit*>("mxMoveDX");
    auto* az=p->findChild<QLineEdit*>("mxMoveRZ");
    auto* frame=p->findChild<QComboBox*>("mxMoveFrame");
    auto* preview=p->findChild<QCheckBox*>("mxMovePreview");
    auto* info=p->findChild<QLabel*>("mxMoveStatus");
    auto* ok=p->findChild<QPushButton*>("mxMoveOk");
    if(!list || list->count()!=23 || !dx || !az || !preview || !frame || !ok || !info ||
       frame->findData(-2)<0 || frame->count()!=4)
        return fail("选项或装配数量错误");
    press("mxMoveClear");
    auto* select=p->findChild<QPushButton*>("mxMoveParts");
    if(!select || !select->isEnabled())return fail("零件拾取未启用");
    if(!select->isChecked())press("mxMoveParts");
    const auto camera=view->getCameraController();
    const auto ratio=canvas->devicePixelRatioF();
    auto clickPart=[&](float z,Qt::MouseButton b,Qt::KeyboardModifiers mods) {
        const auto projected=camera->worldToScreen({100.f,0.f,z});
        const QPoint q(qRound(projected.x/ratio),qRound(projected.y/ratio));
        if(!canvas->rect().contains(q))return false;
        for(auto type:{QEvent::MouseButtonPress,QEvent::MouseButtonRelease}) {
            QMouseEvent e(type,q,canvas->mapToGlobal(q),b,type==QEvent::MouseButtonRelease?Qt::NoButton:b,mods);
            QApplication::sendEvent(canvas,&e);
        }
        waitPlacement();
        return p && p->isVisible() && select->isChecked();
    };
    auto selected=[&](bool first,bool second) {
        for(int i=0;i<list->count();++i)if((list->item(i)->checkState()==Qt::Checked)!=(i==0?first:i==1?second:false))return false;
        return true;
    };
    if(!clickPart(-3.f,Qt::LeftButton,Qt::NoModifier) || !selected(true,false))return fail("单击未选中下销 "+p->findChild<QLabel*>("mxMoveNames")->text());
    if(!clickPart(9.f,Qt::LeftButton,Qt::ControlModifier) || !selected(true,true))return fail("添加上销失败 "+p->findChild<QLabel*>("mxMoveNames")->text());
    if(!clickPart(-3.f,Qt::RightButton,Qt::ControlModifier) || !selected(false,true))return fail("移除下销失败");
    keyPlacement(canvas,Qt::Key_Escape);waitPlacement();
    if(!p || !p->isVisible() || select->isChecked() || !selected(false,true))return fail("Esc 未保留选择");
    log+="装配视口单选、Ctrl 添加与移除、Esc 保留选择通过。";
    if(!p->findChild<QLabel*>("mxMoveNames")->text().contains("自由度"))return fail("缺少装配自由度信息");
    dx->setText("12 mm");waitPlacement(100);
    if(ok->isEnabled() || !info->text().contains("冲突") || p->property("previewCount").toInt())return fail("单件冲突未拦截");
    press("mxMoveClear");list->item(0)->setCheckState(Qt::Checked);
    dx->setText("1.2 cm");waitPlacement(110);
    if(!ok->isEnabled() || p->property("previewCount").toInt()!=2 || !info->text().contains("随配合") ||
       std::abs(center(1,0)-100.)>1.e-4 || !capture("placement-follow",false))return fail("配合跟随预览失败");
    preview->setChecked(false);
    if(p->property("previewCount").toInt()!=0)return fail("关闭预览未还原");
    preview->setChecked(true);
    dx->setText("10 N");waitPlacement(100);
    if(ok->isEnabled())return fail("量纲检查未生效");
    press("mxMoveReset");
    list->item(1)->setCheckState(Qt::Checked);
    frame->setCurrentIndex(2);
    az->setText("0.25 rad");waitPlacement(100);
    if(!ok->isEnabled() || p->property("previewCount").toInt()!=2)return fail("绕局部 Z 轴转动失败");
    press("mxMoveReset");
    auto* direction=p->findChild<QLineEdit*>("mxMoveCustomAxis");
    auto* constrained=p->findChild<QCheckBox*>("mxMoveConstrained");
    if(!direction || !constrained || !constrained->isChecked())return fail("缺少沿约束拖动或指定轴向");
    frame->setCurrentIndex(frame->findData(-2));
    direction->setText("0,0,0");az->setText("15");waitPlacement(110);
    if(ok->isEnabled() || !info->text().contains("轴"))return fail("零方向未拦截");
    direction->setText("1, 1, 1");waitPlacement(110);
    if(!ok->isEnabled() || p->property("previewCount").toInt()!=2)return fail("指定轴转动预览错误");
    press("mxMoveReset");frame->setCurrentIndex(2);
    canvas->setFocus();keyPlacement(canvas,Qt::Key_W);waitPlacement(140);
    auto* gizmo=main->findChild<QWidget*>("mxPlacementGizmo");
    if(!gizmo || !gizmo->isVisible())return fail("操纵器没有显示");
    auto pixel=[&](const char* key){return canvas->mapFromGlobal(gizmo->mapToGlobal(gizmo->property(key).toPoint()));};
    const auto from=pixel("handleX");
    dragPlacement(canvas,from,from+QPoint(44,0),true);
    if(dx->text().toDouble()!=0. || p->property("previewCount").toInt())return fail("拖动取消失败");
    dragPlacement(canvas,from,from+QPoint(44,0));
    if(std::abs(dx->text().toDouble())<.01 || !ok->isEnabled() || !capture("placement-gizmo",false))
        return fail(QString("手柄拖动失败，起点 %1,%2").arg(from.x()).arg(from.y()));
    press("mxMoveReset");
    const auto aroundZ=pixel("ringZ");
    const auto turnZ=pixel("turnZ");
    dragPlacement(canvas,aroundZ,turnZ);
    const auto degrees=az->text().toDouble();
    if(std::abs(degrees)<10. || !ok->isEnabled() || !capture("placement-rotation",false))
        return fail(QString("绕 Z 轴拖动失败 %1°").arg(degrees));
    press("mxMoveReset");
    for(const char* key:{"planeXY","planeYZ","planeZX"}){
        if(!gizmo->property(key).isValid())continue;
        const auto at=pixel(key);
        dragPlacement(canvas,at,at+QPoint(25,16));
        if(!ok->isEnabled() || p->property("previewCount").toInt()!=2)
            return fail(QString("平面手柄 %1 拖动失败").arg(key));
        press("mxMoveReset");log+=" · 平面拖动通过";break;
    }
    const auto hub=pixel("pivotHandle");
    auto target=[&](float z){
        const auto pt=view->getCameraController()->worldToScreen({100.f,0.f,z});
        return QPoint(qRound(pt.x/canvas->devicePixelRatioF()),qRound(pt.y/canvas->devicePixelRatioF()));
    };
    auto drop=target(-3.f);
    if((drop-hub).manhattanLength()<(target(9.f)-hub).manhattanLength())drop=target(9.f);
    dragPlacement(canvas,hub,drop);
    auto* pivot=p->findChild<QComboBox*>("mxMoveCenterMode");
    if(!pivot || pivot->currentIndex()!=2 || p->property("previewCount").toInt()!=0 ||
       !info->text().contains("指南针已附着"))return fail("拖动中心至销轴几何失败");
    log+=" · 指南针附着后模型未移动";
    pivot->setCurrentIndex(0);
    frame->setCurrentIndex(1);
    dx->setText("0.012 m");waitPlacement(120);
    if(!press("mxMoveOk"))return fail("确认移动失败");
    const auto current=measurementDocument();
    QString problem;
    MxGeo::Poses poses;
    bool applied=MxGeo::solveMates(current,23,poses,problem) && current.root["assemblyPositions"].toArray().size()==2 &&
        std::abs(center(1,0)-112.)<1.e-4 && std::abs(center(2,0)-112.)<1.e-4 &&
        std::abs(poses.value(1)(0,3)-12.)<1.e-5 && std::abs(poses.value(2)(0,3)-12.)<1.e-5;
    if(!applied)return fail(QString("确认移动后 X=%1/%2 ").arg(center(1,0)).arg(center(2,0))+problem);
    const auto checkStep=[&](bool redo,double wanted){
        const bool result=undoTrialEdit(model,redo);
        const double x=center(1,0),y=center(2,0);
        if(result && std::abs(x-wanted)<1.e-4 && std::abs(y-wanted)<1.e-4)return true;
        log+=QString(" %1 返回 %2，双销位置 %3 和 %4 mm，期望 %5 mm。")
            .arg(redo?"重做":"撤销").arg(result).arg(x,0,'g',10).arg(y,0,'g',10).arg(wanted);
        const auto& stack=redo?record.redoEdits:record.undoEdits;
        if(!stack.empty() && !result){
            const auto& expected=redo?stack.back().before:stack.back().after;
            const auto& got=record.extDoc;
            for(auto k:got.root.keys())if(got.root[k]!=expected.root[k]){
                log+=" "+k;
                if(k=="motionData")for(auto f:got.root[k].toObject().keys())
                    if(got.root[k].toObject().value(f)!=expected.root[k].toObject().value(f))log+="."+f;
            }
        }
        return false;
    };
    if(!checkStep(false,100.) || !checkStep(true,112.) || !checkStep(false,100.))return fail("定位撤销失败");
    const auto restored=measurementDocument();
    if(snapshot.root.value("assemblyPositions")!=restored.root.value("assemblyPositions"))return fail("自由位姿未还原");
    log+=QString("精确移动，23 件，单件冲突、跟随、量纲与取消通过。两销轴平移 12 mm，圆环转角 %1°，撤销重做通过。").arg(degrees,0,'g',6);
    return true;
}

// 用菜单编辑两个不同实例，导出后同时核验数值矩阵和宿主网格，避免重复套用变换。
bool verifyFreePlacement(QWidget* main,const QDir& out,QString& log,const std::function<double(int,int)>& center,
                         const std::function<bool()>& checkSolution){
    auto* hub=MotionPanelHub::instance();
    if(auto* monitor=main->findChild<QDockWidget*>("mxMeasurementDock"))monitor->hide();
    DesktopActions ui(main,out,"08-placement",log);
    auto* cmd=ui.ribbon("几何","精确移动");
    ui.settle();
    if(!ui.tap(cmd)){log+="精确移动入口不可用。";return false;}
    QPointer<QWidget> p=ui.visible("mxComponentPlacement");
    auto fail=[&](const QString& what){
        auto* text=p?p->findChild<QLabel*>("mxMoveStatus"):nullptr;
        log+=" · "+what+(text?text->text():QString());
        ui.save("failure");
        if(p && p->isVisible())ui.choose(p,"取消");
        return false;
    };
    QElapsedTimer timer;timer.start();
    while(p && !p->property("ready").toBool() && timer.elapsed()<8000)ui.wait(25);
    if(!p || !p->property("ready").toBool())return fail("未就绪");
    auto* list=p->findChild<QListWidget*>("mxMoveInstances");
    if(!list || list->count()!=23)return fail("零件数量");
    if(!ui.choose(p,"清空"))return fail("清空");
    QVector3D before[2],after[2];
    auto actual=[&](int k){return QVector3D(float(center(k,0)),float(center(k,1)),float(center(k,2)));};
    for(int instance:{3,4}){
        auto* item=list->item(instance-1);
        if(!item || item->data(Qt::UserRole).toInt()!=instance)return fail("实例号");
        list->scrollToItem(item,QAbstractItemView::EnsureVisible);
        auto r=list->visualItemRect(item);
        const auto point=instance==3?r.center():QPoint(r.left()+18,r.center().y());
        if(!ui.tap(list->viewport(),point) || item->checkState()!=Qt::Checked)return fail(QString("列表选择 #%1").arg(instance));
        before[instance-3]=actual(instance);
    }
    if(!ui.replaceText(p->findChild<QLineEdit*>("mxMoveDX"),"12") ||
       !ui.replaceText(p->findChild<QLineEdit*>("mxMoveDY"),"1.2") ||
       !ui.replaceText(p->findChild<QLineEdit*>("mxMoveRZ"),"90"))return fail("位姿录入");
    ui.settle(1000);
    if(!ui.save("preview") || !ui.choose(p,"确定"))return fail("确定");
    ui.settle(1100);
    const auto current=measurementDocument();
    const auto positions=current.root.value("assemblyPositions").toArray();
    const auto pivot=(before[0]+before[1])*.5f;
    auto check=[&]{
        const auto doc=measurementDocument();
        MxGeo::Poses matrices;QString issue;
        if(positions.size()!=2 || doc.root.value("assemblyPositions").toArray()!=positions ||
           !MxGeo::solveMates(doc,23,matrices,issue)){log+="矩阵："+issue;return false;}
        for(int id:{3,4}){
            const auto pose=matrices.value(id);
            const auto point=actual(id);
            if(!std::isfinite(point.lengthSquared()) || (pose.map(before[id-3])-point).length()>1.e-4f ||
              (pose.mapVector({1,0,0})-QVector3D(0,1,0)).length()>1.e-5f ||
              (pose.map(pivot)-pivot-QVector3D(12.f,1.2f,0.f)).length()>1.e-4f ||
              (after[id-3]-point).length()>1.e-4f){
                log+=QString("部件 %1 实际中心 %2,%3,%4 误差 %5。").arg(id).arg(point.x()).arg(point.y()).arg(point.z())
                    .arg((pose.map(before[id-3])-point).length());
                return false;
            }
        }
        return true;
    };
    for(int id:{3,4})after[id-3]=actual(id);
    if(!check() || !ui.save("result"))return fail("位姿确认");
    auto file=out.filePath("跨目录重开/组合定位.motion.json");
    hub->exportMotionJsonInteractive(file);
    NativeMotionDocument saved;QString issue;
    if(!readNativeMotionDocument(file,saved,issue) || saved.root.value("assemblyPositions").toArray()!=positions ||
       !QDir::isRelativePath(saved.root.value("geometryExchange").toObject()["stepFile"].toString()))return fail("位姿导出 "+issue);
    for(int round=1;round<=2;++round){
        hub->importMotionJsonInteractive(file);
        ui.wait();
        if(!check() || !checkSolution())return fail(QString("自由定位重开 %1").arg(round));
    }
    log+=" · 3、4 号件世界 X+12 mm，Y+1.2 mm，绕中心 Z+90°，两次重开实测中心、矩阵、12 mm 轴端间隙一致。";
    return ui.good;
}
}
