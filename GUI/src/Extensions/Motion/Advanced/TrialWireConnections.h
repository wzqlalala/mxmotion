#pragma once
#pragma execution_character_set("utf-8")
#include "TrialCableDynamics.h"
#include "NativeCableHarnessExport.h"
#include "NativeCableGuideFile.h"
#include <QAbstractButton>
#include <QCheckBox>
#include <QFile>
#include <QJsonDocument>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QPointer>
#include <QScrollArea>
#include <QToolTip>

namespace MxMotionExt::TrialWires {
namespace H=MotionOcc::Harness;
namespace Study=MotionOcc::CableStudy;
using MotionOcc::RigidResult;
using MotionOcc::NativeMotionDocument;

template<class Test>
bool output(const RigidResult& r,const NativeMotionDocument& doc,bool branches,
            const QString& variant,const QDir& out,Test test) {
    bool valid=true;
    auto expect=[&](bool ok,const QString& item,const QString& notes=QString()) {
        test(ok,item,notes);valid=valid && ok;
    };
    QString why;
    const std::size_t count=(branches?650:800)*(variant=="half"?2:1)+1;
    expect(r.complete() && r.frames.size()==count,"运动全程及帧数",
        QString("%1 / %2 帧").arg(r.frames.size()).arg(count));
    if (r.frames.empty()) return false;
    const auto prefix=variant.isEmpty()?QStringLiteral("base"):variant;
    int n=branches?4:2;
    for (int id=0;id<n;++id) {
        Study::Path path;
        const auto number=QString::number(id);
        const bool ok=Study::readPath(r,doc,id,path,why,false) &&
            Study::exportPath(out.filePath(prefix+"-path-"+number+".csv"),path,why);
        expect(ok,"线缆 "+number+" 全程节点与时刻",why);
        const bool carries=branches?id>=2:(id==0 && variant!="off");
        const auto name=out.filePath(prefix+"-"+number+".csv");
        bool saved=H::exportCsv(name,r,id,why);
        expect(carries?saved:(!saved && !QFileInfo::exists(name)),"线缆 "+number+" 归属通道与整组导出",why);
    }
    auto column=[&](int id,const QString& key,int dim=1)->const double* {
        const auto* c=Study::column(r,id,key);
        return c && c->components==dim && c->values.size()==dim*r.frames.size()?c->values.data():nullptr;
    };
    const auto peak=[&](int id,const QString& key) {
        const auto* p=column(id,key,3);
        if (!p) return -1.;
        double result=0.;
        for (std::size_t i=0;i<r.frames.size();++i)
            result=std::max(result,std::hypot(p[3*i],std::hypot(p[3*i+1],p[3*i+2])));
        return result;
    };
    auto maxValue=[&](int id,const QString& key) {
        const auto* p=column(id,key);
        return p?*std::max_element(p,p+r.frames.size()):-1.;
    };
    if (branches) {
        for (int id:{2,3}) {
            const double error=maxValue(id,"BranchError");
            const double force=peak(id,"BranchForce");
            const auto* target=column(id,"BranchTarget");
            expect(error>=0. && error<1.e-4 && target && *target==id-2 && force>1.e-6,
                QString("支线 %1 分叉位置及力").arg(id),QString("最大误差 %1 mm，峰值 %2 N").arg(error).arg(force,0,'g',11));
        }
        const auto* travel=column(2,"GuideTravel_1");
        const bool sliding=variant!="pivot";
        const auto* axis=column(2,"GuideAxis_1",3);
        const auto f=peak(2,"GuideForce_1");
        const auto err=maxValue(2,"GuideError_1");
        expect((sliding?(travel && axis && maxValue(2,"GuideTravel_1")>0.):!travel) && f>0. && err>=0. && err<1.e-4,
            "随体夹具运动及反力",QString("位置偏差 %1 mm，受力峰值 %2 N，正向最大滑程 %3 mm")
            .arg(err).arg(f,0,'g',11).arg(travel?QString::number(maxValue(2,"GuideTravel_1"),'g',11):"无滑动自由度"));
    } else if (variant!="off") {
        const auto* a=column(0,"PairForce_1",3);
        const auto* b=column(0,"PairOtherForce_1",3);
        const auto* gap=column(0,"PairGap_1");
        const auto* normal=column(0,"PairNormal_1");
        const auto* loss=column(0,"PairLoss_1");
        const auto* tangential=column(0,"PairFriction_1");
        const auto* target=column(0,"PairTarget_1");
        if (!a || !b || !gap || !normal || !loss || !tangential || !target) {
            expect(false,"缺少交叉线接触通道",{});return false;
        }
        double imbalance=0.,clearForce=0.,bad=0.;
        const auto m=r.frames.size();
        for (std::size_t i=0;i<m;++i) {
            bad=std::max({bad,-normal[i],-loss[i],std::abs(target[i]-1.)});
            for (int k=0;k<3;++k) imbalance=std::max(imbalance,std::abs(a[3*i+k]+b[3*i+k]));
            if (gap[i]>=0.) clearForce=std::max(clearForce,normal[i]+tangential[i]);
        }
        const double fn=maxValue(0,"PairNormal_1"),ft=maxValue(0,"PairFriction_1");
        expect(bad<1.e-10 && imbalance<1.e-10 && clearForce<1.e-10 && gap[0]>0. && gap[m-1]>0. && fn>0.
            && (variant=="smooth"?ft==0.:ft>0.),"接近、受压、分离及两侧受力",
            QString("法向 %1 N，切向 %2 N，合力误差 %3 N，分离残力 %4 N")
            .arg(fn,0,'g',11).arg(ft,0,'g',11).arg(imbalance).arg(clearForce));
    } else expect(!column(0,"PairNormal_1") && !column(0,"PairForce_1",3),"停用接触不装配该载荷");
    return valid;
}

template<class Wait,class Test,class Shot,class Read,class Open,class Close,class History>
bool edit(QWidget* host,const QDir& out,bool branches,Wait wait,Test test,Shot shot,Read read,Open open,Close close,History history) {
    const int id=branches?2:0;
    bool ok=true;
    auto check=[&](bool pass,const QString& label,const QString& why=QString()){
        test(pass,label,why);ok=ok && pass;return pass;
    };
    const auto before=read(id),sibling=read(1);
    auto reveal=[&](const QString& key)->QWidget* {
        for (auto* w:host->findChildren<QWidget*>(key)) {
            bool shown=false;
            for (auto* p=w->parentWidget();p;p=p->parentWidget()) {
                if (auto* f=dynamic_cast<MechMainWindow::FoldSection*>(p)) {
                    if (f->isVisible()) {f->setExpanded(true);shown=true;}
                    break;
                }
            }
            if (!shown) continue;
            wait(130);
            for (auto* p=w->parentWidget();p;p=p->parentWidget()) {
                if (auto* area=qobject_cast<QScrollArea*>(p)) {
                    area->ensureWidgetVisible(w,4,60);break;
                }
            }
            wait(110);
            if (w->isVisible() && w->isEnabled() && w->visibleRegion().contains(w->rect().center())) return w;
        }
        return nullptr;
    };
    auto box=[&](const QString& name){return qobject_cast<QComboBox*>(reveal("mxCable"+name));};
    auto press=[&](const QString& key){
        auto* w=reveal("mxCable"+key);
        if (!w) {check(false,"可操作控件 "+key);shot("lost-"+key);return false;}
        QPoint point=w->rect().center();
        if (qobject_cast<QCheckBox*>(w)) point.setX(8);
        const auto global=w->mapToGlobal(point);
        auto* target=host->childAt(host->mapFromGlobal(global));
        if (!target || (target!=w && !w->isAncestorOf(target))) {
            check(false,"控件命中 "+key);shot("miss-"+key);return false;
        }
        QPointer<QWidget> guard(target);
        for (auto type:{QEvent::MouseButtonPress,QEvent::MouseButtonRelease}) {
            if (!guard) return false;
            QMouseEvent event(type,target->mapFromGlobal(global),global,Qt::LeftButton,
                type==QEvent::MouseButtonPress?Qt::LeftButton:Qt::NoButton,Qt::NoModifier);
            QApplication::sendEvent(target,&event);
        }
        wait(230);QToolTip::hideText();
        return true;
    };
    auto reopen=[&]{close();wait(120);open(id);wait(240);};
    auto cycle=[&](const QJsonObject& changed) {
        close();wait(130);
        const bool undone=history(false);wait(180);
        const bool restored=undone && read(id)==before;
        const bool again=history(true);wait(180);
        const bool redone=again && read(id)==changed && read(1)==sibling;
        const bool reset=history(false);wait(180);
        return check(restored && redone && reset && read(id)==before,"撤销、重做与恢复",
            QString("撤销 %1 重做 %2 恢复 %3").arg(restored).arg(redone).arg(reset));
    };
    reopen();
    if (before.value("contactMethod")=="Distributed") {
        const auto find=[&](const QString& key) {
            for (auto name:{QString("native_"),QString("mxCable_")}) {
                if (auto* w=reveal(name+key)) return w;
            }
            return static_cast<QWidget*>(nullptr);
        };
        auto method=[&]{return qobject_cast<QComboBox*>(find("contactMethod"));};
        auto editor=[&](const char* key){return qobject_cast<QLineEdit*>(find(key));};
        auto* list=method();
        auto* gap=editor("contactMaxSpacing");
        auto* k=editor("contactLineStiffness");
        auto* damping=editor("contactLineDamping");
        shot("38-settings");
        if (!check(list && gap && k && damping && list->currentData()=="Distributed" &&
                   list->count()==2 && !editor("contactStiffness"),"沿线接触参数可见")) return false;
        list->setCurrentIndex(list->findData("Node"));wait(260);
        auto node=before;node["contactMethod"]="Node";
        if (!check(read(id)==node && editor("contactStiffness") && !editor("contactLineStiffness"),
            "切换方式不换算点刚度和线刚度")) return false;
        shot("38-node");
        if (!cycle(node)) return false;
        reopen();
        const auto setValue=[&](const char* key,const QString& text) {
            auto* e=editor(key);
            if (!e) return false;
            QPointer<QLineEdit> box(e);
            e->setFocus(Qt::MouseFocusReason);wait(70);e->selectAll();
            auto send=[&](int key,const QString& value){
                for (auto type:{QEvent::KeyPress,QEvent::KeyRelease}) {
                    if (!box) break;
                    QKeyEvent event(type,key,Qt::NoModifier,value);
                    QApplication::sendEvent(box,&event);
                }
            };
            for (QChar ch:text) send(ch.unicode(),QString(ch));
            wait(80);send(Qt::Key_Return,QStringLiteral("\r"));wait(220);
            return true;
        };
        const bool wrote=setValue("contactMaxSpacing","0.0125");
        const auto smaller=read(id);
        if (!check(wrote && smaller.value("contactMaxSpacing").toDouble()==.0125 &&
            smaller.value("contactLineStiffness")==before.value("contactLineStiffness"),
            "最大间距独立修改",QString::number(smaller.value("contactMaxSpacing").toDouble(), 'g',12)) ||
            !cycle(smaller)) return false;
        reopen();
        const bool adjusted=setValue("contactLineStiffness","3.25");
        const auto stiffness=read(id);
        if (!check(adjusted && stiffness.value("contactLineStiffness").toDouble()==3.25 &&
            stiffness.value("contactStiffness")==before.value("contactStiffness"),
            "单位长度刚度独立修改",QString::number(stiffness.value("contactLineStiffness").toDouble(), 'g',12)) ||
            !cycle(stiffness)) return false;
        reopen();
        const bool damped=setValue("contactLineDamping","0.005");
        const auto damp=read(id);
        if (!check(damped && damp.value("contactLineDamping").toDouble()==.005 &&
            damp.value("contactDamping")==before.value("contactDamping") && editor("contactDampingDepth"),
            "单位长度阻尼与过渡深度",QString::number(damp.value("contactLineDamping").toDouble(), 'g',12)) ||
            !cycle(damp)) return false;
        return ok;
    }
    if (branches) {
        auto* main=box("Branch"),*node=box("BranchNode"),*kind=box("BranchType");
        shot("33-branch");
        if (!check(main && node && kind && main->currentData().toInt()==0 && node->currentData().toInt()==16,
            "主线及分支节点")) return false;
        kind->setCurrentIndex(kind->findData("Weld"));wait(80);
        reopen();
        if (!check(read(id)==before,"取消未应用的支线修改")) return false;
        if (!press("BranchRemove")) return false;
        auto changed=before;changed.remove("harnessBranch");
        if (!check(read(id)==changed,"解除支线保留材料与其他位置")) return false;
        auto* parent=box("Branch");
        if (!parent) return false;
        parent->setCurrentIndex(parent->findData(0));wait(110);
        node=box("BranchNode");
        if (!check(node && node->currentData().toInt()==16,"自动选择最近可用主线节点")) return false;
        if (!press("BranchApply") || !check(read(id)==before,"支线重新对齐与连接")) return false;
        auto* guide=box("Guide"),*mode=box("GuideMode"),*station=box("GuideNode");
        shot("33-guide");
        if (!check(guide && mode && station && station->currentData().toInt()==12 &&
            mode->currentData()=="Slide","读取导向夹具")) return false;
        auto g=before.value("harnessGuides").toArray().first().toObject();
        const auto path=out.filePath("fixture.mxclip.json");
        QJsonObject settings;
        const bool file=H::saveGuide(path,g).isEmpty() && H::loadGuide(path,settings).isEmpty() &&
            !settings.contains("bodyId") && !settings.contains("node") && settings.value("axis")==g.value("axis");
        check(file,"夹具文件不携带支承和节点绑定");
        mode->setCurrentIndex(mode->findData("Pivot"));wait(130);
        if (!press("GuideApply")) return false;
        g["mode"]="Pivot";g.remove("axis");
        auto expected=before;expected["harnessGuides"]=QJsonArray{g};
        if (!check(read(id)==expected,"随体直线导向改为铰接")) return false;
        if (!cycle(expected)) return false;
        reopen();
        if (!press("GuideRemove")) return false;
        changed=before;changed.remove("harnessGuides");
        if (!check(read(id)==changed,"单独移除导向夹具") || !cycle(changed)) return false;
    } else {
        auto* pairs=box("InterContact"),*other=box("PairOther");
        if (!check(pairs && other && other->currentData().toInt()==1,"读取配对线")) return false;
        shot("34-contact");
        if (!press("PairEnabled")) return false;
        reopen();
        if (!check(read(id)==before,"取消未应用的开关修改")) return false;
        if (!press("PairEnabled") || !press("PairApply")) return false;
        auto reduced=before;
        auto pair=reduced.value("cableContacts").toArray().first().toObject();
        pair["enabled"]=false;
        reduced["cableContacts"]=QJsonArray{pair};
        if (!check(read(id)==reduced,"停用接触保留参数") || !cycle(reduced)) return false;
        reopen();
        pairs=box("InterContact");
        if (!pairs) return false;
        pairs->setCurrentIndex(pairs->findData(-1));wait(90);
        if (!press("PairApply")) return false;
        auto* label=qobject_cast<QLabel*>(reveal("mxCablePairNote"));
        if (!check(read(id)==before && label && label->text().contains("重复"),"重复接触不落库")) return false;
        shot("34-duplicate");
        pairs->setCurrentIndex(pairs->findData(0));wait(120);
        if (!press("PairRemove")) return false;
        reduced=before;reduced.remove("cableContacts");
        if (!check(read(id)==reduced,"移除接触") || !cycle(reduced)) return false;
    }
    close();wait(100);
    return ok && read(id)==before && read(1)==sibling;
}

template<class Panel,class Wait,class Test,class Shot>
bool results(QWidget* host,Panel panel,bool branches,const QDir& out,Wait wait,Test test,Shot shot) {
    bool triggered=false;
    for (auto* w:host->findChildren<QToolButton*>()) if (w->property("mxActionId")=="mxRouteCableInspection" && w->isEnabled()) {
        w->click();triggered=true;break;
    }
    wait(500);
    QWidget* root=panel();
    auto box=[&](const char* key){return root?root->findChild<QComboBox*>(key):nullptr;};
    auto button=[&](const char* key){return root?root->findChild<QPushButton*>(key):nullptr;};
    auto* mode=box("mxCableStudyMode");
    auto* source=box("mxCableStudySource");
    auto* quantity=box("mxCableStudyQuantity");
    auto* item=box("mxCableHarnessIndex");
    auto* value=box("mxCableHarnessField");
    auto* axis=box("mxCableStudyAxis");
    auto* go=button("mxCableStudyLocate");
    auto* full=button("mxCableHarnessExport");
    auto* title=root?root->findChild<QLabel*>("mxCableStudyReading"):nullptr;
    auto* owner=root?root->findChild<QWidget*>("motionCableStudy"):nullptr;
    MotionCableStudyPanel* study=nullptr;
    if (owner) for (auto* c:owner->children()) if (auto* p=dynamic_cast<MotionCableStudyPanel*>(c)) study=p;
    const bool ready=triggered && mode && mode->currentIndex()==0 && source && quantity && item && value && axis && go && title && full && study;
    test(ready,"线束结果检查入口",QString("触发 %1 面板 %2").arg(triggered).arg(root!=nullptr));
    if (!ready) {shot("result-missing");return false;}
    const auto choose=[&](QComboBox* w,const QVariant& data) {
        const int i=w->findData(data);
        if (i<0) return false;
        w->setCurrentIndex(i);wait(80);
        return w->currentIndex()==i;
    };
    const auto examine=[&](const QString& group,const QString& key,bool vector) {
        QString err;
        const bool selected=choose(quantity,group) && choose(item,1) && choose(value,key) &&
            (!vector || choose(axis,-1));
        const bool ok=selected && value->isVisible() && go->isEnabled() && axis->isVisible()==vector &&
            full->isVisible() && full->isEnabled() && study->save(out.filePath(key+".csv"),false,err);
        if (ok) {go->click();wait(240);}
        for (auto* p=value->parentWidget();p;p=p->parentWidget()) if (auto* area=qobject_cast<QScrollArea*>(p)) {
            area->ensureWidgetVisible(value,5,65);break;
        }
        wait(130);shot("study-"+key);
        test(ok,"检查、定位和选定量导出 "+key,QString("%1 %2 %3 %4").arg(quantity->currentText(),
            value->currentText(),title->text().simplified(),err));
        return ok;
    };
    if (!choose(source,branches?2:0)) {test(false,"线束结果对象",QString());return false;}
    const bool channels=branches?(examine("Branch","BranchForce",true) && examine("Guide","GuideTravel_1",false) &&
             examine("Guide","GuideForce_1",true)):
             (examine("Pair","PairGap_1",false) && examine("Pair","PairNormal_1",false) &&
              examine("Pair","PairForce_1",true));
    if (!channels || branches) return channels;
    mode->setCurrentIndex(1);wait(120);
    auto* second=root->findChild<QComboBox*>("mxCableStudyOther");
    auto* limit=root->findChild<QLineEdit*>("mxCableGapLimit");
    auto* run=button("mxCableGapRun");
    auto* plot=button("mxCableGapPlot");
    if (!second || !limit || !run || !plot) return false;
    const auto inspect=[&](int id,const QString& tag) {
        if (!choose(second,id)) return false;
        limit->setText("0 mm");wait(140);
        if (!run->isEnabled()) return false;
        run->click();wait(100);
        QElapsedTimer watch;watch.start();
        while (!run->isEnabled() && watch.elapsed()<90000) wait(100);
        QString error;
        const bool ok=plot->isEnabled() && study->saveGapFrames(out.filePath(tag+"-gap-series.csv"),error);
        if (ok) {
            plot->click();wait(180);go->click();wait(140);
            shot("study-"+tag+"-gap");plot->click();wait(150);
        }
        test(ok,"实算净距时程 "+tag,title->text().simplified()+" "+error);
        return ok;
    };
    return inspect(1,"pair") && inspect(0,"self");
}
} // namespace MxMotionExt::TrialWires
