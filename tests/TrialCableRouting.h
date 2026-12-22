#pragma once
#pragma execution_character_set("utf-8")
#include "MotionWorkbench/MotionCableWeightPreview.h"
#include "MotionWorkbench/MotionCableFitStudy.h"
#include <QFileInfo>
#include <QDir>
#include <QApplication>
#include <QAbstractButton>
#include <QCheckBox>
#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QElapsedTimer>
#include <QSaveFile>
#include <QTextStream>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QJsonArray>
#include <QJsonObject>
#include <QPointer>
#include <QScrollArea>
#include <QVector3D>
#include <cmath>
#include "TrialCableStart.h"

namespace MxMotionExt {
template<class Wait,class Test,class Image,class Close>
bool verifyFreshCableRouting(QWidget* surface,Wait wait,Test test,Image shot,Close close) {
    const auto widget=[](const QString& name)->QWidget* {
        for (auto* w:QApplication::allWidgets())
            if (w->isVisible() && (w->objectName()==name || w->property("mxActionId").toString()==name)) return w;
        return nullptr;
    };
    auto* launch=qobject_cast<QAbstractButton*>(widget("mxRouteDragAction"));
    if (!launch || !launch->isEnabled()) {test(false,"空白工作区布线入口","未找到按钮");return false;}
    launch->click();wait(280);
    shot("blank-01");
    auto* via=qobject_cast<QComboBox*>(widget("mxCableRoutePoint"));
    auto* scope=qobject_cast<QComboBox*>(widget("mxCableRouteScope"));
    auto* insert=qobject_cast<QAbstractButton*>(widget("mxCableRouteInsert"));
    const bool ok=surface && via && via->count()>=2 && scope && scope->currentIndex()==2 && insert;
    test(ok,"空白工程直接创建线缆并进入交互布线",scope?scope->currentText():QString());
    if (!ok) return false;
    const int count=via->count();
    insert->click();wait(180);
    auto* h=qobject_cast<QLineEdit*>(widget("mxCableRouteZ"));
    if (!h) return false;
    h->setFocus();h->setText("20");h->editingFinished();
    wait(100);shot("blank-02");
    const bool preview=via->count()==count+1 && widget("mxCableRouteApply") && widget("mxCableRouteApply")->isEnabled();
    test(preview,"空白工程插点与坐标编辑",h->text());
    close();wait(160);
    test(!widget("mxCableRouteApply"),"关闭编辑器退出布线模式",{});
    return preview;
}

// 单端引线独立检查实际装配、视口选择和工程重力。安装板顶面位于全局 Z=0。
template<class Project,class Wait,class Test,class Image,class Read,class Close,class Fit>
bool verifyWeightLead(QWidget* surface,Project project,Wait wait,Test test,Image shot,Read read,
                      Close close,Fit fit,const QDir& out) {
    const auto original=read(1);
    auto find=[](const QString& key)->QWidget* {
        for (auto* w:QApplication::allWidgets()) if (w->isVisible() &&
            (w->objectName()=="mxCableRoute"+key || w->property("mxActionId").toString()==key)) return w;
        return nullptr;
    };
    auto click=[&](const QString& key) {
        auto* b=qobject_cast<QAbstractButton*>(find(key));
        if (!b || !b->isEnabled()) return false;
        for (auto* w=b->parentWidget();w;w=w->parentWidget())
            if (auto* s=qobject_cast<QScrollArea*>(w)) s->ensureWidgetVisible(b);
        b->click();wait(160);return true;
    };
    auto number=[&](const QString& key) {
        auto* w=find(key);
        return w && w->property("mm").isValid()?w->property("mm").toDouble():-1.e5;
    };
    auto text=[&](const QString& key) {
        auto* label=qobject_cast<QLabel*>(find(key));
        return label?label->text():QString();
    };
    auto settled=[&] {
        QElapsedTimer timer;timer.start();
        while (timer.elapsed()<5000 && (!find("Export") || !find("Export")->isEnabled())) wait(40);
        return find("Export") && find("Export")->isEnabled();
    };
    auto detail=[&] {
        return QString("%1，%2，%3，%4  安装净距 %5 mm，受载净距 %6 mm  %7")
            .arg(text("Gravity"),text("Displacement"),text("Reaction"),text("PartName"))
            .arg(number("BeforeClearance"),0,'g',10).arg(number("AfterClearance"),0,'g',10).arg(text("Status"));
    };
    if (!surface || original.value("endConditionJ")!="Free" || !click("mxRouteDragAction")) {
        test(false,"单端引线布线入口",{});return false;
    }
    fit();wait(250);
    auto* preview=qobject_cast<QComboBox*>(find("Preview"));
    auto* scope=qobject_cast<QComboBox*>(find("Scope"));
    if (!preview || !scope || preview->count()!=3) {test(false,"单端引线工况",{});return false;}
    shot("lead-installed");
    preview->setCurrentIndex(2);
    const bool ok=settled();
    auto* weights=dynamic_cast<CableRouting::WeightReadout*>(find("Weight"));
    const bool deflected=ok && weights && std::abs(number("Displacement")-8.18036)<.001 &&
        std::abs(weights->state().supportN-.039420)<1.e-6 && read(1)==original;
    test(deflected,"自由端下垂与单固夹承重",detail());
    if (!deflected) return false;
    wait(100);
    shot("lead-loaded");
    QString issue;
    test(weights->save(out.filePath("lead-weight.csv"),issue),"单端引线静平衡导出",issue+detail());
    scope->setCurrentIndex(1);
    wait(150);
    QPoint board;
    if (project({33.f,-19.f,0.f},board)) {
        for (auto type:{QEvent::MouseMove,QEvent::MouseButtonPress,QEvent::MouseButtonRelease}) {
            QMouseEvent event(type,board,surface->mapToGlobal(board),type==QEvent::MouseMove?Qt::NoButton:Qt::LeftButton,
                 type==QEvent::MouseButtonPress?Qt::LeftButton:Qt::NoButton,Qt::NoModifier);
            QApplication::sendEvent(surface,&event);wait(type==QEvent::MouseButtonPress?40:170);
        }
    }
    click("PickDone");
    const bool plate=settled();
    test(plate && text("PartName").contains("安装板") && std::abs(number("BeforeClearance")-23.)<.011 &&
         std::abs(number("AfterClearance")-14.82)<.011 && read(1)==original,
         "安装板实面净距与自由端位置一致",detail());
    shot("lead-clearance");
    auto* gap=qobject_cast<QLineEdit*>(find("Gap"));
    if (!gap) return false;
    gap->setFocus();gap->selectAll();
    for (const QChar ch:QString("16")) {
        QKeyEvent ev(QEvent::KeyPress,ch.unicode(),Qt::NoModifier,QString(ch));QApplication::sendEvent(gap,&ev);
    }
    QKeyEvent enter(QEvent::KeyPress,Qt::Key_Return,Qt::NoModifier);QApplication::sendEvent(gap,&enter);
    wait(90);surface->setFocus();wait(90);
    const bool failed=settled() && text("Status").contains("静平衡后") && text("Status").contains("净距") &&
        !find("Apply")->isEnabled() && read(1)==original;
    test(failed,"净距要求 16 mm 时仅受载形状不通过",detail());
    shot("lead-limit");
    if (!click("Cancel")) return false;
    close();wait(100);
    test(read(1)==original,"退出复原安装姿态，不写入平衡结果",{});
    return true;
}

template<class Wait,class Test,class Image,class Read,class Close,class Save,class Camera>
bool verifyFitInstallation(Wait wait,Test test,Image shot,Read read,Close close,Save save,Camera fit,const QDir& out) {
    const auto original=read(1);
    auto find=[](const QString& name)->QWidget* {
        for (auto* w:QApplication::allWidgets()) if (w->isVisible() &&
            (w->objectName()=="mxCable"+name || w->property("mxActionId").toString()==name)) return w;
        return nullptr;
    };
    auto show=[&](QWidget* w) {
        for (auto* p=w?w->parentWidget():nullptr;p;p=p->parentWidget())
            if (auto* s=qobject_cast<QScrollArea*>(p)) s->ensureWidgetVisible(w,4,8);
        wait(40);
    };
    auto click=[&](const QString& name,int duration=120) {
        QPointer<QAbstractButton> w=qobject_cast<QAbstractButton*>(find(name));
        if (!w || !w->isEnabled()) return false;
        show(w);
        if (!w || !w->isEnabled() || w->width()<12 || w->height()<10) return false;
        const auto pt=qobject_cast<QCheckBox*>(w.data())?QPoint(8,w->height()/2):w->rect().center();
        for (auto type:{QEvent::MouseButtonPress,QEvent::MouseButtonRelease}) {
            if (!w) return false;
            QMouseEvent e(type,pt,w->mapToGlobal(pt),Qt::LeftButton,
                type==QEvent::MouseButtonPress?Qt::LeftButton:Qt::NoButton,Qt::NoModifier);
            QApplication::sendEvent(w,&e);
        }
        if (duration) wait(duration);
        return true;
    };
    auto choose=[&](const QString& name,int index) {
        auto* w=qobject_cast<QComboBox*>(find(name));
        if (!w || !w->isEnabled() || w->count()<=index || index<0) return false;
        show(w);w->setCurrentIndex(index);wait(80);return true;
    };
    auto combo=[&](const QString& name) {return qobject_cast<QComboBox*>(find(name));};
    auto number=[&](const QString& name,const char* unit="mm") {
        auto* w=find(name);
        return w && w->property(unit).isValid()?w->property(unit).toDouble():-1.e8;
    };
    auto set=[&](const QString& name,const QString& value) {
        auto* w=qobject_cast<QLineEdit*>(find(name));
        if (!w || !w->isEnabled()) return false;
        show(w);w->setFocus();w->selectAll();w->insert(value);wait(60);return true;
    };
    auto enabled=[&](const QString& name) {auto* w=find(name);return w && w->isEnabled();};
    auto text=[&](const QString& name) {
        auto* w=find(name);
        auto* label=qobject_cast<QLabel*>(w);
        return label?label->text():w?w->accessibleDescription():QString();
    };
    auto detail=[&]() {
        return (text("RouteStatus")+" "+text("FitSummary")+" "+text("FitInfo")).simplified();
    };
    auto panel=[&]()->CableRouting::FitPanel* {
        auto* f=find("RouteSection");
        if (f) for (auto* w:f->findChildren<QObject*>())
            if (auto* obj=dynamic_cast<CableRouting::FitPanel*>(w)) return obj;
        return nullptr;
    };
    auto done=[&] {
        QElapsedTimer timer;timer.start();
        while (timer.elapsed()<120000 && panel() && panel()->busy()) wait(80);
        wait(120);
        return panel() && panel()->complete() && enabled("FitExport");
    };
    auto open=[&] {
        if (!click("mxRouteOptimizeAction",220) || !choose("RouteTask",1)) return false;
        fit();wait(150);
        return panel() && combo("FitMount") && combo("FitMount")->count()==2 &&
            combo("RoutePreview") && combo("RoutePreview")->currentIndex()==2 &&
            !find("FitPosition") && !find("RouteCompute");
    };
    auto spaceDetail=[&]() {
        return (text("FitVolume")+" "+detail()).simplified();
    };
    auto envelopeShown=[&]() {
        return panel() && panel()->envelopeReady() && find("FitVolume") && !find("FitSample") &&
            !find("FitInfo") && !find("RouteNearest") && enabled("FitExport") &&
            number("FitVolume","faces")>100. && number("FitVolume","cellMm")>0.;
    };
    auto saveSpace=[&](const QString& base,bool stl) {
        QString err;
        if (!envelopeShown()) return false;
        const auto path=out.filePath(base);
        const bool saved=panel()->saveEnvelope(path+".csv",err) &&
                         (!stl || panel()->saveEnvelope(path+".stl",err));
        if (!saved) test(false,"保存公差包络",err);
        return saved;
    };
    const bool opened=open();
    test(opened,"原长与夹点入口，单固夹且排除自由端",detail());
    if (!opened) {shot("fit-no-entry");return false;}
    if (!click("FitRun") || !done()) return false;
    const bool single=combo("FitDesign") && combo("FitDesign")->count()==1 && combo("FitSample") &&
        combo("FitSample")->count()==1 && !enabled("RouteApply") && read(1)==original;
    test(single,"范围与公差均为空时只算标称一次",detail());
    if (!click("FitEnvelope",0) || !done() || !envelopeShown()) {
        shot("space-single-error");test(false,"单样本包络",spaceDetail());return false;
    }
    const double nominal=number("FitVolume","nominalMm3");
    test(nominal>2600. && nominal<3000. && number("FitVolume","volumeMm3")==nominal &&
        saveSpace("space-single",false) && !enabled("RouteApply") && read(1)==original,
        "只有标称时两项体积相同",spaceDetail());
    if (!choose("RoutePreview",1)) return false;
    test(!enabled("FitExport") && !find("FitSample") && enabled("FitRun") && read(1)==original,
         "切换重力使旧结果失效",detail());
    if (!choose("RouteTask",0) || !enabled("RouteCompute") || find("FitRun") || !click("RouteCancel")) return false;
    close();wait(110);
    test(read(1)==original,"从原长与夹点退回路径优化再取消不改工程",{});
    if (!open()) return false;
    const double rest=number("FitRest");
    if (!(rest>200.) || !set("FitLengthTol","3 N")) return false;
    test(!enabled("FitRun") && text("RouteStatus").contains("长度"),"拒绝将力作为原长公差",detail());
    if (!set("FitLengthTol","-1 mm")) return false;
    test(!enabled("FitRun"),"拒绝负公差",detail());
    if (!set("FitLengthTol","0.0005 m") || !choose("FitMount",1) || !set("FitPositionTol","0.05 mm")) return false;
    if (!set("FitForce","0.2 mm")) return false;
    test(!enabled("FitRun") && text("RouteStatus").contains("力"),"夹具力上限量纲",detail());
    if (!set("FitForce","0.0389 N")) return false;
    shot("fit-check");
    if (!click("FitRun") || !done()) {test(false,"仅公差复核",detail());shot("fit-check-error");return false;}
    QString issue;
    const bool noChoice=!panel()->hasChoice() && combo("FitDesign") && combo("FitDesign")->count()==1 &&
        combo("FitSample") && combo("FitSample")->count()==9 && !enabled("RouteApply") &&
        read(1)==original && panel()->save(out.filePath("fit-none.csv"),issue);
    test(noChoice,"九项公差复核，夹具超限时无推荐",detail()+issue);
    shot("fit-none");
    if (!click("FitEnvelope",0) || !done() || !envelopeShown()) {
        test(false,"超限样本的公差包络",spaceDetail());shot("space-limit-error");return false;
    }
    const double invalidVolume=number("FitVolume","volumeMm3");
    test(saveSpace("space-limit",true) && invalidVolume>number("FitVolume","nominalMm3") &&
         std::abs(number("FitVolume","nominalMm3")-nominal)<=1.e-9*nominal &&
         !enabled("RouteApply") && read(1)==original && text("RouteStatus").contains("未通过"),
         "有解但超限时仍计入全部九个样本且不可应用",spaceDetail());
    shot("space-limit");
    auto missing=*panel()->selectedDesign();
    missing.samples.back().shape.reset();
    MotionOcc::CableFit::Input input;
    input.row=original;input.lengthToleranceMm=.5;input.positionToleranceMm=.05;
    auto unavailable=MotionOcc::CableFit::envelope(input,missing,0,nullptr);
    test(!unavailable.complete() && unavailable.issue.contains("第 9 组") &&
        unavailable.surface.isEmpty() && unavailable.nodes.isEmpty(),"缺失受载样本不生成包络",unavailable.issue);
    if (!click("FitModify") || !set("FitForce","0.042 N") || !set("FitLength","0.002 m") ||
        !set("FitPosition","1 mm") || !choose("FitGoal",2)) return false;
    const auto stale=out.filePath("fit-stale.csv");
    test(!find("FitExport") && !panel()->save(stale,issue) && !QFileInfo::exists(stale),
         "修改输入后不能导出旧表",issue);
    const auto oldPath=out.filePath("space-limit.stl");
    const auto newPath=out.filePath("space-stale.csv");
    const auto oldSize=QFileInfo(oldPath).size();
    test(!panel()->saveEnvelope(newPath,issue) && !QFileInfo::exists(newPath) && oldSize>84 &&
        !panel()->saveEnvelope(oldPath,issue) && QFileInfo(oldPath).size()==oldSize,
        "改变条件后不能导出旧包络或覆盖已有文件",issue);
    test(find("RouteScope") && find("RouteBend") && find("RouteGap") && find("RouteMaxLength"),
         "修改条件后恢复路径输入区",detail());
    shot("fit-setup");
    if (!click("FitRun",0) || !panel() || !panel()->busy() || !click("FitRun")) return false;
    QElapsedTimer watch;watch.start();
    while (panel() && panel()->busy() && watch.elapsed()<10000) wait(50);
    const bool stopped=panel() && !panel()->busy() && !panel()->complete() &&
        !enabled("RouteApply") && !enabled("FitExport") && read(1)==original;
    test(stopped,"停止搜索保留工程，不发布部分结果",detail());
    if (!stopped || !click("FitRun") || !done()) {
        test(false,"完整安装计算",detail());shot("fit-error");return false;
    }
    auto* list=combo("FitDesign");
    auto* cases=combo("FitSample");
    const bool report=list && list->count()==25 && cases && cases->count()==9 &&
        panel()->hasChoice() && panel()->canApply() && enabled("RouteApply") && read(1)==original &&
        std::abs(panel()->selectedDesign()->lengthMm-(rest-2.))<1.e-7 &&
        panel()->save(out.filePath("fit-results.csv"),issue);
    test(report,"25 个方案，225 个样本，推荐可行的最短原长",detail()+issue);
    QStringList sizes;
    bool actions=true;
    for (auto key:{"FitModify","FitExport","RouteApply","RouteCancel"}) {
        auto* b=qobject_cast<QAbstractButton*>(find(key));
        if (!b || !b->parentWidget()) {actions=false;break;}
        show(b);
        const auto g=b->geometry();
        const auto* p=b->parentWidget();
        sizes<<QString("%1 (%2,%3) %4×%5/%6×%7 文字 %8×%9").arg(b->text()).arg(g.x()).arg(g.y()).arg(g.width())
            .arg(g.height()).arg(p->width()).arg(p->height()).arg(b->fontMetrics().horizontalAdvance(b->text()))
            .arg(b->fontMetrics().height())+(p->childAt(g.center())==b?" 可点":" 未命中");
        if (!p->rect().contains(g)) {
            const auto* layout=p->layout();
            const auto region=layout->geometry();
            sizes<<QString("内容偏移 %1，外框 %2，布局位置 %3 高 %4，边距 %5，按钮高度 %6/%7/%8")
                .arg(p->contentsRect().y()).arg(p->sizeHint().height()).arg(region.y()).arg(region.height())
                .arg(layout->contentsMargins().top()).arg(b->minimumHeight()).arg(b->maximumHeight()).arg(b->sizeHint().height());
        }
        actions=actions && p->rect().contains(g) && b->fontMetrics().horizontalAdvance(b->text())<=g.width() &&
            b->fontMetrics().height()<=g.height() && p->childAt(g.center())==b;
    }
    test(actions,"安装方案操作按钮未裁切并可点",sizes.join("  "));
    shot("fit-recommended");
    if (!report) return false;
    if (!click("FitEnvelope",0) || !panel() || !panel()->busy()) return false;
    const bool notPublished=!enabled("FitExport") && !enabled("RouteApply") &&
        !panel()->saveEnvelope(newPath,issue) && !QFileInfo::exists(newPath);
    QKeyEvent escape(QEvent::KeyPress,Qt::Key_Escape,Qt::NoModifier);
    QApplication::sendEvent(find("FitEnvelope"),&escape);
    wait(190);
    const bool stoppedSpace=notPublished && panel() && !panel()->busy() && panel()->complete() &&
        !panel()->envelopeReady() && find("FitInfo") && !find("FitVolume") && enabled("RouteApply") &&
        enabled("FitExport") && read(1)==original;
    test(stoppedSpace,"停止生成包络后回到原设计和偏差组合",spaceDetail());
    if (!stoppedSpace || !click("FitEnvelope",0) || !done() || !envelopeShown()) {
        test(false,"重新生成包络",spaceDetail());shot("space-retry-error");return false;
    }
    const auto recommendedIndex=list->currentIndex();
    const auto volume=number("FitVolume","volumeMm3");
    auto* checkbox=qobject_cast<QCheckBox*>(find("FitEnvelope"));
    const bool room=checkbox && checkbox->isChecked() && !checkbox->toolTip().isEmpty() &&
        checkbox->fontMetrics().horizontalAdvance(checkbox->text())+24<checkbox->width() &&
        checkbox->parentWidget()->rect().contains(checkbox->geometry());
    test(volume>number("FitVolume","nominalMm3") && saveSpace("space-best",true) && enabled("RouteApply") &&
        room && panel()->occupied().designIndex==recommendedIndex &&
        !panel()->saveEnvelope(out.filePath("space-invalid.txt"),issue) &&
        !panel()->saveEnvelope(out.filePath("missing-space/target.csv"),issue),
        "推荐设计包络体积与导出，拒绝无效路径",spaceDetail()+"  "+issue);
    auto* action=find("RouteApply");
    auto* fileButton=find("FitExport");
    const bool visibleActions=action && fileButton && !find("RouteScope") && !find("RouteGap") &&
        !find("RouteBend") && !find("RouteMaxLength") && action->visibleRegion().contains(action->rect().center()) &&
        QRegion(action->rect().adjusted(3,3,-3,-3)).subtracted(action->visibleRegion()).isEmpty() &&
        QRegion(fileButton->rect().adjusted(3,3,-3,-3)).subtracted(fileButton->visibleRegion()).isEmpty();
    test(visibleActions,"包络页的导出和应用同时可见",spaceDetail());
    auto quick=[](const QString& key)->QWidget* {
        for (auto* w:QApplication::allWidgets()) if (w->isVisible() && w->objectName()==key) return w;
        return nullptr;
    };
    auto* channel=quick("motionQuickCurveChannelCombo");
    auto* overlay=quick("motionQuickCurveOverlay");
    auto* mode=quick("motionQuickCurveMode");
    auto* stats=quick("mxCurveReadout");
    bool plots=channel && overlay && mode && stats;
    QString rowDetail;
    if (plots) {
        const QWidget* container=channel->parentWidget();
        const auto controls=container->findChildren<QWidget*>(QString(),Qt::FindDirectChildrenOnly);
        for (auto* w:controls) {
            if (!w->isVisible() || w->height()>channel->height()*2) continue;
            const auto g=w->geometry();
            if (!container->rect().contains(g)) plots=false;
            for (auto* other:controls) if (other!=w && other->isVisible() && g.intersects(other->geometry())) plots=false;
        }
        const auto button=channel->rect().topRight()+QPoint(-8,channel->height()/2);
        plots=plots && stats->width()>=20 && channel->x()<90 &&
            container->childAt(channel->mapToParent(button))==channel;
        rowDetail=QString("可用宽度 %1，通道 %2，叠加 %3，读数 %4，%5")
            .arg(container->width()).arg(channel->width()).arg(overlay->x()).arg(stats->width())
            .arg(stats->y()>channel->geometry().bottom()?"两行":"单行");
    }
    test(plots,"同屏曲线的通道、运算、按钮和读数互不遮挡",rowDetail);
    shot("space-best");
    if (!choose("FitDesign",0) || !done()) return false;
    test(envelopeShown() && panel()->occupied().designIndex==0 && !enabled("RouteApply") &&
        std::abs(number("FitVolume","volumeMm3")-invalidVolume)<1.e-8 &&
        std::abs(invalidVolume-volume)>1.e-4 && read(1)==original,
        "切换方案单独生成包络，力限变化不会排除受载形状",spaceDetail());
    if (!click("FitEnvelope") || find("FitVolume") || !find("FitSample")) return false;
    if (!choose("FitDesign",0) || !choose("FitSample",0)) return false;
    test(!enabled("RouteApply") && std::abs(number("FitInfo")-8.18036)<.001 &&
         std::abs(number("FitInfo","forceN")-.03942)<1.e-6,"原方案重现独立自重计算",detail());
    bool chosen=false;
    for (int i=5;i<list->count();++i) {
        list->setCurrentIndex(i);
        const auto* d=panel()->selectedDesign();
        if (d && d->feasible && std::abs(d->lengthMm-rest)>1.e-3 && d->shiftMm!=0.) {
            chosen=true;break;
        }
    }
    if (!chosen) {test(false,"选取原长与夹点均调整的设计",detail());return false;}
    const auto* d=panel()->selectedDesign();
    const double expectedMm=number("FitInfo"),expectedN=number("FitInfo","forceN");
    const double shift=d->shiftMm,length=d->lengthMm;
    const QJsonObject expected=d->nominal;
    if (!choose("FitSample",8)) return false;
    test(std::abs(number("FitInfo")-expectedMm)>1.e-6 &&
         std::abs(number("FitInfo","forceN")-expectedN)>1.e-6 && enabled("RouteApply") && read(1)==original,
         "切换偏差样本重现不同形变和受力",detail());
    shot("fit-tolerance");
    const int previous=cases->currentIndex();
    const auto beforeForce=number("FitInfo","forceN");
    if (!click("FitEnvelope",0) || !done() || !saveSpace("space-shift",true)) return false;
    shot("space-shift");
    const auto volumeShift=number("FitVolume","volumeMm3");
    const bool positioned=panel()->occupied().designIndex==list->currentIndex() &&
        panel()->selectedDesign()->shiftMm==shift && read(1)==original;
    if (!click("FitEnvelope")) return false;
    test(positioned && previous==cases->currentIndex() && number("FitInfo","forceN")==beforeForce &&
        enabled("FitExport") && !panel()->envelopeReady() && enabled("RouteApply") &&
        volumeShift>0. && read(1)==original,"夹点变更后切换包络并恢复选定偏差",detail());
    if (!click("RouteApply",270)) return false;
    const auto saved=read(1);
    const bool applied=saved==expected && saved.value("stretchMode")=="Length" &&
        std::abs(saved.value("referenceLength").toDouble()-length)<1.e-9 &&
        std::abs(saved.value("localI").toObject().value("x").toDouble()-(-9.+shift))<1.e-9 &&
        saved.value("waypoints")==original.value("waypoints") && saved.value("localJ")==original.value("localJ");
    test(applied,"仅写入名义原长与设计夹点，忽略当前样本偏差",
        QString("原长 %1，首端 X %2").arg(saved.value("referenceLength").toDouble(),0,'g',16)
            .arg(saved.value("localI").toObject().value("x").toDouble(),0,'g',16));
    if (!applied) return false;
    close();wait(180);
    const bool reopened=save();
    wait(500);
    test(reopened && read(1)==saved,"安装优化工程保存与重开",{});
    if (!reopened || !click("mxRouteDragAction",270) || !choose("RoutePreview",2)) {
        shot("fit-reopen-error");return false;
    }
    watch.restart();
    while (watch.elapsed()<8000 && !enabled("RouteExport")) wait(60);
    const double mm=number("RouteDisplacement"),force=number("RouteReaction","N");
    const bool matches=enabled("RouteExport") && std::abs(mm-expectedMm)<=1.e-5 && std::abs(force-expectedN)<=1.e-5;
    test(matches,"重开后标称位移与夹具力复算",
        QString("位移 %1 / %2 mm，夹具力 %3 / %4 N  %5").arg(mm,0,'g',14).arg(expectedMm,0,'g',14)
            .arg(force,0,'g',14).arg(expectedN,0,'g',14).arg(text("RouteStatus")));
    shot("fit-reopened");
    if (!click("RouteCancel")) return false;
    close();wait(130);
    return matches && read(1)==saved;
}

template<class Result,class Test>
bool verifyFreeLeadRelease(const Result& r,const QString& file,Test test) {
    const auto channel=[&](const QString& type,const QString& key,int n)->const double* {
        for (const auto& c:r.channels)
            if (c.sourceType==type && c.sourceId==1 && c.variable==key && c.components==n &&
                c.values.size()==r.frames.size()*n) return c.values.data();
        return nullptr;
    };
    const auto* z=channel("cableNodes","NodeZ",33);
    const auto* force=channel("flexibleCables","ClampForceI",3);
    const auto* radius=channel("flexibleCables","MinBendRadius",1);
    if (!r.complete() || !z || !force || !radius || r.frames.size()!=801) {
        test(false,"单端引线释放时程完整",QString("帧数 %1").arg(r.frames.size()));return false;
    }
    QSaveFile csv(file);
    if (!csv.open(QIODevice::WriteOnly|QIODevice::Text)) return false;
    QTextStream stream(&csv);stream.setRealNumberPrecision(16);
    stream<<"time_s,tip_z_mm,clamp_fx_N,clamp_fy_N,clamp_fz_N,min_radius_mm,min_node_z_mm\n";
    bool valid=std::abs(r.frames.back().seconds-.4)<1.e-8 && std::abs(z[32]-25.)<1.e-7;
    double low=25.,after=0.,floor=25.,peak=0.,t=0.;
    for (size_t i=0;i<r.frames.size();++i) {
        const auto* row=z+33*i;
        const auto* f=force+3*i;
        const double tip=row[32],minimum=*std::min_element(row,row+33);
        if (tip<low) {low=tip;after=tip;t=r.frames[i].seconds;}
        after=std::max(after,tip);floor=std::min(floor,minimum);
        peak=std::max(peak,std::hypot(f[0],f[1],f[2]));
        valid=valid && std::isfinite(tip) && std::abs(row[0]-25.)<1.e-4 && radius[i]>0.;
        stream<<r.frames[i].seconds<<','<<tip<<','<<f[0]<<','<<f[1]<<','<<f[2]<<','<<radius[i]<<','<<minimum<<'\n';
    }
    stream.flush();
    valid=valid && stream.status()==QTextStream::Ok && csv.commit() && low<16.82 && after>16.82 && floor>2. && peak>.03942;
    test(valid,"自由端释放后下摆和回升，固夹位置不动",QString("最低 Z %1 mm (%2 s)，随后最高 %3 mm，支承峰值 %4 N")
        .arg(low,0,'g',10).arg(t,0,'g',10).arg(after,0,'g',10).arg(peak,0,'g',10));
    return valid;
}

// 对重开后的静置工况检查所有输出帧；使用结果里的中心线，而非编辑器标签。
template<class Result,class Test>
bool verifyRoutedHistory(const Result& result,const QString& file,Test test) {
    QSaveFile csv(file);
    if (!csv.open(QIODevice::WriteOnly|QIODevice::Text)) return false;
    QTextStream stream(&csv);stream.setCodec("UTF-8");stream.setRealNumberPrecision(14);
    stream<<"time_s,length_mm,min_radius_mm\n";
    auto series=[&](const QString& variable) {
        std::vector<double> x;
        for (const auto& c:result.channels) {
            if (c.sourceType=="flexibleCables" && c.sourceId==1 && c.variable==variable && c.unit=="mm" && c.components==1)
                x.assign(c.values.begin(),c.values.end());
        }
        return x;
    };
    const auto length=series("CenterlineLength"),radius=series("MinBendRadius");
    bool valid=result.complete() && result.frames.size()==201 && length.size()==201 && radius.size()==201 &&
               std::abs(result.frames.back().seconds-.01)<1.e-8;
    for (std::size_t i=0;valid && i<length.size();++i) {
        valid=length[i]>200. && length[i]<253.3399 && radius[i]>=15. &&
              std::abs(length[i]-length[0])<1.e-4 && std::abs(radius[i]-radius[0])<.01;
        stream<<result.frames[i].seconds<<','<<length[i]<<','<<radius[i]<<'\n';
    }
    stream.flush();
    valid=valid && stream.status()==QTextStream::Ok && csv.commit();
    test(valid,"优化路径重开后全程求解与数据导出",QString("帧数 %1，长度 %2 mm，半径 %3 mm")
         .arg(result.frames.size()).arg(length.empty()?0.:length[0],0,'g',12).arg(radius.empty()?0.:radius[0],0,'g',12));
    return valid;
}

// 走可见的功能区按钮、面板和实际视口。相机投影在测试端独立计算。
template<class Project,class Wait,class Test,class Image,class Read,class Close,class History,class Save,class Fit>
bool verifyCableRouting(QWidget* surface,Project project,Wait wait,Test test,Image image,Read read,
                        Close close,History history,Save save,Fit fit,const QDir& out) {
    const auto original=read(1);
    if (!surface || original.isEmpty()) {test(false,"布线试件","视口或线缆不存在");return false;}
    auto find=[](const QString& name)->QWidget* {
        for (auto* w:QApplication::allWidgets()) if (w->objectName()==name && w->isVisible()) return w;
        return nullptr;
    };
    auto ribbon=[](const QString& action)->QAbstractButton* {
        for (auto* w:QApplication::allWidgets())
            if (w->isVisible() && w->property("mxActionId").toString()==action)
                if (auto* btn=qobject_cast<QAbstractButton*>(w)) return btn;
        return nullptr;
    };
    auto click=[&](QAbstractButton* b) {
        if (!b || !b->isVisible() || !b->isEnabled()) return false;
        for (auto* p=b->parentWidget();p;p=p->parentWidget())
            if (auto* scroll=qobject_cast<QScrollArea*>(p)) scroll->ensureWidgetVisible(b);
        wait(30);
        auto pos=b->rect().center();
        if (qobject_cast<QCheckBox*>(b)) pos.setX(b->fontMetrics().height()/2);
        for (auto type:{QEvent::MouseButtonPress,QEvent::MouseButtonRelease}) {
            QMouseEvent ev(type,pos,b->mapToGlobal(pos),Qt::LeftButton,
                           type==QEvent::MouseButtonPress?Qt::LeftButton:Qt::NoButton,Qt::NoModifier);
            QApplication::sendEvent(b,&ev);
        }
        wait(130);return true;
    };
    auto button=[&](const QString& key) {return qobject_cast<QAbstractButton*>(find("mxCableRoute"+key));};
    auto field=[&](const QString& key){return find("mxCableRoute"+key);};
    auto combo=[&](const QString& key){return qobject_cast<QComboBox*>(field(key));};
    auto string=[&](const QString& key){
        auto* w=field(key);
        if (auto* l=qobject_cast<QLabel*>(w)) return l->text();
        if (auto* e=qobject_cast<QLineEdit*>(w)) return e->text();
        if (auto* c=qobject_cast<QComboBox*>(w)) return c->currentText();
        return QString();
    };
    auto number=[&](const QString& key){
        auto* w=field(key);
        return w && w->property("mm").isValid()?w->property("mm").toDouble():-10000.;
    };
    auto state=[&] {
        QStringList parts;
        for (const QString k:{"Scope","Gap","Bend","BeforeLength","AfterLength","AfterRadius","AfterClearance",
                              "PartName","Point","X","Y","Z","Status"})
            if (!string(k).isEmpty()) parts<<k+"="+string(k);
        return parts.join("  ");
    };
    auto setMillimeters=[&](const QString& name,const QString& input) {
        auto* w=qobject_cast<QLineEdit*>(field(name));
        if (!w || !w->isEnabled() || w->isReadOnly()) return false;
        w->setFocus();w->selectAll();
        for (const QChar c:input) {
            QKeyEvent ev(QEvent::KeyPress,c.toUpper().unicode(),Qt::NoModifier,QString(c));
            QApplication::sendEvent(w,&ev);
        }
        QKeyEvent enter(QEvent::KeyPress,Qt::Key_Return,Qt::NoModifier);
        QApplication::sendEvent(w,&enter);wait(80);
        surface->setFocus();wait(55);
        return true;
    };
    auto key=[&](int code,Qt::KeyboardModifiers modifiers=Qt::NoModifier){
        for (auto type:{QEvent::KeyPress,QEvent::KeyRelease}) {
            QKeyEvent ev(type,code,modifiers);
            QApplication::sendEvent(surface,&ev);
        }
        wait(65);
    };
    auto mouse=[&](QEvent::Type type,QPoint pos){
        QMouseEvent ev(type,pos,surface->mapToGlobal(pos),
                       type==QEvent::MouseMove?Qt::NoButton:Qt::LeftButton,
                       type==QEvent::MouseButtonRelease?Qt::NoButton:Qt::LeftButton,Qt::NoModifier);
        QApplication::sendEvent(surface,&ev);
    };
    QString dragInfo;
    auto drag=[&](QVector3D a,QVector3D b,bool release=true) {
        QPoint p,q;
        if (!project(a,p) || !project(b,q)) return false;
        dragInfo=QString("(%1,%2) → (%3,%4)  ").arg(p.x()).arg(p.y()).arg(q.x()).arg(q.y());
        if (!surface->rect().contains(p) || !surface->rect().contains(q)) return false;
        mouse(QEvent::MouseButtonPress,p);wait(36);
        QElapsedTimer t; qint64 elapsed=0;
        for (int i=1;i<=12;++i) {
            t.start();
            mouse(QEvent::MouseMove,p+(q-p)*i/12);
            elapsed+=t.nsecsElapsed();
            wait(12);
        }
        if (release) mouse(QEvent::MouseButtonRelease,q);
        wait(110);
        dragInfo+=QString("输入处理均值 %1 ms  ").arg(elapsed/12.e6,0,'f',2);
        return true;
    };
    fit();wait(210);image("route-00");
    const bool commands=ribbon("mxRouteDragAction") && ribbon("mxRouteOptimizeAction");
    test(commands,"线缆页布线命令",surface->metaObject()->className());
    if (!commands || !click(ribbon("mxRouteDragAction"))) return false;
    wait(270);fit();wait(260);image("route-01");
    if (auto* a=button("Cancel")) {
        test(a->height()<=a->parentWidget()->height(),"双按钮行高度",QString("按钮高 %1，容器高 %2，提示高 %3")
             .arg(a->height()).arg(a->parentWidget()->height()).arg(a->sizeHint().height()));
    }
    const bool editing=combo("Axis") && combo("Point") && button("Apply") && field("Z");
    test(editing,"交互布线面板",state());
    if (!editing) return false;
    const double start=number("BeforeLength");
    auto* budget=qobject_cast<QLineEdit*>(field("MaxLength"));
    if (!budget) {test(false,"安装线长上限",state());return false;}
    test(start>245. && start<270. && number("AfterClearance")>=2. && !button("Apply")->isEnabled() &&
         std::abs(number("AfterLength")-start)<1.e-5,"初始表面与原路径",state());
    combo("Axis")->setCurrentIndex(6);
    wait(80);
    const QVector3D base(80.f,5.f,91.f),lower(80.f,5.f,70.f),inside(80.f,5.f,30.f);
    bool sent=drag(base,lower,false);
    const double moved=number("AfterLength");
    test(std::abs(number("AfterMargin")-(moved-start))<1.e-6,"拖动时显示实际安装线长变化",state());
    test(sent && std::abs(moved-start)>1. && std::abs(string("X").toDouble()-80.)<1.e-4 &&
         std::abs(string("Y").toDouble()-5.)<1.e-4 && std::abs(string("Z").toDouble()-70.)<1.5 &&
         read(1)==original,"按住左键实时沿 Z 移动，不写工程",dragInfo+state());
    image("route-02");
    key(Qt::Key_Escape);
    test(std::abs(number("AfterLength")-start)<1.e-4 && read(1)==original,"Esc 取消单次拖动",state());
    sent=drag(base,inside);
    test(sent && number("AfterClearance")<0. && !button("Apply")->isEnabled() &&
         read(1)==original,"穿入实体禁止应用",dragInfo+state());
    image("route-03");
    if (!combo("Point")) return false;
    key(Qt::Key_Z,Qt::ControlModifier);
    test(std::abs(number("AfterLength")-start)<1.e-4,"草稿撤销",state());
    const int points=combo("Point")->count();
    combo("Axis")->setCurrentIndex(0);
    // 第 16 个单元的终点。控制多边形中点与中心线不重合。
    sent=drag({100,5.996184f,93.789316f},{100,5.996184f,103.789316f});
    test(sent && combo("Point")->count()==points+1 && read(1)==original,"拖动线段插入自由点",dragInfo+state());
    if (combo("Point")->count()==points+1) key(Qt::Key_Delete);
    test(combo("Point")->count()==points && std::abs(number("AfterLength")-start)<1.e-4 &&
         read(1)==original,"移除自由点恢复原路",state());
    combo("Axis")->setCurrentIndex(1);
    sent=drag(base,{72,4,91});
    test(sent && std::abs(string("X").toDouble()-72.)<2. && std::abs(string("Z").toDouble()-91.)<1.e-4 &&
         read(1)==original,"沿 XY 平面拖动保持 Z 不变",dragInfo+state());
    click(button("Restore"));
    if (!combo("Point")) return false;
    combo("Point")->setCurrentIndex(2);
    const bool typed=setMillimeters("Z","87");
    test(typed && std::abs(number("AfterLength")-251.566)<.005 && button("Apply")->isEnabled() &&
         read(1)==original,"输入坐标修正路径，尚未应用",state());
    budget->setText("0.25 m");wait(90);
    test(!button("Apply")->isEnabled() && string("Status").contains("超出") &&
         std::abs(number("AfterMargin")-(250.-number("AfterLength")))<1.e-7 && read(1)==original,
         "线长超限不写回",state());
    image("route-budget");
    budget->setText("254 N");wait(85);
    test(!button("Apply")->isEnabled() && string("Status").contains("正长度"),"线长错误量纲",state());
    budget->setText("254 mm");wait(85);
    test(button("Apply")->isEnabled() && number("AfterMargin")>0. && read(1)==original,
         "恢复可用余量",state());
    auto* preview=combo("Preview");
    if (!preview || preview->count()!=3) {test(false,"选择静平衡工况",state());return false;}
    auto settled=[&] {
        QElapsedTimer timer;timer.start();
        while (timer.elapsed()<5000 && (!button("Export") || !button("Export")->isEnabled())) {
            wait(35);
            if (timer.elapsed()>500 && !string("Status").contains("正在计算")) break;
        }
        return button("Export") && button("Export")->isEnabled();
    };
    auto weightInfo=[&] {
        const auto* w=field("Weight");
        return string("Preview")+"  "+string("Gravity")+"  "+string("Displacement")+"  "+string("Reaction")+
            QString("  求解与校核 %1 ms  ").arg(w?w->property("elapsedMs").toString():QString())+state();
    };
    preview->setCurrentIndex(2);
    const bool zero=settled();
    test(zero && std::abs(number("Displacement"))<1.e-7 && string("Gravity").contains("0, 0, 0") &&
         std::abs(number("BeforeLength")-number("AfterLength"))<1.e-6 && read(1)==original,
         "零重力采用工程设置，安装与平衡一致",weightInfo());
    preview->setCurrentIndex(1);
    test(number("Displacement")==-10000. && !button("Apply")->isEnabled() && !button("Export")->isEnabled(),
         "切换工况后旧位移立即失效",weightInfo());
    const bool solvedWeight=settled();
    const double displacement=number("Displacement");
    test(solvedWeight && displacement>1.e-5 && string("Gravity").contains("9.80665") && number("AfterClearance")>=2. &&
         number("AfterRadius")>=15. && number("AfterMargin")==-10000. && number("BeforeMargin")>0. &&
         button("Apply")->isEnabled() && read(1)==original,"安装路径和自重平衡分别校核",weightInfo());
    image("route-weight");
    auto* weights=dynamic_cast<CableRouting::WeightReadout*>(field("Weight"));
    if (!weights) return false;
    const auto* exportButton=button("Export");
    const auto geo=exportButton->geometry();
    const auto inner=geo.center();
    const bool reachable=weights->rect().contains(geo) && exportButton->width()>=exportButton->fontMetrics().horizontalAdvance(exportButton->text())
        && exportButton->height()>=exportButton->fontMetrics().height() && weights->childAt(inner)==exportButton;
    test(reachable,"静平衡导出按钮在面板内可点",
        QString("区域 %1 × %2，按钮 (%3, %4) %5 × %6").arg(weights->width()).arg(weights->height())
        .arg(geo.x()).arg(geo.y()).arg(geo.width()).arg(geo.height()));
    QString issue;
    test(weights->save(out.filePath("route-weight.csv"),issue),"导出静平衡节点",issue+weightInfo());
    const bool typedAgain=setMillimeters("Z","89");
    const bool newer=settled();
    test(typedAgain && newer && std::abs(number("Displacement")-displacement)>1.e-6 && read(1)==original,
         "修改坐标后自动重新平衡",weightInfo());
    click(button("Undo"));
    const bool back=settled();
    test(back && std::abs(number("Displacement")-displacement)<1.e-7 && read(1)==original,
         "撤回坐标后重新平衡",weightInfo());
    combo("Axis")->setCurrentIndex(6);
    const bool movedLoaded=drag({80,5,87},{80,5,83},false);
    auto duringDrag=[&] {
        QElapsedTimer t;t.start();
        while (t.elapsed()<3000 && number("Displacement")<0.) wait(15);
        return number("Displacement");
    };
    const auto firstHeld=duringDrag();
    test(movedLoaded && !button("Apply")->isEnabled() && !button("Export")->isEnabled() &&
         firstHeld>0. && std::abs(firstHeld-displacement)>1.e-6 && read(1)==original,
         "按住拖动时求解首个位置，禁止应用和导出",weightInfo());
    QPoint release;
    QElapsedTimer latency;latency.start();
    if (project({80,5,85},release)) mouse(QEvent::MouseMove,release);
    const auto secondHeld=duringDrag();
    test(secondHeld>0. && std::abs(secondHeld-firstHeld)>1.e-6 && !button("Export")->isEnabled() &&
         !weights->save(out.filePath("held.csv"),issue) && read(1)==original,
         "仍按住时求解第二位置，禁写中间结果",QString("输入至复核 %1 ms  ").arg(latency.elapsed())+weightInfo());
    image("route-held");
    mouse(QEvent::MouseButtonRelease,release);
    const bool again=settled();
    test(again && std::abs(number("Displacement")-displacement)>1.e-6 &&
         std::abs(number("Displacement")-secondHeld)<1.e-6 &&
         std::abs(string("Z").toDouble()-85.)<1.5 && read(1)==original,"松开控制点复核最终平衡",weightInfo());
    preview->setCurrentIndex(0);
    test(!field("Weight") && !weights->save(out.filePath("outdated.csv"),issue) &&
         !QFile::exists(out.filePath("outdated.csv")) && read(1)==original,"关闭平衡后拒绝旧导出",state());
    preview->setCurrentIndex(1);
    preview->setCurrentIndex(2);
    preview->setCurrentIndex(1);
    preview->setCurrentIndex(0);wait(150);
    test(!field("Weight") && read(1)==original && number("AfterMargin")>0.,"连续切换不回填旧结果",state());
    click(button("Restore"));
    click(button("Cancel"));
    test(!field("Apply") && read(1)==original,"取消整次布线",state());
    if (!click(ribbon("mxRouteOptimizeAction"))) return false;
    wait(180);
    image("route-04");
    test(button("Compute") && button("Compute")->isEnabled(),"路径优化面板",state());
    budget=qobject_cast<QLineEdit*>(field("MaxLength"));
    if (!budget || !budget->text().isEmpty()) {test(false,"退出布线清空本次线长预算",state());return false;}
    budget->setText("100 mm");
    if (!click(button("Compute"))) return false;
    wait(300);
    test(!button("Apply")->isEnabled() && string("Status").contains("必经点") && read(1)==original,
         "自动布线检测必经点长度下界",state());
    budget->clear();
    if (!setMillimeters("Gap","12") || !click(button("Compute"))) return false;
    wait(200);
    test(!button("Apply")->isEnabled() && string("Status").contains("受阻") && read(1)==original,
         "端点净距不足，无可写候选",state());
    if (!setMillimeters("Gap","2")) return false;
    budget->setText("0.254 m");
    if (!click(button("Compute"))) return false;
    if (button("Compute") && button("Compute")->text()=="停止计算") click(button("Compute"));
    QElapsedTimer stopTimer;stopTimer.start();
    while (button("Compute") && button("Compute")->text()!="计算路径" && stopTimer.elapsed()<10000) wait(35);
    test(read(1)==original && button("Compute") && button("Compute")->text()=="计算路径","搜索退出前后工程未变化",state());
    click(button("Restore"));
    auto* scope=combo("Scope");
    if (!scope) return false;
    scope->setCurrentIndex(1);wait(160);
    test(field("Parts") && button("Compute") && !button("Compute")->isEnabled() && !button("Apply")->isEnabled(),
         "指定零件时拦截空选择",state());
    QPoint board;
    if (project({47.f,-18.f,0.f},board)) {
        QMouseEvent evt(QEvent::MouseMove,board,surface->mapToGlobal(board),Qt::NoButton,Qt::NoButton,Qt::NoModifier);
        QApplication::sendEvent(surface,&evt);wait(190);
        mouse(QEvent::MouseButtonPress,board);wait(35);mouse(QEvent::MouseButtonRelease,board);
        // 拾取由宿主提交，几何索引随后异步更新。等真实净距就绪后再取图。
        QElapsedTimer lookup;lookup.start();
        while (lookup.elapsed()<4000 && (!button("Compute") || !button("Compute")->isEnabled() ||
               number("AfterClearance")<0.)) wait(35);
    }
    image("route-pick");
    test(button("Compute") && button("Compute")->isEnabled() && number("AfterClearance")>10.,
         "在视口点选安装板，仅复核所选零件",QString("(%1,%2)  ").arg(board.x()).arg(board.y())+state());
    scope->setCurrentIndex(2);wait(105);
    if (!click(button("Compute"))) return false;
    wait(195);
    test(std::abs(number("AfterLength")-200.)<1.e-4 && number("AfterClearance")==-10000. && read(1)==original,
         "不避让时取直线，净距不显示虚数值",state());
    scope->setCurrentIndex(0);wait(210);
    test(number("AfterClearance")<0. && !button("Apply")->isEnabled() && read(1)==original,
         "恢复全装配时重检原直线路径",state());
    click(button("Restore"));
    if (auto* b=button("Keep")) click(b);
    test(button("Keep") && button("Keep")->isChecked(),"勾选保留自由路径点",state());
    if (!click(button("Compute"))) return false;
    QElapsedTimer keepTime;keepTime.start();
    while (button("Compute") && button("Compute")->text()!="计算路径" && keepTime.elapsed()<30000) wait(40);
    test(std::abs(number("AfterLength")-start)<1.e-4 && read(1)==original,
         "保留全部自由点时未删除必经点",state());
    if (auto* b=button("Keep")) click(b);
    if (!click(button("Compute"))) return false;
    QElapsedTimer t;t.start();
    while (button("Compute") && button("Compute")->text()!="计算路径" && t.elapsed()<75000) wait(50);
    wait(140);
    const double shorter=number("AfterLength");
    const bool solution=shorter>200. && shorter<start && number("AfterClearance")>=2. &&
                        number("AfterRadius")>=15. && button("Apply") && button("Apply")->isEnabled() && read(1)==original;
    test(solution,"绕障、弯曲和缩短",state());
    if (button("Nearest")) click(button("Nearest"));
    image("route-05");
    if (!solution) return false;
    click(ribbon("mxRouteDragAction"));
    test(combo("Point") && std::abs(number("AfterLength")-shorter)<1.e-5 &&
         read(1)==original,"优化路径切回交互布线",state());
    image("route-06");
    if (auto* z=qobject_cast<QLineEdit*>(field("X"))) {
        z->setFocus();wait(55);surface->setFocus();wait(55);
    }
    test(std::abs(number("AfterLength")-shorter)<1.e-10,"切换焦点未写入坐标显示的舍入值",state());
    combo("Preview")->setCurrentIndex(1);
    const bool checked=settled();
    test(checked && std::abs(number("BeforeLength")-shorter)<1.e-6 && read(1)==original,
         "优化候选可独立平衡复核",weightInfo());
    if (!button("Apply")->isEnabled()) combo("Preview")->setCurrentIndex(0);
    if (!click(button("Apply"))) return false;
    wait(210);
    auto saved=read(1);
    auto expected=original;
    expected["routeMode"]=saved.value("routeMode");
    expected["waypoints"]=saved.value("waypoints");
    const bool written=original!=saved && saved==expected && !saved.value("waypoints").toArray().isEmpty();
    test(written,"应用后只更新路径",QString("中间点 %1").arg(saved.value("waypoints").toArray().size()));
    image("route-07");
    close();wait(150);
    bool ok=history(false);wait(175);
    test(ok && read(1)==original,"一步撤销恢复原件",{});
    ok=history(true);wait(160);
    test(ok && read(1)==saved,"重做恢复优化结果",{});
    ok=save();
    test(ok,"导出并重开布线工程",{});
    wait(220);
    test(read(1)==saved,"重开后控制点和安装参数一致",{});
    return written && ok;
}
}
