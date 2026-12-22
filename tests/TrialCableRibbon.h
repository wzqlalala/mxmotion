#pragma once
#pragma execution_character_set("utf-8")
#include "TrialCableDynamics.h"
#include <QApplication>
#include <QComboBox>
#include <QJsonObject>
#include <QMenu>
#include <QMouseEvent>
#include <QPointer>
#include <QSet>
#include <QTreeView>
#include <QToolTip>

namespace MxMotionExt::TrialHarness {

// 两版均在练习 31 的全新工作区运行。滚动后按实际命中位置投递鼠标事件。
template<class Wait,class Test,class Shot,class Read,class Close,class Result,class Page>
bool ribbon31(QWidget* host,const QString& prefix,Wait wait,Test test,Shot shot,Read read,Close close,Result result,Page page)
{
    bool passed=true;
    auto check=[&](bool ok,const QString& name,const QString& detail=QString()) {
        test(ok,"31 功能区 "+name,detail);
        passed=passed && ok;
        return ok;
    };
    const auto find=[&](const QString& key)->QWidget* {
        for (auto* w:host->findChildren<QWidget*>())
            if (w->isVisible() && (w->objectName()==key || w->property("mxActionId").toString()==key)) return w;
        return nullptr;
    };
    const auto combo=[&](const QString& key){return qobject_cast<QComboBox*>(find(key));};
    const auto hit=[&](QWidget* w) {
        if (!w || !w->isVisible() || !w->isEnabled() || w->rect().isEmpty()) return false;
        const auto center=w->rect().center();
        const auto p=host->mapFromGlobal(w->mapToGlobal(center));
        auto* child=host->childAt(p);
        return host->rect().contains(p) && w->visibleRegion().contains(center) &&
               child && (child==w || w->isAncestorOf(child));
    };
    const auto reach=[&](QWidget* w) {
        if (!w) return false;
        for (auto* p=w->parentWidget();p;p=p->parentWidget())
            if (auto* area=qobject_cast<QScrollArea*>(p)) area->ensureWidgetVisible(w,24,8);
        wait(55);
        return hit(w);
    };
    const auto tap=[&](QWidget* widget,QPoint pt) {
        QPointer<QWidget> target(widget);
        for (auto type:{QEvent::MouseButtonPress,QEvent::MouseButtonRelease}) {
            if (!target) return false;
            const auto global=target->mapToGlobal(pt);
            QMouseEvent ev(type,pt,target->window()->mapFromGlobal(global),global,Qt::LeftButton,
                           type==QEvent::MouseButtonPress?Qt::LeftButton:Qt::NoButton,Qt::NoModifier);
            QApplication::sendEvent(target,&ev);
            wait(type==QEvent::MouseButtonPress?30:180);
        }
        return true;
    };
    auto click=[&](QString id) {
        if (id.startsWith("mxRoute") && !find(id)) {page();wait(100);}
        auto* b=qobject_cast<QAbstractButton*>(find(id));
        if (!reach(b) || !tap(b,b->rect().center())) return check(false,id+" 未命中");
        if (auto* menu=qobject_cast<QMenu*>(QApplication::activePopupWidget())) {
            for (auto* a:menu->actions()) if (a->data().isValid() && a->data().toInt()==0)
                return tap(menu,menu->actionGeometry(a).center());
            menu->close();
            return check(false,id+" 缺少目标线缆 #0");
        }
        return true;
    };

    const QStringList ids={"CreateAction","PulleyAction","TensionAction","SectionAction","CadAction","ClampAction","InitialAction",
        "BranchAction","GuideAction","ContactAction","DragAction","WeightAction","OptimizeAction","FitAction","ToleranceAction",
        "SolveAction","CableInspection","CableDynamics","Vibration","Cycles","ClampForce","Span","Gap","PartGap","Arch","Sweep","Export","PathExport"};
    page();wait(220);
    shot("31-ribbon-start");
    QSet<QWidget*> buttons;
    for (const auto& id:ids) {
        auto* b=qobject_cast<QToolButton*>(find("mxRoute"+id));
        const bool accessible=reach(b);
        if (b) buttons.insert(b);
        const bool big=b && b->toolButtonStyle()==Qt::ToolButtonTextUnderIcon;
        const int text=b?b->fontMetrics().horizontalAdvance(b->text()):0;
        const int icon=b?b->iconSize().width():0;
        check(accessible && !b->icon().isNull() && !b->toolTip().isEmpty() &&
              b->width()>=(big?qMax(icon,text):icon+text) &&
              b->height()>=(big?icon+b->fontMetrics().height():qMax(icon,b->fontMetrics().height())),
              id+" 图文和点击区",b?QString("%1×%2  图标 %3  文字 %4").arg(b->width()).arg(b->height()).arg(icon).arg(text):QString("缺少按钮"));
    }
    check(buttons.size()==28,"28 项独立入口",QString::number(buttons.size()));
    shot("31-ribbon-end");
    if (!check(!result(),"初始无求解结果")) return false;
    // 仅在无结果时点击导出，避免平台原生保存框阻塞无人值守的回归进程。
    for (const auto& id:{"mxRouteCableInspection","mxRouteExport","mxRoutePathExport"}) {
        const bool clicked=click(id);
        check(clicked && !find("mxCableStudyMode") && !result() && QToolTip::text().contains("求解"),QString(id)+" 求解前提示",QToolTip::text());
        QToolTip::hideText();wait(330);
    }
    const auto first=read(0),second=read(1);
    bool selected=false;
    for (auto* tree:host->findChildren<QTreeView*>()) {
        if (!tree->isVisible() || !tree->model()) continue;
        const auto start=tree->model()->index(0,0,tree->rootIndex());
        const auto matches=tree->model()->match(start,Qt::DisplayRole,first.value("name").toString(),-1,Qt::MatchExactly|Qt::MatchRecursive);
        for (const auto& item:matches) {
            auto parent=item.parent();
            if (!parent.data().toString().contains("柔性线缆") || tree->model()->rowCount(parent)!=2) continue;
            tree->expand(parent);tree->scrollTo(item);wait(120);
            const auto box=tree->visualRect(item).intersected(tree->viewport()->rect());
            if (!box.isValid()) continue;
            QPersistentModelIndex stable(item);
            // 主版树委托只在图标与文本上响应选中。宽行正中可能已经落在名称右边的空白处。
            const int offset=qBound(0,box.height()+tree->fontMetrics().horizontalAdvance(item.data().toString())/2,box.width()-1);
            const QPoint label(box.left()+offset,box.center().y());
            selected=tree->indexAt(label)==item && tap(tree->viewport(),label) &&
                     stable.isValid() && tree->selectionModel()->isSelected(stable);
            if (selected) break;
        }
        if (selected) break;
    }
    check(selected && !first.isEmpty() && !second.isEmpty(),"独立柔性线缆组及两条线的选取",first.value("name").toString());
    shot("31-ribbon-tree");
    const auto editor=[&](QString action,QString field,bool requireCombo) {
        const bool clicked=click("mxRoute"+action+"Action");
        auto* w=find(field);
        check(clicked && hit(w) && (!requireCombo || qobject_cast<QComboBox*>(w)),action+" 属性定位",field);
        shot("31-ribbon-"+action);
    };
    editor("Section",prefix+"sectionMode",true);
    editor("Cad",prefix+"pickEdge",false);
    const auto clamp=first.value("routeMode").toString()=="Waypoints" ?
        (prefix=="native_"?QString("waypoints_table"):QString("waypoints")):QString("routeMode");
    editor("Clamp",prefix+clamp,clamp=="routeMode");
    editor("Initial",prefix+"dynamicStart",true);
    editor("Branch","mxCableBranch",true);
    editor("Guide","mxCableGuide",true);
    editor("Contact","mxCableInterContact",true);
    check(click("mxRouteDragAction") && find("mxCableRoutePoint"),"交互布线");
    check(click("mxRouteWeightAction") && combo("mxCableRoutePreview") && combo("mxCableRoutePreview")->currentIndex()>0,"自重预览");
    shot("31-ribbon-weight");
    check(click("mxRouteOptimizeAction") && combo("mxCableRouteTask") && combo("mxCableRouteTask")->currentIndex()==0,"绕障优化");
    check(click("mxRouteFitAction") && combo("mxCableRouteTask") && combo("mxCableRouteTask")->currentIndex()==1 && hit(find("mxCableFitLength")),"原长与夹点");
    check(click("mxRouteToleranceAction") && hit(find("mxCableFitLengthTol")),"原长公差");
    shot("31-ribbon-tolerance");
    check(click("mxCableRouteCancel") && !find("mxCableRouteCancel") && read(0)==first && read(1)==second,"取消布线保留两条原线");
    close();wait(220);page();wait(120);
    if (!click("mxRouteSolveAction")) return false;
    QElapsedTimer clock;clock.start();
    while (!result() && clock.elapsed()<120000) wait(200);
    wait(470);
    QString reason;
    if (!check(result() && verify(*result(),false,reason),"求解并核对两条线的 651 帧",reason)) return false;
    const auto study=[&](QString id,int index) {
        const bool clicked=click("mxRoute"+id);
        auto* mode=combo("mxCableStudyMode");
        auto* source=combo("mxCableStudySource");
        check(clicked && mode && mode->currentIndex()==index && source && source->count()==2,
              id+" 检查模式",mode?mode->currentText():QString("未打开检查面板"));
    };
    study("CableInspection",0);
    check(find("mxCableStudyExport") && find("mxCableStudyPath"),"检查结果及中心线导出入口");
    study("CableDynamics",4);
    shot("31-ribbon-dynamics");
    study("Vibration",6);
    check(find("mxWireDirection") && find("mxWireStation") && find("mxWireFrequency"),"振动响应测点及频率");
    shot("31-ribbon-vibration");
    study("Cycles",7);
    check(find("mxWireCurve") && find("mxWireSpectrum") && find("mxWireSelection"),"应变与循环材料点");
    shot("31-ribbon-cycles");
    study("ClampForce",0);
    auto* force=combo("mxCableStudyQuantity");
    check(force && force->currentData().toString()=="ClampForce","夹具受力通道");
    shot("31-ribbon-clamp");
    study("Span",3);
    study("Gap",1);
    study("PartGap",2);
    study("Arch",5);
    shot("31-ribbon-arch");
    const bool sweep=click("mxRouteSweep");
    auto* scope=combo("mxSweepSource");
    check(sweep && scope && scope->currentText()=="柔性线缆" && combo("mxSweepCable"),"线缆运动包络",scope?scope->currentText():QString());
    shot("31-ribbon-sweep");
    close();
    return passed;
}
} // namespace MxMotionExt::TrialHarness
