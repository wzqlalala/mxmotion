#pragma once
#include "mFoldSection.h"
#include <initializer_list>
#include <QStringList>
#include <QAbstractButton>
#include <QComboBox>
#include <QCursor>
#include <QJsonArray>
#include <QJsonObject>
#include <QPointer>
#include <QScrollArea>
#include <QScrollBar>
#include <QTimer>
#include <QToolButton>
#include <QToolTip>

namespace MotionCableRibbon {
inline QString relationHint(const QJsonObject& row)
{
    const auto branch=row.value("harnessBranch").toObject();
    const auto guides=row.value("harnessGuides").toArray().size();
    const auto contacts=row.value("cableContacts").toArray().size();
    QStringList lines;
    if (!branch.isEmpty()) lines << QString("支线 %1 端连接主线 #%2").arg(branch.value("end").toString()).arg(branch.value("mainId").toInt(-1));
    if (guides) lines << QString("导向夹 %1").arg(guides);
    if (contacts) lines << QString("接触关系 %1").arg(contacts);
    return lines.isEmpty()?QString():QString("\n")+lines.join("，");
}

inline QWidget* currentPanel()
{
    auto* host=MechCommon::panelHostRef();
    return host?host->mainWidget():nullptr;
}

inline void reveal(QWidget* panel,QWidget* target)
{
    if (!target) return;
    for (auto* p=target->parentWidget();p && p!=panel;p=p->parentWidget())
        if (auto* fold=qobject_cast<MechMainWindow::FoldSection*>(p))
            fold->setExpanded(true);
    // 折叠区展开后再滚动，切换面板时不抢回焦点。
    QTimer::singleShot(0,target,[owner=QPointer<QWidget>(panel),target] {
        if (!owner || currentPanel()!=owner.data() || !target->isVisible()) return;
        if (target->focusPolicy()!=Qt::NoFocus) target->setFocus(Qt::OtherFocusReason);
        MechMainWindow::FoldSection* fold=nullptr;
        for (auto* p=target->parentWidget();p;p=p->parentWidget()) {
            if (!fold) fold=qobject_cast<MechMainWindow::FoldSection*>(p);
            auto* area=qobject_cast<QScrollArea*>(p);
            if (!area || !area->widget()) continue;
            if (fold && fold->height()+8<=area->viewport()->height()) {
                const int top=fold->mapTo(area->widget(),QPoint()).y();
                area->verticalScrollBar()->setValue(qMax(0,top-4));
            } else {
                area->ensureWidgetVisible(target,4,48);
            }
            fold=nullptr;
        }
    });
}

inline void activate(QWidget* panel,const QString& command)
{
    auto* route=panel->findChild<MechMainWindow::FoldSection*>("mxCableRouteSection");
    if (!route) return;
    const bool manual=command=="drag" || command=="weight";
    const bool fit=command=="fit" || command=="tolerance";
    if (!manual && !fit && command!="optimize") {
        auto* target=panel->findChild<QWidget*>(command);
        if (!target) target=panel->findChild<QWidget*>("native_"+command);
        if (!target) target=panel->findChild<QWidget*>("mxCable_"+command);
        if (command=="waypoints_table") {
            if (!target) target=panel->findChild<QWidget*>("mxCable_waypoints");
            auto* mode=panel->findChild<QComboBox*>("native_routeMode");
            if (!mode) mode=panel->findChild<QComboBox*>("mxCable_routeMode");
            // 直线和拱形没有中间夹点。仅定位路径形式，不能自动改成经路径点。
            if (mode && mode->currentData().toString()!="Waypoints") target=mode;
        }
        if (!target) return;
        for (auto* p=target->parentWidget();p && p!=panel;p=p->parentWidget()) {
            if (qobject_cast<MechMainWindow::FoldSection*>(p) && p->isHidden()) {
                QToolTip::showText(QCursor::pos(),"请先应用或取消当前布线，再编辑线缆属性。");
                reveal(panel,route->findChild<QWidget*>("mxCableRouteCancel"));
                return;
            }
        }
        reveal(panel,target);
        return;
    }
    route->setExpanded(true);
    auto* button=route->findChild<QAbstractButton*>(manual?"mxCableDragRoute":"mxCableOptimizeRoute");
    if (!button) return;
    const auto run=[panel,button,command,route,manual,fit] {
        if (currentPanel()!=panel || !button->isVisible()) return;
        auto* task=route->findChild<QComboBox*>("mxCableRouteTask");
        auto* preview=route->findChild<QComboBox*>("mxCableRoutePreview");
        if (!task || !preview) return;
        if (!task->isEnabled() || !preview->isEnabled()) {
            QToolTip::showText(QCursor::pos(),"请等待当前计算完成，或按 Esc 停止。");
            return;
        }
        if (button->isEnabled()) button->click();
        if (manual) {
            if (command=="weight" && preview->currentIndex()==0) {
                const int index=preview->findData(-1);
                if (index>=0) preview->setCurrentIndex(index);
            }
            reveal(panel,command=="weight"?static_cast<QWidget*>(preview):route);
            return;
        }
        if (!task->isVisibleTo(route)) return;
        task->setCurrentIndex(fit?1:0);
        QWidget* target=task;
        if (fit) {
            auto* envelope=route->findChild<QAbstractButton*>("mxCableFitEnvelope");
            const bool tolerance=command=="tolerance";
            if (envelope && envelope->isVisibleTo(route) && envelope->isEnabled()) {
                if (tolerance) envelope->setChecked(true);
                target=envelope;
            } else {
                target=route->findChild<QWidget*>(tolerance?"mxCableFitLengthTol":"mxCableFitLength");
            }
        }
        reveal(panel,target);
    };
    if (button->isVisible()) run();
    else QTimer::singleShot(0,button,run);
}

enum class Action {
    Create,Pulley,Tension,Section,Cad,Clamp,Initial,Branch,Guide,Contact,
    Drag,Weight,Optimize,Fit,Tolerance,Solve,Inspection,Dynamics,Vibration,Cycles,Force,Span,Gap,PartGap,Arch,Sweep,Export,Path
};

inline bool studyOpen()
{
    auto* panel=currentPanel();
    auto* section=panel?panel->findChild<MechMainWindow::FoldSection*>("motionCableStudy"):nullptr;
    return section && !section->isHidden();
}

inline void study(Action action,int selected)
{
    auto* panel=currentPanel();
    if (!panel) return;
    auto* mode=panel->findChild<QComboBox*>("mxCableStudyMode");
    if (!mode) return;
    auto* source=panel->findChild<QComboBox*>("mxCableStudySource");
    // 导出以检查面板里明确选定的对象为准。
    if (source && selected>=0 && action!=Action::Export && action!=Action::Path) {
        const int index=source->findData(selected);
        if (index<0) {
            QToolTip::showText(QCursor::pos(),"当前结果不包含所选线缆，请核对方案并重新求解。");
            return;
        }
        source->setCurrentIndex(index);
    }
    if (action==Action::Export || action==Action::Path) {
        const bool optimizing=mode->currentData().toString()=="optimization";
        const auto name=action==Action::Path?"mxCableStudyPath":optimizing?"mxArchSave":"mxCableStudyExport";
        auto* write=panel->findChild<QAbstractButton*>(name);
        if (!write || (optimizing && action==Action::Path) || !write->isEnabled()) {
            QToolTip::showText(QCursor::pos(),"请先选择可导出的检查结果。");
            return;
        }
        write->click();
        return;
    }
    int index=0;
    switch (action) {
    case Action::Gap:index=1;break;
    case Action::PartGap:index=2;break;
    case Action::Span:index=3;break;
    case Action::Dynamics:index=4;break;
    case Action::Arch:index=mode->findData("optimization");break;
    case Action::Vibration:index=mode->findData("vibration");break;
    case Action::Cycles:index=mode->findData("cycles");break;
    default:break;
    }
    if (index<0) return;
    mode->setCurrentIndex(index);
    QWidget* target=mode;
    if (action==Action::Force) {
        auto* quantity=panel->findChild<QComboBox*>("mxCableStudyQuantity");
        const int force=quantity?quantity->findData("ClampForce"):-1;
        if (force<0) QToolTip::showText(QCursor::pos(),"所选线缆没有夹具受力通道，请核对夹持条件。");
        else {quantity->setCurrentIndex(force); target=quantity;}
    }
    reveal(panel,target);
}

inline void sweep(int selected)
{
    auto* panel=currentPanel();
    auto* scope=panel?panel->findChild<QComboBox*>("mxSweepSource"):nullptr;
    const int index=scope?scope->findText("柔性线缆"):-1;
    if (index<0) return;
    scope->setCurrentIndex(index);
    auto* source=panel->findChild<QComboBox*>("mxSweepCable");
    if (source && selected>=0 && source->findData(selected)>=0)
        source->setCurrentIndex(source->findData(selected));
    reveal(panel,scope);
}

struct Command {
    Action action;
    const char* id;
    const char* label;
    const char* icon;
    const char* tip;
    const char* editor=nullptr;
};

// 每列一个全高命令或两个上下排列的命令，使用宿主功能区的布局与图标尺寸。
template<class Group,class Add,class Invoke>
void populate(QObject* owner,Group group,Add add,Invoke invoke)
{
    using A=Action;
    auto section=[&](const char* title,std::initializer_list<Command> commands) {
        auto* g=group(title);
        if (!g) return;
        int column=0,row=0;
        for (const auto& command:commands) {
            const auto action=command.action;
            const bool large=action==A::Create || action==A::Branch || action==A::Drag || action==A::Solve;
            if (auto* button=add(g,command,row,column,large)) {
                button->setProperty("mxActionId",QString::fromLatin1(command.id));
                button->setToolTip(command.tip);
                button->setAccessibleName(command.label);
                QObject::connect(button,&QToolButton::clicked,owner,[invoke,button,command] {invoke(button,command);});
            }
            if (large || row) {++column;row=0;} else row=1;
        }
        g->updateLayout();
    };
    section("线缆与拉索",{
        {A::Create,"mxRouteCreateAction","柔性线缆","Motion/conn_flexible_cable.svg","定义安装路径、截面、材料与夹具。"},
        {A::Pulley,"mxRoutePulleyAction","滑轮拉索","Motion/conn_pulley_cable.svg","设置滑轮包绕、摩擦及卷筒收放。"},
        {A::Tension,"mxRouteTensionAction","只拉绳索","Motion/conn_tension_cable.svg","设置自由长度或预张力，松弛时不传递压力。"}});
    section("安装",{
        {A::Section,"mxRouteSectionAction","截面材料","Motion/conn_beam.svg","设置截面形状、方向和材料参数。","sectionMode"},
        {A::Cad,"mxRouteCadAction","CAD 提取","Motion/joint_pointOnCurve.svg","从 CAD 边线提取安装路径，预览后应用。","pickEdge"},
        {A::Clamp,"mxRouteClampAction","路径夹具","Motion/joint_fixed.svg","选择经路径点，在路径点表中设置夹持约束和安装体。","waypoints_table"},
        {A::Initial,"mxRouteInitialAction","初始状态","Motion/conn_spring_axial.svg","设置动力学初态、无应力原长及阻尼。","dynamicStart"}});
    section("线束",{
        {A::Branch,"mxRouteBranchAction","线束分支","Motion/coupling_cable.svg","为当前支线选择主线、连接端及节点。","mxCableBranch"},
        {A::Guide,"mxRouteGuideAction","导向夹","Motion/joint_prismatic.svg","设置线缆节点的导向方式和支承。","mxCableGuide"},
        {A::Contact,"mxRouteContactAction","线间接触","Motion/load_contact.svg","设置线间接触或自接触及接触参数。","mxCableInterContact"}});
    section("布线设计",{
        {A::Drag,"mxRouteDragAction","交互布线","Motion/cable_drag.svg","在视口中拖动端点和路径点。","drag"},
        {A::Weight,"mxRouteWeightAction","自重预览","Motion/load_gravity.svg","预览固定夹具下的自重平衡。默认采用标准自重，可切换为工程重力。","weight"},
        {A::Optimize,"mxRouteOptimizeAction","绕障优化","Motion/cable_optimize.svg","选择避让零件，按最小半径和净距要求计算路径。","optimize"},
        {A::Fit,"mxRouteFitAction","原长夹点","Motion/joint_pointLine.svg","选择可移动夹点，调整名义原长和夹持位置。","fit"},
        {A::Tolerance,"mxRouteToleranceAction","公差包络","Motion/joint_parallel.svg","输入原长及夹点位置公差，计算方案后查看偏差样本的空间包络。","tolerance"}});
    section("分析",{
        {A::Solve,"mxRouteSolveAction","立即求解","Motion/solve.png","求解当前运动方案。"},
        {A::Inspection,"mxRouteCableInspection","线缆检查","Motion/cable_limit.svg","检查弯曲与载荷，定位极值并比较基准。"},
        {A::Dynamics,"mxRouteCableDynamics","动态校核","post/animation.png","回放弯曲利用率、曲率与力矩，定位首次超限。"},
        {A::Vibration,"mxRouteVibration","振动响应","Motion/post_fft_spectrum.svg","选择线缆测点、方向和参考端，查看有效值、峰峰值和指定频率的幅值。"},
        {A::Cycles,"mxRouteCycles","应变与疲劳","post/svg/moxingyanse.svg","按固定材料位置读取正应力、正应变与循环。可用适用的寿命曲线估算损伤。"},
        {A::Force,"mxRouteClampForce","夹具受力","Motion/load_vector_force.svg","查看各夹具合力和全局分量时程。"},
        {A::Span,"mxRouteSpan","夹具余量","Motion/conn_tension_cable.svg","按夹具区段查看全行程的长度余量。"},
        {A::Gap,"mxRouteGap","运动净距","Motion/joint_curveOnCurve.svg","检查两线之间或自身非相邻线段的运动净距。"},
        {A::PartGap,"mxRoutePartGap","零件净距","Motion/joint_pointOnSurface.svg","检查线缆与指定零件表面的运动净距。"}});
    section("优化与输出",{
        {A::Arch,"mxRouteArch","余量优化","Motion/cable_optimize.svg","比较全行程候选路径的余量、弯曲和净距。"},
        {A::Sweep,"mxRouteSweep","运动包络","geometry/扫掠_大@3x.png","根据已求解的线缆轨迹和截面生成运动包络。"},
        {A::Export,"mxRouteExport","导出结果","Motion/io_excel_csv.svg","导出当前检查结果。动态校核模式导出各帧分段数据。"},
        {A::Path,"mxRoutePathExport","导出中心线","Motion/joint_pointOnCurve.svg","导出线缆各帧的节点、累计折线长和世界坐标。"}});
}
} // namespace MotionCableRibbon
