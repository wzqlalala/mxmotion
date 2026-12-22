#pragma once
#pragma execution_character_set("utf-8")
#include "mFoldSection.h"
#include <QApplication>
#include <QDir>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QMouseEvent>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QTableWidget>
#include <QPointer>
#include <cmath>

namespace MxMotionExt {
// 同一 STEP 装配，验证反向、放弃、重新采样、撤销以及原安装条件。
// 测试通过拾取控制器传入从当前几何引擎解析出的实体边，独立于原型拓扑序号。
template<class Root,class Wait,class Test,class Image,class Read,class Open,class Close,class History,class Pick,class Active>
bool verifyCableEdge(Root currentPanel,const QString& prefix,const QDir& out,Wait wait,Test test,Image shot,
                     Read read,Open open,Close close,History history,Pick pick,Active active) {
    const auto old=read(0);
    close();wait(90);open();wait(300);
    auto* root=currentPanel();
    if (!root || old.value("waypoints").toArray().size()!=1) {test(false,"边线装配试件","请加载带中夹的试件。");return false;}
    QPointer<QWidget> area;
    QPointer<MechMainWindow::FoldSection> route;
    for (auto* panel:root->template findChildren<QWidget*>(prefix+"edgePreview")) {
        for (auto* w=panel->parentWidget();w;w=w->parentWidget()) {
            if (auto* group=dynamic_cast<MechMainWindow::FoldSection*>(w)) {
                if (group->isVisible()) {area=panel;route=group;route->setExpanded(true);}
                break;
            }
        }
    }
    const auto reveal=[&] {
        wait(90);
        if (!area) return;
        for (auto* p=area->parentWidget();p;p=p->parentWidget())
            if (auto* scroll=qobject_cast<QScrollArea*>(p)) {scroll->ensureWidgetVisible(area,2,4);break;}
        wait(80);
    };
    reveal();
    if (!area || !area->isVisible()) {shot("edge-hidden");test(false,"布线路径","未找到取线入口。");return false;}
    auto get=[&](QString name){return area->findChild<QPushButton*>(prefix+name);};
    auto* entry=area->findChild<QWidget*>(prefix+"pickEdge");
    auto* reverse=get("reverseEdge");auto* cancel=get("discardEdge");auto* apply=get("replaceEdge");
    auto* count=area->findChild<QSpinBox*>(prefix+"edgeCount");
    auto* summary=area->findChild<QLabel*>(prefix+"edgeInfo");
    if (!entry || !reverse || !cancel || !apply || !count || !summary) {test(false,"取线控件","缺少控件。");return false;}
    auto tap=[&](QWidget* w) {
        if (!w || !w->isVisible() || !w->isEnabled()) return false;
        const auto pos=w->rect().center();
        for (auto type:{QEvent::MouseButtonPress,QEvent::MouseButtonRelease}) {
            QMouseEvent m(type,pos,w->mapToGlobal(pos),Qt::LeftButton,type==QEvent::MouseButtonPress?Qt::LeftButton:Qt::NoButton,Qt::NoModifier);
            QApplication::sendEvent(w,&m);
        }
        wait(65);return true;
    };
    auto escape=[&] {
        for (auto type:{QEvent::ShortcutOverride,QEvent::KeyPress,QEvent::KeyRelease}) {
            QKeyEvent key(type,Qt::Key_Escape,Qt::NoModifier);
            QApplication::sendEvent(entry,&key);
        }
        wait(110);
    };
    auto select=[&](const QString& feature) {
        reveal();
        const bool started=tap(entry) && active(entry);
        const bool passed=started && pick(entry,feature);
        reveal();
        const bool ok=passed && !active(entry) && area && summary->isVisible() && read(0)==old;
        test(ok,"边线 "+feature+" 仅预览",QString("启动 %1 拾取 %2  %3").arg(started).arg(passed).arg(area?summary->text():"面板关闭"));
        return ok;
    };
    shot("edge-before");
    const bool armed=tap(entry) && active(entry);
    escape();
    const bool exited=area && !active(entry) && !apply->isVisible() && read(0)==old;
    test(armed && exited,"Esc 退出拾取",QString("启动 %1 退出 %2").arg(armed).arg(exited));
    if (!area || !exited) return false;
    if (!select("closed")) {shot("edge-no-closed");return false;}
    test(!apply->isEnabled() && (summary->text().contains("开口边") || summary->text().contains("首尾重合")),"拒绝闭边",summary->text());
    shot("edge-closed");
    tap(cancel);
    if (!select("line")) {shot("edge-no-line");return false;}
    const auto first=summary->text();
    const bool lineOK=apply->isEnabled() && count->value()==6 && first.contains("12, 34, 56") &&
        first.contains("12, 134, 56") && first.contains("1 个中夹");
    test(lineOK,"旋转平移后的直边",first);
    shot("edge-line");
    tap(reverse);
    test(first!=summary->text() && read(0)==old,"反向仅交换预览",summary->text());
    escape();
    bool safe=area && !active(entry) && !apply->isVisible() && read(0)==old;
    test(safe,"Esc 保留旧中夹",{});
    if (!safe || !select("arc")) return false;
    route->setExpanded(false);wait(110);route->setExpanded(true);reveal();
    safe=area && !apply->isVisible() && read(0)==old;
    test(safe,"收起路径清除候选",{});
    if (!safe || !select("arc")) return false;
    tap(cancel);
    test(!apply->isVisible() && read(0)==old,"取消保留原路径",{});
    if (!select("mouse")) {shot("edge-missed");return false;}
    const auto text=summary->text();
    test(text.contains("12, 34, 96") && text.contains("-28, 34, 56"),"视口单击圆弧",text);
    shot("edge-click");tap(cancel);
    if (!select("arc")) return false;
    count->setValue(9);reveal();
    if (!summary->text().startsWith("I  (12, 34, 96)")) tap(reverse);
    reveal();
    shot("edge-arc");area->grab().save(out.filePath("edge-arc-panel.png"));
    bool fits=area->isVisible() && area->width()>0;
    for (auto* b:{reverse,cancel,apply})
        fits&=b->isVisible() && b->fontMetrics().horizontalAdvance(b->text())+6<=b->width() &&
            area->rect().contains(b->mapTo(area,b->rect().center()));
    test(fits,"取线栏边界",QString("%1 × %2").arg(area->width()).arg(area->height()));
    test(count->value()==9 && apply->isEnabled() && read(0)==old,"重新布点不写回",summary->text());
    if (!tap(apply)) return false;
    wait(150);
    const auto actual=read(0);
    auto points=actual.value("waypoints").toArray();
    bool ok=points.size()==7 && actual.value("routeMode")=="Waypoints";
    double error=0.;
    for (int i=0;i<=8 && ok;++i) {
        const double theta=1.57079632679489662*i/8.;
        QJsonObject p;
        if (i==0 || i==8) p=actual.value(i==0?"localI":"localJ").toObject();
        else {
            const auto station=points[i-1].toObject();
            p=station.value("point").toObject();
            ok=station.value("clampMode")=="Free" && station.value("bodyId").toInt(1)==-1;
        }
        const double x=p.value("x").toDouble(999.)-12.+40.*std::sin(theta);
        const double y=p.value("y").toDouble(999.)-34.;
        const double z=p.value("z").toDouble(999.)-56.-40.*std::cos(theta);
        error=std::max(error,std::hypot(x,y,z));
    }
    auto metadata=[](QJsonObject obj) {
        for (const char* k:{"routeMode","localI","localJ","waypoints"}) obj.remove(k);
        return obj;
    };
    test(ok && error<1.e-6,"R40 圆弧九点和七个自由中间点",QString("最大误差 %1 mm").arg(error,0,'g',13));
    test(metadata(old)==metadata(actual),"保留两端安装、连接方式和截面",{});
    shot("edge-applied");
    close();wait(100);open();wait(240);
    test(actual==read(0) && old!=actual,"重开保留新路径",{});
    close();wait(100);
    const bool back=history(false);wait(140);
    test(back && old==read(0),"一次撤销还原中夹和全部原坐标",{});
    const bool forward=history(true);wait(140);
    test(forward && actual==read(0),"重做路径替换",{});
    return true;
}
} // namespace MxMotionExt
