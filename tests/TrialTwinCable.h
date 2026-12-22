#pragma once
#include "MotionWorkbench/MotionCableStudyPanel.h"
#include <QDir>
#include <QElapsedTimer>
#include <QScrollArea>
#include <QToolButton>
#include <QFocusEvent>
#include <QKeyEvent>
#include <QApplication>
#include "TrialPressHistory.h"

// 双缆滑台从装配导入、真实求解到侧栏选择、三维定位、基准和 CSV。
namespace MxMotionExt {
// 逐段检查使用已归档的夹具位置，验证侧栏选段、定位及导出。
inline bool spanFixture() {return qEnvironmentVariable("MX_TRIAL_SPAN")=="1";}

template<class Wait,class Test,class Image,class Marker>
void verifySpanPosition(QWidget* root,const MotionOcc::RigidResult& result,const QDir& out,
                        const QString& code,Wait wait,Test test,Image shot,Marker markers) {
    auto* owner=root?root->findChild<QWidget*>("motionCableStudy"):nullptr;
    auto* section=dynamic_cast<MechMainWindow::FoldSection*>(owner);
    MotionCableStudyPanel* panel=nullptr;
    if (section) for (auto* child:section->children())
        if (auto* p=dynamic_cast<MotionCableStudyPanel*>(child)) panel=p;
    if (!panel || !section || !owner->isVisibleTo(root) || !section->isExpanded()) {
        test(false,code+" 夹具间余量入口","没有展开线缆检查。");return;
    }
    auto* mode=owner->findChild<QComboBox*>("mxCableStudyMode");
    auto* cable=owner->findChild<QComboBox*>("mxCableStudySource");
    auto* quantity=owner->findChild<QComboBox*>("mxCableStudyQuantity");
    auto* span=owner->findChild<QComboBox*>("mxCableStudySpan");
    auto* locate=owner->findChild<QPushButton*>("mxCableStudyLocate");
    auto* keep=owner->findChild<QPushButton*>("mxCableStudyKeep");
    auto* forget=owner->findChild<QPushButton*>("mxCableStudyClear");
    auto* delta=owner->findChild<QLabel*>("mxCableStudyDelta");
    auto* readout=owner->findChild<QLabel*>("mxCableStudyReading");
    auto* issue=owner->findChild<QLabel*>("mxCableStudyIssue");
    if (!mode || !cable || !quantity || !span || !locate || !keep || !forget || !delta || !readout || !issue) {
        test(false,code+" 属性行","缺少控件。");return;
    }
    const bool press=code=="25";
    auto reveal=[&] {
        for (auto* w=owner->parentWidget();w;w=w->parentWidget())
            if (auto* a=qobject_cast<QScrollArea*>(w)) {a->ensureWidgetVisible(owner,2,2);break;}
        wait(110);
    };
    const auto show=[&](const QString& key) {
        for (auto* label:{issue,readout,delta}) {
            if (!label->isVisibleTo(owner) || label->text().isEmpty()) continue;
            const auto y=label->mapTo(owner,QPoint()).y();
            if (y<0 || y+label->height()>owner->height()+1 || label->height()<label->heightForWidth(label->width()))
                return false;
        }
        return key==span->currentData().toString() && span->isVisibleTo(owner) && !quantity->isVisibleTo(owner) &&
               locate->text()=="定位最小余量" && locate->isEnabled();
    };
    const auto file=[&](const QString& suffix){return out.filePath(code+"-"+suffix+".csv");};
    if (code!="28" && forget->isEnabled()) forget->click();
    cable->setCurrentIndex(cable->findData(0));
    mode->setCurrentIndex(mode->findText("夹具间余量"));
    wait(180);reveal();
    QString error;
    const bool setup=show(press?"all":"0/-1") && span->count()==(press?3:1) && span->isEnabled() &&
        span->currentText()==(press?"逐帧最小":"首端 → 末端") && span->toolTip().contains("区段原长") &&
        readout->text().contains("最小余量") && readout->text().contains("区段原长") &&
        readout->text().contains("夹具直距") && readout->text().contains("直距已超过原长")==press;
    test(setup,code+" 区段数与余量提示",readout->text()+" "+issue->text());
    if (!setup) {shot("bad-span");return;}
    const auto* rest=MotionOcc::CableStudy::column(result,0,"ReferenceLength");
    const auto* mid=MotionOcc::CableStudy::column(result,0,"MaterialStation_1");
    const double wanted=press?158.4:code=="27"?153.:153.40282299065;
    test(rest && !rest->values.empty() && std::abs(rest->values.front()-wanted)<1.e-9 &&
         (press?(mid && std::abs(mid->values.front()-39.6)<1.e-8):!mid),code+" 重开保留无应力原长",
         QString::number(rest?rest->values.front():-1.,'g',16));
    locate->click();wait(140);reveal();
    const bool wrote=panel->save(file("spans"),false,error) && panel->save(file("xyz"),true,error);
    test(wrote,code+" 逐帧余量、夹具坐标和中心线",error);
    shot("span");
    bool marked=false;
    QFile table(file("spans"));
    if (table.open(QIODevice::ReadOnly)) {
        auto rows=QString::fromUtf8(table.readAll()).trimmed().split('\n');
        const auto header=rows.takeFirst().split(',');
        const int i=header.indexOf("本组最小"),d=header.indexOf("夹具直距(mm)"),t=header.indexOf("时间(s)");
        for (const auto& line:rows) {
            const auto a=line.split(',');
            if (a.value(0)=="当前" && a.value(i)=="是") marked=markers(a.value(d).toDouble(),a.value(t).toDouble());
        }
    }
    test(marked,code+" 两处安装点定位",readout->text());
    if (press) {
        keep->click();wait(80);
        for (int i:{1,2}) {
            span->setCurrentIndex(i);reveal();
            const bool pass=show(i==1?"0/1":"1/-1") && panel->save(file(i==1?"span-i":"span-j"),false,error) &&
                            delta->text().contains("区段");
            test(pass,code+" 选择独立区段 "+QString::number(i),readout->text()+" "+delta->text()+error);
            locate->click();reveal();shot(i==1?"span-i":"span-j");
        }
        forget->click();
    } else if (code=="27") {
        keep->click();reveal();
        test(forget->isEnabled() && delta->text().contains("已设为基准"),code+" 设为基准",delta->text());
    } else {
        test(delta->text().contains("相对基准") && delta->text().contains("0.40282"),code+" 同一根线按最小余量比较",delta->text());
        forget->click();
    }
    mode->setCurrentIndex(0);
    const auto save=[&](const QString& key,const QString& dest) {
        const auto family=MotionOcc::CableStudy::clampQuantity(key);
        const auto item=family.isEmpty()?key:family;
        quantity->setCurrentIndex(quantity->findData(item));
        if (!family.isEmpty()) {
            auto* clamp=owner->findChild<QComboBox*>("mxCableStudyMount");
            if (!clamp) return false;
            clamp->setCurrentIndex(clamp->findData(key.mid(family.size())));
            if (clamp->currentData().toString()!=key.mid(family.size())) return false;
        }
        wait(70);
        const bool ok=quantity->currentData()==item && panel->save(file(dest),false,error);
        if (ok && locate->isEnabled()) {locate->click();reveal();shot(dest);}
        return ok;
    };
    const bool forces=save("ClampForceI","clamp") && save("PeakCurvature","bend") &&
        (press?save("CableContactNormal","force"):save("ClampForceJ","clamp-j"));
    test(forces,code+" 切回弯曲与载荷",readout->text()+" "+error);
}

inline QString diameterFixture() {return qEnvironmentVariable("MX_TRIAL_DIAMETER_CASE");}
inline bool missingFixtureDiameter() {return diameterFixture()=="zero" || diameterFixture()=="missing";}

// 直接刚度工装只换一个参数。校验重开后的尺寸通道，检查外径不得产生截面应力。
template<class Test>
void verifyDiameterSnapshot(const MotionOcc::RigidResult& result,const QString& code,Test test) {
    const auto variant=diameterFixture();
    if (variant.isEmpty()) return;
    const bool press=code=="25";
    for (int id=0;id<(press?1:2);++id) {
        MotionOcc::CableStudy::SectionSize info;
        const auto why=MotionOcc::CableStudy::sectionSize(result,id,info,false);
        const auto base=press?4.:5.;
        const auto direct=!(variant=="mixed" && id==1);
        const auto display=variant=="display" && id==0 ? 2.*base : base;
        const auto d=missingFixtureDiameter()?0.:variant=="inspect" && id==0?(press?4.6:7.):base;
        bool valid=why.isEmpty() && info.mm()==d && info.display()==display && !info.flat &&
            bool(info.visual)==direct && (!direct || !MotionOcc::CableStudy::column(result,id,"MaxEquivalentStress"));
        if (info.visual) for(double v:info.visual->values) valid=valid && v==display;
        if (info.dimension) for(double v:info.dimension->values) valid=valid && v==d;
        test(valid,code+" 线缆 "+QString::number(id)+" 截面快照",
             QString("%1   显示 %2  检查 %3 mm  %4").arg(variant).arg(info.display()).arg(info.mm()).arg(why));
    }
}
inline bool clickCableInspection(QWidget* root) {
    if (!root) return false;
    for (auto* b:root->findChildren<QToolButton*>()) if (b->property("mxActionId")=="mxOpenCableInspection") {
        if (!b->isEnabled() || b->icon().isNull()) return false;
        b->click();
        return true;
    }
    return false;
}

template<class Wait,class Test,class Image>
void verifyPressSurface(QWidget* root,const MotionOcc::RigidResult& result,const QDir& folder,Wait wait,Test test,Image shot) {
    QString info;
    const bool stable=pressHistory(result,info);
    test(stable,"25 全时程三处夹持、33 节点与接触力",info);
    auto* owner=root?root->findChild<QWidget*>("motionCableStudy"):nullptr;
    auto* section=dynamic_cast<MechMainWindow::FoldSection*>(owner);
    MotionCableStudyPanel* panel=nullptr;
    if (section) for (auto* child:section->children())
        if (auto* p=dynamic_cast<MotionCableStudyPanel*>(child)) panel=p;
    if (!panel) {test(false,"25 升降压头检查","线缆检查未打开");return;}
    auto* mode=owner->findChild<QComboBox*>("mxCableStudyMode");
    auto* carrier=owner->findChild<QComboBox*>("mxCableStudyCarrier");
    auto* part=owner->findChild<QComboBox*>("mxCableStudyPart");
    auto* limit=owner->findChild<QLineEdit*>("mxCableGapLimit");
    auto* calculate=owner->findChild<QPushButton*>("mxCableGapRun");
    auto* locate=owner->findChild<QPushButton*>("mxCableStudyLocate");
    auto* first=owner->findChild<QPushButton*>("mxCableGapFirst");
    auto* readout=owner->findChild<QLabel*>("mxCableStudyReading");
    auto* issue=owner->findChild<QLabel*>("mxCableStudyIssue");
    if (!mode || !carrier || !part || !limit || !calculate || !locate || !first || !readout || !issue) {
        test(false,"25 升降压头检查","缺少操作项");return;
    }
    mode->setCurrentIndex(2);
    carrier->setCurrentIndex(carrier->findData(2));
    const auto roller=part->findText("圆柱压头",Qt::MatchContains);
    QStringList items;
    for (int k=0;k<part->count();++k) items<<part->itemText(k);
    test(roller>=0 && part->count()==5,"25 升降压头零件",items.join(",")+" "+issue->text());
    if (roller<0) return;
    auto complete=[&] {
        QElapsedTimer elapsed;elapsed.start();
        while (!calculate->isEnabled() && elapsed.elapsed()<30000) wait(25);
        wait(90);
        return calculate->isEnabled();
    };
    part->setCurrentIndex(roller);
    limit->setText("0.5");
    QString err;
    if (missingFixtureDiameter()) {
        test(!calculate->isEnabled() && !locate->isEnabled() && issue->text().contains("检查外径") &&
             panel->save(folder.filePath("25-xyz.csv"),true,err) && !panel->save(folder.filePath("25-surface.csv"),false,err),
             "25 未指定检查尺寸时仍可导出中心线",issue->text()+err);
        shot("press-missing");
    } else {
        calculate->click();
        part->setCurrentIndex(part->findText("顶杆",Qt::MatchContains));
        const bool clean=complete() && !locate->isEnabled() && readout->text().isEmpty();
        test(clean,"25 切换零件时作废进行中的检查",readout->text()+issue->text());
        part->setCurrentIndex(roller);
        calculate->click();
        const bool checked=complete() && locate->isEnabled() && first->isEnabled();
        const bool exported=checked && panel->save(folder.filePath("25-surface.csv"),false,err) &&
                                panel->save(folder.filePath("25-xyz.csv"),true,err);
        test(exported,"25 压头最小净距和首次接近",readout->text()+" "+issue->text()+" "+err);
        if (!exported) return;
        QFile output(folder.filePath("25-surface.csv"));
        if (!output.open(QIODevice::ReadOnly)) {test(false,"25 事件表","文件无法打开");return;}
        const auto data=QString::fromUtf8(output.readAll()).split('\n');
        const auto headings=data.value(0).split(',');
        const auto minimum=data.value(1).split(',');
        const auto onset=data.value(2).split(',');
        const int time=headings.indexOf("时间(s)"),dist=headings.indexOf("表面净距(mm)");
        const auto seconds=onset.value(time).toDouble();
        const auto gap=onset.value(dist).toDouble();
        const auto z=onset.value(headings.indexOf("零件表面Z(mm)")).toDouble();
        const double gmin=minimum.value(dist).toDouble(),tmin=minimum.value(time).toDouble();
        const bool enlarged=diameterFixture()=="inspect";
        const double start=enlarged?.01472653:.018;
        const double minimumGap=enlarged?-.440762:-.140762;
        test(std::abs(seconds-start)<(enlarged?.000005:.001) && gap>.49 && gap<=.50001 && std::abs(z-(40.-(enlarged?2.3:2.)-.5))<.02 &&
             tmin>.035 && tmin<.058 && std::abs(gmin-minimumGap)<.02,
             "25 帧间阈值、最小净距与三维高度",QString("t %1 s  g %2 mm  Z %3 mm  min %4 mm @ %5 s")
             .arg(seconds,0,'g',9).arg(gap).arg(z).arg(gmin,0,'g',9).arg(tmin));
        first->click();wait(140);
        shot("press-first");
        locate->click();wait(140);
        shot("press-min");
    }
    // 曲线导出和净距表来自独立计算，按实际求解步逐项核对。
    auto* q=owner->findChild<QComboBox*>("mxCableStudyQuantity");
    if (!q) {test(false,"25 接触量导出","未找到物理量");return;}
    mode->setCurrentIndex(0);
    for (bool load : {true,false}) {
        const auto key=load?"CableContactNormal":"CableContactDepth";
        const auto path=folder.filePath(load?"25-force.csv":"25-depth.csv");
        const int index=q->findData(key);
        if (index>=0) q->setCurrentIndex(index);
        wait(100);
        QFile saved(path);
        const bool ready=index>=0 && panel->save(path,false,err) && saved.open(QIODevice::ReadOnly);
        const auto rows=ready ? QString::fromUtf8(saved.readAll()).trimmed().split('\n') : QStringList{};
        const auto head=rows.value(0).split(',');
        const int valueColumn=head.indexOf("数值"),timeColumn=head.indexOf("时间(s)");
        const int unitColumn=head.indexOf("单位");
        bool ok=valueColumn>=0 && timeColumn>=0 && unitColumn>=0 && rows.size()==int(result.frames.size())+1;
        double peak=0.;
        for (int i=1;ok && i<rows.size();++i) {
            const auto fields=rows[i].split(',');
            bool vy=false,vt=false;
            const double y=fields.value(valueColumn).toDouble(&vy);
            const double t=fields.value(timeColumn).toDouble(&vt);
            ok=vy && vt && y>=0. && std::isfinite(y) && std::abs(t-result.frames.at(i-1).seconds)<1.e-10 &&
               fields.value(unitColumn)==(load?"N":"mm");
            peak=std::max(peak,y);
        }
        const bool range=load ? peak>1.39 && peak<1.42 : peak>.139 && peak<.142;
        test(ok && range,load?"25 法向接触力时程":"25 最大压入深度时程",
             QString("%1 帧  峰值 %2  %3 %4").arg(rows.size()-1).arg(peak,0,'g',10).arg(readout->text(),err));
        if (load && locate->isEnabled()) {locate->click();wait(140);shot("press-force");}
    }
}

template<class Wait,class Test,class Image,class Mark>
void verifyTwinCable(QWidget* root,const MotionOcc::RigidResult& result,const QDir& folder,
                     const QString& code,bool shifted,Wait wait,Test test,Image shot,Mark mark) {
    auto* owner=root?root->findChild<QWidget*>("motionCableStudy"):nullptr;
    auto* section=dynamic_cast<MechMainWindow::FoldSection*>(owner);
    MotionCableStudyPanel* panel=nullptr;
    if (section) for (auto* child:section->children())
        if (auto* p=dynamic_cast<MotionCableStudyPanel*>(child)) panel=p;
    test(section && panel && owner->isVisibleTo(root) && section->isExpanded(),code+" 线缆检查入口",
         QString("帧数 %1，截面 %2，批次 %3").arg(result.frames.size()).arg(result.flexBodies.size()).arg(result.runId));
    if (!section || !panel) return;
    auto* mode=owner->findChild<QComboBox*>("mxCableStudyMode");
    auto* cable=owner->findChild<QComboBox*>("mxCableStudySource");
    auto* other=owner->findChild<QComboBox*>("mxCableStudyOther");
    auto* quantity=owner->findChild<QComboBox*>("mxCableStudyQuantity");
    auto* limit=owner->findChild<QLineEdit*>("mxCableGapLimit");
    auto* calculate=owner->findChild<QPushButton*>("mxCableGapRun");
    auto* locate=owner->findChild<QPushButton*>("mxCableStudyLocate");
    auto* first=owner->findChild<QPushButton*>("mxCableGapFirst");
    auto* keep=owner->findChild<QPushButton*>("mxCableStudyKeep");
    auto* forget=owner->findChild<QPushButton*>("mxCableStudyClear");
    auto* readout=owner->findChild<QLabel*>("mxCableStudyReading");
    auto* delta=owner->findChild<QLabel*>("mxCableStudyDelta");
    auto* issue=owner->findChild<QLabel*>("mxCableStudyIssue");
    if (!mode || !cable || !other || !quantity || !limit || !calculate || !locate || !first ||
        !keep || !forget || !readout || !delta || !issue || cable->count()!=2) {
        test(false,code+" 操作行","未找到两条线缆或完整操作行");return;
    }
    section->setExpanded(true);
    wait(280);
    auto reveal=[&] {
        for (auto* w=owner->parentWidget(); w; w=w->parentWidget())
            if (auto* a=qobject_cast<QScrollArea*>(w)) {a->ensureWidgetVisible(owner,2,2);break;}
        wait(95);
    };
    auto inside=[&] {
        if (owner->height()>owner->fontMetrics().lineSpacing()*45) return false;
        for (auto* label : {readout,delta,issue}) {
            if (!label->isVisibleTo(owner) || label->text().isEmpty()) continue;
            const auto lines=label->text().count('\n')+1;
            const auto y=label->mapTo(owner,QPoint()).y();
            if (y<0 || y+label->height()>owner->height()+1 ||
                label->height()<label->heightForWidth(label->width()) ||
                label->height()<lines*label->fontMetrics().lineSpacing()) return false;
        }
        for (auto* w:owner->findChildren<QWidget*>()) if (w->isVisibleTo(owner) &&
            (qobject_cast<QComboBox*>(w) || qobject_cast<QPushButton*>(w) || qobject_cast<QLineEdit*>(w))) {
            const auto x=w->mapTo(owner,QPoint()).x();
            if (x<0 || x+w->width()>owner->width()+1 || w->width()<10 || w->height()<10) return false;
        }
        return true;
    };
    mode->setCurrentIndex(0);
    cable->setCurrentIndex(cable->findData(0));
    quantity->setCurrentIndex(quantity->findData("PeakCurvature"));
    wait(70);
    QString error;
    const auto file=[&](const char* name){return folder.filePath(code+"-"+name+".csv");};
    bool signalsOk=issue->text().isEmpty() && readout->text().contains("53.05") && readout->text().contains("超限") &&
        panel->save(file("bend"),false,error) && panel->save(file("xyz"),true,error);
    test(signalsOk && inside(),code+" 最小半径、逐帧时程和中心线",readout->text()+" "+error+issue->text());
    quantity->setCurrentIndex(quantity->findData("ClampForce"));
    locate->click();reveal();
    test(quantity->currentData()=="ClampForce" && readout->text().contains(" N") && locate->isEnabled() &&
        panel->save(file("clamp"),false,error),code+" 夹具合力定位",readout->text()+" "+error);
    shot("load");
    cable->setCurrentIndex(cable->findData(1));
    const bool otherSaved=panel->save(file("xyz-other"),true,error);
    test(otherSaved,code+" 后侧中心线导出",error);
    cable->setCurrentIndex(cable->findData(0));
    mode->setCurrentIndex(1);
    other->setCurrentIndex(other->findData(1));
    if (missingFixtureDiameter()) {
        test(!calculate->isEnabled() && !locate->isEnabled() && issue->text().contains("检查外径")
             && !panel->save(file("gap"),false,error) && inside(),code+" 缺检查外径时停用净距",issue->text()+error);
        reveal();shot("missing");return;
    }
    const bool enlarged=diameterFixture()=="inspect";
    const QString minimumText=enlarged?(shifted?"8.268":"-0.732"):(shifted?"9.268":"0.268");
    limit->setText("-1");calculate->click();wait(50);
    test(!issue->text().isEmpty() && !locate->isEnabled(),code+" 拒绝负的净距阈值",issue->text());
    limit->setText("4 N");
    limit->setModified(true);
    QFocusEvent leave(QEvent::FocusOut,Qt::MouseFocusReason);
    QApplication::sendEvent(limit,&leave);
    calculate->click();wait(90);
    test(!issue->text().isEmpty() && !locate->isEnabled() && limit->text().contains("N"),
         code+" 失焦保留量纲错误并阻止计算",issue->text()+" "+limit->text());
    limit->setText("4e-3 m");
    limit->setModified(true);
    QKeyEvent enter(QEvent::KeyPress,Qt::Key_Return,Qt::NoModifier);
    QApplication::sendEvent(limit,&enter);wait(55);
    test(std::abs(limit->text().toDouble()-4.)<1.e-12,code+" 回车换算净距",limit->text());
    auto check=[&] {
        calculate->click();
        QElapsedTimer elapsed;elapsed.start();
        while (!calculate->isEnabled() && elapsed.elapsed()<30000)wait(25);
        wait(95);
        return calculate->isEnabled() && locate->isEnabled() && issue->text().isEmpty();
    };
    limit->setText("0.004 m");
    const bool finished=check();
    const QString outcome=readout->text();
    test(finished && std::abs(limit->text().toDouble()-4.)<1.e-12 &&
         inside() && outcome.contains(minimumText) &&
         (shifted?outcome.contains("未达到"):outcome.contains("首次达到")) && first->isEnabled()!=shifted,
         code+" 双线运动净距",outcome+" "+issue->text());
    if (!finished) return;
    locate->click();reveal();
    bool marks=mark(false);
    test(marks,code+" 定位最小净距",QString("面板宽 %1").arg(section->width()));
    test(panel->save(file("gap"),false,error),code+" 双线净距与位置导出",error);
    if (!shifted) {
        first->click();wait(150);
        test(mark(true) && readout->text().contains("4.000 mm") && readout->text().contains(minimumText+" mm") && inside(),
                 code+" 首次达到阈值的表面位置与两个时刻的净距",readout->text());
        keep->click();wait(70);
        test(keep->isEnabled() && delta->text().contains("已设为基准"),code+" 保存内孔基准",delta->text());
    } else {
        test(delta->isVisibleTo(owner) && delta->text().contains("+9.000"),code+" 外孔对比内孔",delta->text());
    }
    reveal();
    shot("gap");
    if (shifted) {forget->click();wait(40);}
    other->setCurrentIndex(other->findData(0));
    wait(55);
    test(!locate->isEnabled() && !mark(!shifted) && readout->text().isEmpty(),code+" 切换对象清除定位与读数",readout->text());
    const bool own=check() && readout->text().contains("未达到") && panel->save(file("self"),false,error);
    cable->setCurrentIndex(cable->findData(1));
    const bool followsSelf=other->currentIndex()==0 && other->currentData().toInt()==1;
    cable->setCurrentIndex(cable->findData(0));
    MotionOcc::CableStudy::Inspection lo,hi;
    hi.result.minimum.gapMm=hi.result.lowerMm=.0004;
    lo.result.minimum.gapMm=lo.result.lowerMm=0.;
    const bool micro=MotionOcc::CableStudy::gapDifference(lo,hi)=="+0.4 μm" &&
        MotionOcc::CableStudy::gapDifference(hi,lo)=="-0.4 μm" && MotionOcc::CableStudy::gapText(-.0004)=="-0.4 μm";
    test(own && followsSelf && other->currentIndex()==0 && micro,
         code+" 自身非相邻段、切换线缆与微米读数",MotionOcc::CableStudy::gapDifference(hi,lo)+" "+error+issue->text());
    auto* carrier=owner->findChild<QComboBox*>("mxCableStudyCarrier");
    auto* part=owner->findChild<QComboBox*>("mxCableStudyPart");
    if (!carrier || !part || mode->count()<3) {
        test(false,code+" 零件表面入口","缺少运动体或零件选择");return;
    }
    mode->setCurrentIndex(2);wait(40);
    const auto surface=[&](int id,const QString& name,const QString& expected,const char* tab) {
        carrier->setCurrentIndex(carrier->findData(id));
        int index=part->findText(name,Qt::MatchContains);
        QStringList list;
        for (int k=0;k<part->count();++k) list<<part->itemText(k);
        const bool found=index>=0 && carrier->currentData().toInt()==id && part->count()==(id==0?10:7);
        part->setCurrentIndex(index);
        limit->setText(id?"24":"4");
        const bool done=found && check();
        const auto text=readout->text();
        const bool ok=done && inside() && !delta->text().contains("当前结果已设为基准") &&
                text.contains(expected) && text.contains(id?"首次达到":"未达到") &&
                panel->save(file(tab),false,error);
        test(ok,code+" 零件表面 "+name,text+" "+issue->text()+" "+error+" "+list.join(","));
        if (done) {
            locate->click();reveal();
            shot(tab);
        }
    };
    // 端点 Z 为 37。底板和座板上表面高度分别是 0、11。
    surface(0,"安装底板",enlarged?"33.500":"34.500","base");
    surface(1,"移动端座板",enlarged?"22.500":"23.500","seat");
}
} // namespace MxMotionExt
