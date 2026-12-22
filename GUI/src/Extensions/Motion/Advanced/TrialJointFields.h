#pragma once
#pragma execution_character_set("utf-8")
#include "TrialDesktopActions.h"
#include "MotionMeasurementPanels.h"
#include "MotionPanelHub.h"
#include "NativeMotionSolver.h"
#include "NativeJointFriction.h"
#include "mFoldSection.h"
#include <QCheckBox>
#include <QFocusEvent>
#include <QApplication>
#include <QDir>
#include <QLineEdit>
#include <QScrollArea>
#include <cmath>
#include <functional>
#include <limits>

namespace MxMotionExt::Trial {

inline void checkJointFields(QWidget* main,const QDir& out,const QString& id,
                             MotionOcc::NativeMotionInput input,
                             const std::function<void(bool,QString,QString)>& test) {
    QString log;
    DesktopActions ui(main,out,id+"-joint",log);
    auto* hub=MotionPanelHub::instance();
    const auto joint=[] {return measurementDocument().entity("joints",0);};
    const auto original=joint();
    const auto old=MotionOcc::jointDamping(original);
    const auto oldSpeed=original["friction"].toObject()["transitionSpeed"].toDouble(1.);
    hub->openEditJoint(0);ui.wait(260);
    auto* check=main->findChild<QCheckBox*>("mxJointFrictionEnabled");
    if (!check) {test(false,id+" 未找到摩擦面板",log);return;}
    MechMainWindow::FoldSection* fold=nullptr;
    for (auto* parent=check->parentWidget();parent && !fold;parent=parent->parentWidget())
        fold=dynamic_cast<MechMainWindow::FoldSection*>(parent);
    if (!fold) {test(false,id+" 未找到摩擦分组",log);return;}
    const auto reveal=[&](QWidget* w) {
        if (!w || !w->isVisible()) return false;
        for (auto* p=w->parentWidget();p;p=p->parentWidget())
            if (auto* area=qobject_cast<QScrollArea*>(p)) area->ensureWidgetVisible(w,4,18);
        ui.wait(70);
        return !w->visibleRegion().isEmpty();
    };
    if (!fold->isExpanded()) {fold->setExpanded(true);ui.wait(160);}
    auto* speed=fold->findChild<QLineEdit*>("mxJointTransitionSpeed");
    auto* axial=fold->findChild<QLineEdit*>("mxJointTranslationDamping");
    auto* rotary=fold->findChild<QLineEdit*>("mxJointRotationDamping");
    const auto same=[](double a,double b) {return std::abs(a-b)<1.e-11;};
    const auto correct=[&](QLineEdit* field,double value,QString unit) {
        return reveal(field) && field->isEnabled() && field->property("mxQuantityUnit")==unit &&
            !field->toolTip().isEmpty() && same(field->text().toDouble(),value);
    };
    const bool shown=correct(speed,oldSpeed,"mm/s") && correct(axial,old.translation,"N·s/mm") &&
        correct(rotary,old.rotation,"N·mm·s/rad");
    const auto detail=[&] {return QString("过渡速度 %1，平动 %2，转动 %3 ").arg(speed?speed->text():"-")
        .arg(axial?axial->text():"-").arg(rotary?rotary->text():"-")+log;};
    test(shown && original==joint(),id+" 打开柱面副显示两种阻尼和过渡速度，保持原数据",detail());
    trialWindowImage(main).save(out.filePath(id+"-joint-panel.png"));
    if (!shown) return;
    const auto toggle=[&] { if (!reveal(check)) return false;
        const bool ok=ui.tap(check,QPoint(8,check->height()/2));ui.wait(140);return ok; };
    const bool disabled=toggle() && !speed->isEnabled() && !axial->isEnabled() && !rotary->isEnabled();
    const bool reset=toggle() && speed->isEnabled() && axial->isEnabled() && rotary->isEnabled();
    test(disabled && reset && original["friction"]==joint()["friction"],id+" 停用再启用保留摩擦参数",detail());
    const auto enter=[&](QLineEdit* edit,const QString& text) {
        if (!reveal(edit) || !ui.replaceText(edit,text)) return false;
        ui.key(edit,Qt::Key_Return);ui.wait(125);return true;
    };
    auto fields=[&] {return joint()["friction"].toObject();};
    const bool set=enter(speed,"0.005 m/s") && enter(axial,"20 N*s/m") && enter(rotary,"0.12 N*m*s/rad");
    test(set && same(fields().value("transitionSpeed").toDouble(),5.) &&
         same(MotionOcc::jointDamping(joint()).translation,.02) && same(MotionOcc::jointDamping(joint()).rotation,120.),
         id+" 速度与两种阻尼从米制切换到毫米制",detail());
    const auto edited=joint();
    const bool blocked=enter(axial,"12 N") && joint()==edited;
    ui.key(axial,Qt::Key_Escape);ui.wait(80);
    test(blocked && joint()==edited && same(axial->text().toDouble(),.02),
         id+" 力不能覆盖阻尼，按 Esc 恢复有效值",detail());
    const bool invalid=enter(axial,"18 N") && joint()==edited;
    ui.tap(rotary);ui.wait(110);
    // 隔离桌面未激活窗口时，系统不一定分派切焦事件。向相同控件补投一次真实的失焦事件。
    if (!axial->hasFocus() && axial->text().contains("N")) {
        QFocusEvent event(QEvent::FocusOut,Qt::TabFocusReason);
        QApplication::sendEvent(axial,&event);
    }
    test(invalid && joint()==edited && same(axial->text().toDouble(),.02),
         id+" 拒绝错误量纲，移出焦点恢复有效值",detail());
    const auto document=measurementDocument();
    hub->uneditAll(true);ui.wait(135);
    hub->openEditJoint(0);ui.wait(220);
    if (!fold->isExpanded()) {fold->setExpanded(true);ui.wait(150);}
    test(joint()==edited && correct(speed,5.,"mm/s") && correct(axial,.02,"N·s/mm") &&
         correct(rotary,120.,"N·mm·s/rad"),id+" 重开运动副保留参数",detail());
    trialWindowImage(main).save(out.filePath(id+"-joint-edited.png"));
    QString issue;
    MotionOcc::NativeMotionDocument reopened;
    const auto path=out.filePath(id+"-joint-edited.motion.json");
    const bool saved=MotionOcc::writeNativeMotionDocument(path,document,issue,true) &&
        MotionOcc::readNativeMotionDocument(path,reopened,issue) && reopened.entity("joints",0)==edited;
    test(saved,id+" 保存并读回运动副",issue);
    if (!saved) return;
    input.document=reopened;
    MotionOcc::RigidResult r;
    const bool done=MotionOcc::validateNativeMotionDocument(input.document,issue) &&
        MotionOcc::solveNativeMotion(input,r,issue)==MotionOcc::SolveStatus::Completed && r.complete();
    auto last=[&](const QString& group,int source,const QString& name) {
        for (const auto& c:r.channels)
            if (c.sourceType==group && c.sourceId==source && c.variable==name && !c.values.empty()) return c.values.back();
        return std::numeric_limits<double>::quiet_NaN();
    };
    const double speedZ=last("bodies",1,"Velocity"),omega=last("bodies",1,"AngularVelocity")*std::acos(-1.)/180.;
    const double load=last("joints",0,"RadialLoad"),force=last("joints",0,"FrictionForceZ"),torque=last("joints",0,"FrictionTorqueZ");
    const auto mu=[](double x) {return .2*std::tanh(10.*x)+.1*x*std::exp(.5*(1.-x*x));};
    test(done && std::abs(load-20.)<1.e-6 && std::abs(force+.02*speedZ+load*mu(speedZ/5.))<1.e-6 &&
         std::abs(torque+120.*omega+5.*load*mu(omega))<1.e-6,id+" 按重开工程复算平动摩擦力与转动摩擦力矩",
         QString("力 %1 N，力矩 %2 N·mm，径向载荷 %3 N ").arg(force).arg(torque).arg(load)+issue);
}
} // namespace MxMotionExt::Trial
