#pragma once
#pragma execution_character_set("utf-8")

#include "NativeCableDynamics.h"
#include "MotionWorkbench/MotionCableStudyPanel.h"
#include <QToolButton>
#include <QScrollArea>
#include <QElapsedTimer>

namespace MxMotionExt::TrialHarness {
inline QString shortStroke() {
    return QStringLiteral("step(t,0.10[s],0[deg],0.36[s],6[deg])-step(t,0.44[s],0[deg],0.84[s],12[deg])"
                          "+step(t,0.92[s],0[deg],1.18[s],6[deg])");
}
inline bool verify(const MotionOcc::RigidResult& r,bool reduced,QString& detail) {
    namespace Field=MotionOcc::CableField;
    const auto v=Field::read(r,0),other=Field::read(r,1);
    Field::History h(0.),g(0.);
    if (!r.complete() || !Field::validate(v,r) || !Field::validate(other,r) ||
        v.count!=32 || v.frames!=651 || v.limit!=84. || other.count!=32 || other.limit!=66. ||
        !v.history(r,h) || !other.history(r,g)) {
        detail+=" 线束分段数据不完整";
        return false;
    }
    MotionOcc::CableClearance::Series nodes;
    QString gapError;
    if (!MotionOcc::CableStudy::solverPath(r,0,nodes,gapError) || nodes.size()!=651 ||
        nodes.front().points.size()!=33 || nodes.front().radiusMm!=7. ||
        std::abs(nodes.front().points.front()[0]-205.)>1.e-7 ||
        std::abs(nodes.front().points.back()[0]-511.)>1.e-7) {
        detail+=" 求解节点或检查半径不符 "+gapError;
        return false;
    }
    const auto channel=[&](const QString& type,const QString& key,int n)->const double* {
        for (const auto& c:r.channels)
            if (c.sourceType==type && c.sourceId==0 && c.variable==key && c.components==n &&
                c.values.size()==r.frames.size()*n) return c.values.data();
        return nullptr;
    };
    const auto* theta=channel("joints","Coordinate",1);
    const auto* force=channel("flexibleCables","ClampForceI",3);
    const auto* radius=channel("flexibleCables","MinBendRadius",1);
    const auto* point=channel("flexibleCables","BendPoint",3);
    if (!theta || !force || !point || !radius) return false;
    double peak=0.;
    for (int f=0;f<v.frames;++f) {
        const auto* a=force+3*f;
        peak=std::max(peak,std::sqrt(a[0]*a[0]+a[1]*a[1]+a[2]*a[2]));
        const auto* row=v.row(Field::Curvature,f);
        const auto e=int(std::max_element(row,row+v.count)-row);
        if (std::abs(radius[f]*row[e]-1.)>1.e-7) return false;
        for (int k=0;k<3;++k) if (std::abs(v.get(Field::Column(Field::X+k),f,e)-point[3*f+k])>1.e-6) return false;
    }
    const double angle=reduced?6.:10.;
    detail+=QString("  最小半径 %1 mm，首端峰值 %2 N，超限 %3 帧").arg(1./h.peakPerMm,0,'f',4)
        .arg(peak,0,'f',3).arg(h.overFrames);
    return std::abs(theta[180]-angle)<1.e-6 && std::abs(theta[420]+angle)<1.e-6 && std::abs(theta[650])<1.e-6 &&
           h.overFrames==(reduced?0:77) && !g.overFrames && std::abs(h.peakTimeS-(reduced?.84:.364))<1.e-7 &&
           std::abs(1./h.peakPerMm-(reduced?93.75452:75.648796))<.01 &&
           std::abs(peak-(reduced?73.45977:233.89166))<.08;
}
inline bool verifyUpdated(const MotionOcc::RigidResult& r,const QDir& folder,QString& info,const QJsonObject& line={}) {
    namespace Routes=MotionOcc::CableArchStudy;
    Routes::Evaluation data;
    if (!Routes::measure(r,0,data,line) || !data.withinLimit() || data.bends.frames!=651) return false;
    if (!MotionOcc::CableField::exportCsv(r,0,folder.filePath("31-after.csv"),info)) return false;
    const double minimum=1./data.bends.peakPerMm;
    info=QString("最小半径 %1 mm  夹具峰值 %2 N  长度 %3 mm").arg(minimum).arg(data.forceN).arg(data.lengthMm);
    return std::abs(minimum-98.847368)<.01 && std::abs(data.lengthMm-369.136959)<.005 &&
           std::abs(data.forceN-141.49016)<.05 && std::abs(data.bends.peakTimeS-.846)<1.e-8;
}

template<class Wait,class Test,class Shot>
bool verifyRadiusOwner(QWidget* root,Wait wait,Test test,Shot shot) {
    if (!root) return false;
    QLabel* reading=nullptr;
    for (auto* label:root->findChildren<QLabel*>("motionCableRadius")) {
        if (label->isVisible()) {reading=label;break;}
    }
    if (reading) {
        for (auto* parent=reading->parentWidget();parent;parent=parent->parentWidget()) {
            if (auto* area=qobject_cast<QScrollArea*>(parent)) {
                area->ensureWidgetVisible(reading,3,45);
                break;
            }
        }
        wait(110);
        shot("31-radius-scope");
    }
    const auto details=reading?reading->toolTip():QString();
    const auto value=reading?reading->text():QString();
    const bool owner=reading && reading->visibleRegion().contains(reading->rect().center()) &&
        value.contains("测控线束") && value.contains("最小半径") && value.contains("86.315") &&
        details.contains("动力线束") && details.contains("98.847") &&
        details.contains("测控线束") && details.contains("86.315") && details.contains("0.846 s");
    test(owner,"31 同屏最小半径可辨认所属线缆",value+"  "+details);
    return owner;
}

inline bool badInput() {
    namespace F=MotionOcc::CableField;
    MotionOcc::RigidResult archive;
    archive.frames.resize(2);
    archive.frames[1].seconds=1.;
    if (F::read(archive,0).valid()) return false;
    for (int i=F::Start;i<=F::Bending;++i) {
        const auto& d=F::description(i);
        std::vector<double> vals(2,i==F::End?10.:0.);
        archive.channels.push_back({"cableSegments",0,QString::fromLatin1(d.key),QString::fromUtf8(d.unit),1,vals});
    }
    const auto v=F::read(archive,0);
    if (!F::validate(v,archive) || v.supports(F::Quantity::Utilization) || v.supports(F::Quantity::TorsionalMoment)) return false;
    const auto contour=F::buildContour(archive,-10000,34,2);
    if (!contour.supports(41) || contour.supports(40) || F::buildContour(archive,-10000,35,2).elements) return false;
    archive.channels.push_back(archive.channels.back());
    if (F::read(archive,0).valid()) return false;
    archive.channels.pop_back();
    archive.frames[1].seconds=0.;
    if (F::validate(F::read(archive,0),archive)) return false;
    archive.frames[1].seconds=1.;
    archive.channels.front().unit="m";
    if (F::read(archive,0).valid()) return false;
    archive.channels.front().unit="mm";
    archive.channels.back().values.pop_back();
    return !F::read(archive,0).valid();
}

template<class Panel,class Wait,class Test,class Shot>
bool check(QWidget* window,Panel panel,Wait wait,Test test,Shot shot,const QDir& output) {
    test(badInput(),"31 旧归档、重复通道、单位、截面和缺帧检查",QString());
    bool opened=false;
    for (auto* b:window->findChildren<QToolButton*>()) if (b->property("mxActionId")=="mxRouteCableDynamics") {
        if (b->isEnabled() && !b->icon().isNull()) {b->click();opened=true;}
        break;
    }
    wait(460);
    QWidget* root=panel();
    auto combo=[&](const char* id){return root?root->findChild<QComboBox*>(id):nullptr;};
    auto button=[&](const char* id){return root?root->findChild<QPushButton*>(id):nullptr;};
    auto* mode=combo("mxCableStudyMode");
    auto* field=combo("mxCableDynamicField");
    auto* source=combo("mxCableStudySource");
    auto* global=combo("originalMotionFlexContour");
    auto* peak=button("mxCableStudyLocate");
    auto* first=button("mxCableGapFirst");
    auto* label=root?root->findChild<QLabel*>("mxCableStudyReading"):nullptr;
    auto* issue=root?root->findChild<QLabel*>("mxCableStudyIssue"):nullptr;
    auto detail=[&]{
        return QString("%1 / %2  %3  %4").arg(global?global->currentText():"",field?field->currentText():"",
            label?label->text().simplified():"",issue?issue->text():"");
    };
    shot("31-dynamics");
    const bool ok=opened && mode && mode->isVisible() && mode->currentIndex()==4 && source && source->count()==2 &&
        field && field->count()==4 && field->currentData().toInt()==40 && field->isVisible() && global &&
        global->currentData().toInt()==40 && label && label->text().contains("77 帧") && first && first->isEnabled() && peak;
    test(ok,"31 动态校核入口、场量和弯曲超限",detail());
    if (!ok) return false;
    auto* owner=root->findChild<QWidget*>("motionCableStudy");
    MotionCableStudyPanel* study=nullptr;
    if (owner) for (auto* child:owner->children())
        if (auto* p=dynamic_cast<MotionCableStudyPanel*>(child)) study=p;
    QString problem;
    const bool saved=study && study->save(output.filePath("31-segments.csv"),false,problem);
    test(saved,"31 从检查面板导出全部分段",problem);
    first->click();wait(220);
    shot("31-first");
    bool valid=label->toolTip().contains("0.326 s\n") || label->toolTip().startsWith("第 164 /");
    test(valid,"31 首次弯曲超限",label->toolTip().simplified());
    peak->click();wait(220);
    shot("31-peak");
    if (auto* focus=button("mxCableFrameLine")) {focus->click();wait(420);shot("31-local");}
    valid=valid && label->toolTip().startsWith("第 183 /") && label->text().contains("111.04%");
    test(label->toolTip().startsWith("第 183 /") && label->text().contains("111.04%"),"31 最大弯曲",detail());
    for (const int q:{41,42,43,40}) {
        field->setCurrentIndex(field->findData(q));wait(110);
        valid=valid && global->currentData().toInt()==q && label->isVisible();
        if (q==42) {peak->click();wait(120);shot("31-moment");}
    }
    if (auto* all=button("mxCableFrameScene")) {all->click();wait(360);}
    source->setCurrentIndex(1);wait(140);shot("31-signal");
    valid=valid && !first->isEnabled() && label->text().contains("未超限");
    test(valid,"31 分段云图切换和测控线束",detail());
    source->setCurrentIndex(0);wait(120);
    if (qEnvironmentVariable("MX_TRIAL_ARCH")=="1") {
        mode->setCurrentIndex(mode->findData("optimization"));wait(240);
        auto* run=button("mxArchRun");
        auto* choice=combo("mxArchChoice");
        auto* apply=button("mxArchApply");
        auto* info=root->findChild<QLabel*>("mxArchReport");
        auto describe=[&]{return info?info->text().simplified():QStringLiteral("无读数");};
        shot("31-search");
        const bool available=study && run && run->isVisible() && run->isEnabled() && choice && apply && info;
        test(available,"31 从已解工况启动余量优化",describe());
        if (!available) return false;
        auto finish=[&](int timeout){
            QElapsedTimer clock;clock.start();
            while (clock.elapsed()<timeout && (!run->isEnabled() || run->text()!="计算候选路径")) wait(90);
            return run->isEnabled() && run->text()=="计算候选路径";
        };
        run->click();wait(110);
        if (run->text()=="停止计算") run->click();
        const bool canceled=finish(12000) && describe().contains("已停止");
        test(canceled,"31 停止计算，保留原路径",describe());
        if (!canceled) return false;
        auto* threshold=root->findChild<QLineEdit*>("mxCableGapLimit");
        if (!threshold || !threshold->isVisible()) {
            test(false,"31 余量优化共用净距阈值",QString());return false;
        }
        if (qEnvironmentVariable("MX_TRIAL_ARCH_GAP")=="1") {
            threshold->setText("0.0692 m");wait(110);
            run->click();wait(170);
            const bool finished=finish(300000);
            wait(240);shot("31-strict");
            QString reason;
            bool filtered=finished && choice->count()==7 && choice->currentIndex()==1 &&
                    apply->isEnabled() && describe().contains("93.292") &&
                    study->save(output.filePath("31-strict.csv"),false,reason);
            if (filtered) {
                choice->setCurrentIndex(6);wait(120);shot("31-rejected");
                filtered=!apply->isEnabled() && describe().contains("净距不足");
            }
            test(filtered,"31 收紧线间净距阈值后改选方案、禁止应用超限路径",describe()+"  "+reason);
            if (!filtered) return false;
            threshold->setText("0");wait(120);
        }
        if (qEnvironmentVariable("MX_TRIAL_ARCH_LIMITS")=="1") {
            auto* upper=root->findChild<QLineEdit*>("mxArchForceLimit");
            auto* surface=root->findChild<QCheckBox*>("mxArchWithPart");
            auto* partGap=root->findChild<QLineEdit*>("mxArchPartGap");
            auto* owner=combo("mxCableStudyCarrier");
            auto* part=combo("mxCableStudyPart");
            auto* curve=combo("mxArchCurve");
            if (!upper || !surface || !partGap || !owner || !part || !curve) {
                test(false,"31 约束输入和曲线选择",describe());return false;
            }
            upper->setText("150 mm");run->click();wait(80);
            const bool invalid=describe().contains("正的力") && !choice->isVisible();
            test(invalid,"31 拒绝错误的夹具力单位",describe());
            if (!invalid) return false;
            upper->setText("0.15 kN");
            surface->click();wait(140);
            owner->setCurrentIndex(owner->findData(1));wait(90);
            auto* filter=root->findChild<QLineEdit*>("mxCablePartFilter");
            if (!filter || !filter->isVisible()) {test(false,"31 大装配按名称找零件",describe());return false;}
            filter->setText("missing-part-qa");wait(80);
            const bool missing=part->count()==0 && !run->isEnabled() && describe().contains("未找到");
            filter->setText("接线盒");wait(85);
            const bool narrowed=part->count()>1 && !run->isEnabled();
            filter->setText("发动机接线盒");wait(90);
            const auto label=owner->currentText()+" / "+part->currentData(Qt::ToolTipRole).toString();
            const bool found=part->isVisible() && part->count()==1 && part->currentText()=="发动机接线盒" && run->isEnabled();
            test(missing && narrowed && found,"31 按名称选用随动接线盒，拒绝空结果与多匹配",
                 label+QString(" 缺失 %1 多个 %2 数量 %3").arg(missing).arg(narrowed).arg(part->count()));
            shot("31-target");
            if (!missing || !narrowed || !found) return false;
            partGap->setText("-1 mm");run->click();wait(90);
            const bool badLength=describe().contains("非负长度") && !choice->isVisible();
            test(badLength,"31 拒绝负的零件净距",describe());
            if (!badLength) return false;
            partGap->setText("0.054 m");
            threshold->setText("69.2 mm");
            run->click();wait(160);
            const bool locked=!upper->isEnabled() && !part->isEnabled() && !partGap->isEnabled() && !surface->isEnabled();
            const bool empty=finish(300000) && choice->count()==7 && choice->currentIndex()==0 && !apply->isEnabled();
            QString error;
            bool checked=locked && empty && study->save(output.filePath("31-none.csv"),false,error);
            choice->setCurrentIndex(1);wait(190);
            checked=checked && !apply->isEnabled() && describe().contains("夹具力超限") &&
                     describe().contains("零件净距不足") && describe().contains("无满足条件");
            shot("31-none");
            test(checked,"31 夹具过载与零件距离同时超限，无方案可应用",describe()+"  "+error+"  "+info->toolTip());
            if (!checked) return false;
            threshold->setText("0");partGap->setText("0.052 m");wait(85);
            const bool refresh=!choice->isVisible() && !study->save(output.filePath("31-invalid.csv"),false,error);
            test(refresh,"31 改变阈值后原结果失效",describe());
            if (!refresh) return false;
            run->click();wait(190);
            const bool good=finish(300000) && choice->currentIndex()==6 && apply->isEnabled() &&
                describe().contains("零件净距") && describe().contains("最近处") &&
                study->save(output.filePath("31-limited.csv"),false,error);
            curve->setCurrentIndex(1);wait(360);shot("31-constraints");
            test(good && choice->currentIndex()==6,"31 选用合格路径并切换夹具力曲线",describe()+"  "+error+"  "+info->toolTip());
            if (!good) return false;
            choice->setCurrentIndex(1);wait(110);
            const bool denied=!apply->isEnabled() && describe().contains("首次过载") && describe().contains("夹具力超限");
            test(denied,"31 仅校核夹具力也可拒绝超限路径",describe());
            if (!denied) return false;
            surface->click();upper->clear();wait(100);
            if (choice->isVisible() || part->isVisible()) {test(false,"31 关闭零件检查",describe());return false;}
        }
        run->click();wait(235);
        shot("31-searching");
        const bool done=finish(300000);
        wait(280);shot("31-proposed");
        const bool found=done && choice->count()==7 && choice->currentIndex()==6 && apply->isEnabled() &&
            describe().contains("98.847") && describe().contains("141.49") && describe().contains("68.121");
        test(found,"31 全行程余量搜索及约束排序",describe());
        if (!found) return false;
        QString why;
        const bool wrote=study->save(output.filePath("31-routing.csv"),false,why);
        test(wrote,"31 候选路径对比表",why);
        choice->setCurrentIndex(0);wait(90);
        const bool gate=!apply->isEnabled();
        choice->setCurrentIndex(6);wait(90);
        if (apply->isEnabled()) apply->click();
        wait(370);
        shot("31-applied");
        return wrote && saved && valid && gate;
    }
    return saved && valid;
}
} // namespace MxMotionExt::TrialHarness
