#pragma once
#pragma execution_character_set("utf-8")

#include <QAbstractItemView>
#include <QToolTip>
#include "NativeCableEquilibrium.h"
#include "NativeCableArchStudy.h"
#include "NativeMotionCables.h"

namespace MxMotionExt {
namespace TrialCableStart {

// 在独立回归桌面使用两端相同的属性行和编辑历史。弹出选项后按 Esc 不得修改工程。
template<class Wait,class Test,class Image,class Read,class Open,class Close,class History>
bool choose(QWidget* root,const QString& prefix,int id,Wait wait,Test test,Image shot,Read read,
            Open open,Close close,History history) {
    close();wait(100);
    const auto before=read(id),other=read(1-id);
    if (before.isEmpty() || before.value("dynamicStart").toString("Installed")!="Installed") return false;
    open();wait(320);
    QPointer<QComboBox> box;
    for (auto* w:root->findChildren<QComboBox*>(prefix+"dynamicStart")) {
        for (auto* p=w->parentWidget();p;p=p->parentWidget()) {
            if (auto* fold=dynamic_cast<MechMainWindow::FoldSection*>(p)) {
                if (fold->isVisible()) {fold->setExpanded(true);box=w;}
                break;
            }
        }
        if (box) break;
    }
    if (!box) {
        QString text=prefix;
        for (auto* w:QApplication::allWidgets()) if (w->objectName().contains("dynamicStart") || w->objectName().contains("stretchMode")) {
            text+=" "+w->objectName()+" "+w->metaObject()->className();
            for (auto* ancestor=w->parentWidget();ancestor;ancestor=ancestor->parentWidget()) {
                text+=QString(" > %1 %2").arg(ancestor->metaObject()->className()).arg(ancestor->isVisible());
                if (ancestor==root) break;
            }
        }
        test(false,"查找动力学初态",text);shot("start-missing");return false;
    }
    wait(150);
    for (auto* p=box->parentWidget();p;p=p->parentWidget()) {
        if (auto* scroll=qobject_cast<QScrollArea*>(p)) {
            scroll->ensureWidgetVisible(box,4,42);break;
        }
    }
    wait(175);
    const int target=box->findData("Equilibrium");
    const int textWidth=box->fontMetrics().boundingRect("自重平衡").width();
    const bool ok=box->isVisible() && box->isEnabled() && box->visibleRegion().contains(box->rect().center()) &&
        box->count()==2 && box->currentData()=="Installed" && target>=0 && box->itemText(target)=="自重平衡" &&
        box->width()>textWidth+20 && box->toolTip().contains("工况重力");
    test(ok,"初态缺省、组合框、提示与文字可见",
         QString("控件 %1 × %2，文字 %3，当前 %4").arg(box->width()).arg(box->height()).arg(textWidth).arg(box->currentText()));
    shot("start-installed");
    if (!ok) return false;
    box->showPopup();wait(90);
    const bool shown=box->view()->isVisible();
    QKeyEvent esc(QEvent::KeyPress,Qt::Key_Escape,Qt::NoModifier);
    QApplication::sendEvent(box->view(),&esc);
    wait(100);
    const bool cancelled=shown && box && !box->view()->isVisible() && read(id)==before;
    test(cancelled,"Esc 关闭初态列表不改工程",{});
    if (!cancelled) return false;
    box->setCurrentIndex(target);wait(250);QToolTip::hideText();
    const auto applied=read(id);
    auto expected=before;
    expected.insert("dynamicStart","Equilibrium");
    const bool switched=applied==expected && read(1-id)==other;
    test(switched,"只改当前线缆初态，保留材料、原长及夹点",applied.value("dynamicStart").toString());
    shot("start-equilibrium");
    if (!switched) return false;
    close();wait(130);
    const bool undone=history(false);wait(140);
    const bool restored=undone && read(id)==before;
    const bool redone=history(true);wait(160);
    const bool again=redone && read(id)==expected && read(1-id)==other;
    test(restored && again,"切换初态后撤销和重做",QString("撤销 %1，重做 %2").arg(restored).arg(again));
    return restored && again;
}

template<class Result>
const double* data(const Result& r,int id,const QString& key,int components=1,const QString& group="flexibleCables") {
    const double* channel=nullptr;
    for (const auto& c:r.channels) {
        if (c.sourceType!=group || c.sourceId!=id || c.variable!=key) continue;
        if (channel || c.components!=components || c.values.size()!=r.frames.size()*components) return nullptr;
        channel=c.values.data();
    }
    return channel;
}

template<class Result,class Test>
bool verifyLead(const Result& r,const QJsonObject& row,const QDir& out,bool applied,Test test) {
    const auto ref=MotionOcc::previewCableWeight(row,{0.,0.,-9806.65},0,nullptr);
    const auto* x=data(r,1,"NodeX",33,"cableNodes");
    const auto* y=data(r,1,"NodeY",33,"cableNodes");
    const auto* z=data(r,1,"NodeZ",33,"cableNodes");
    const auto* force=data(r,1,"ClampForceI",3);
    const auto* len=data(r,1,"CenterlineLength");
    const auto* installed=data(r,1,"InstalledLength");
    const auto* rest=data(r,1,"ReferenceLength");
    const bool complete=r.complete() && r.frames.size()==801 && ref.ready() &&
        ref.shape->centerlinePoints.size()==33 && x && y && z && force && len && installed && rest;
    test(complete,"平衡起算 801 帧、安装中心线长、原长、节点与支承通道完整",ref.issue);
    if (!complete) return false;
    QSaveFile baseline(out.filePath("initial-static.csv"));
    if (!baseline.open(QIODevice::WriteOnly) || baseline.write(ref.nodesCsv)!=ref.nodesCsv.size() || !baseline.commit()) return false;
    QSaveFile csv(out.filePath("initial-dynamic.csv"));
    if (!csv.open(QIODevice::WriteOnly|QIODevice::Text)) return false;
    QTextStream stream(&csv);stream.setRealNumberPrecision(16);
    stream<<"time_s,tip_x_mm,tip_y_mm,tip_z_mm,clamp_fx_N,clamp_fy_N,clamp_fz_N,installed_mm,centerline_mm,rest_mm,max_node_drift_mm\n";
    bool valid=true;
    double drift=0.,first=0.,loadError=0.,initialForce=0.;
    for (int i=0;i<801;++i) {
        const double t=r.frames[i].seconds;
        const double* f=force+3*i;
        const int offset=33*i,tip=offset+32;
        double delta=0.;
        for (int j=0;j<33;++j) {
            const auto& p=ref.shape->centerlinePoints[size_t(j)];
            const int k=offset+j;
            const double diff=std::hypot(x[k]-p.x(),y[k]-p.y(),z[k]-p.z());
            valid=valid && std::isfinite(diff);
            delta=std::max(delta,diff);
        }
        const double mag=std::hypot(f[0],f[1],f[2]);
        if (i==0) {first=delta;initialForce=mag;}
        drift=std::max(drift,delta);
        loadError=std::max(loadError,std::abs(mag-ref.supportN));
        valid=valid && std::abs(t-.0005*i)<1.e-9 && std::isfinite(mag) && installed[i]==installed[0] &&
            std::abs(rest[i]-(applied?211.252969666:213.252969666))<1.e-5 && len[i]>0.;
        stream<<t<<','<<x[tip]<<','<<y[tip]<<','<<z[tip]<<','<<f[0]<<','<<f[1]<<','<<f[2]<<','
              <<installed[i]<<','<<len[i]<<','<<rest[i]<<','<<delta<<'\n';
    }
    stream.flush();
    const bool saved=stream.status()==QTextStream::Ok && csv.commit();
    const bool values=valid && saved && first<=1.e-5 && drift<=1.e-3 && loadError<=1.e-4 &&
        std::abs(initialForce-ref.supportN)<=1.e-5 && std::abs(installed[0]-(applied?214.3010256:213.2963829))<1.e-5;
    test(values,"首帧与静平衡一致，全程没有额外释放",
        QString("首帧最大差 %1 mm，最大偏移 %2 mm，首帧 %3 N，静载 %4 N，最大力差 %5 N，安装长度 %6 mm")
        .arg(first,0,'g',12).arg(drift,0,'g',12).arg(initialForce,0,'g',12).arg(ref.supportN,0,'g',12)
        .arg(loadError,0,'g',12).arg(installed[0],0,'g',12));
    return values;
}

template<class Test>
bool checkLeadInputs(const MotionOcc::NativeMotionInput& input,Test test) {
    using namespace MotionOcc;
    const auto original=input.document.entity("flexibleCables",1);
    if (!cableStartsInEquilibrium(original)) return false;
    const auto trial=[&](const QString& key,const QJsonValue& value,const QString& expected){
        auto doc=input.document;
        auto line=original;
        if (value.isUndefined()) line.remove(key); else line[key]=value;
        QString error;
        if (!CableArchStudy::replace(doc,original,line)) return false;
        const bool valid=validateNativeMotionDocument(doc,error);
        const bool ok=expected.isEmpty()?valid:(!valid && error.contains("dynamicStart") && error.contains(expected));
        if (!ok) test(false,"引线初态校验 "+key,error);
        return ok;
    };
    const bool guarded=trial("dynamicStart",QJsonValue(QJsonValue::Undefined),{}) &&
        trial("dynamicStart","Installed",{}) && trial("dynamicStart","Equilibrium",{}) &&
        trial("dynamicStart","Bad","无效") && trial("dynamicStart",QJsonValue(QJsonValue::Null),"无效") &&
        trial("endConditionI","Pinned","固夹") && trial("formulation","ANCFCable","共旋梁") &&
        trial("contactEnabled",true,"接触");
    test(guarded,"缺省与两种初态有效，拒绝非法值、无固夹、索单元和接触",QString());
    if (!guarded) return false;

    int polls=0,accepted=0;
    SolverCallbacks callbacks;
    callbacks.stopRequested=[&]{return ++polls>=4;};
    callbacks.measurements=[&](double,const auto&){++accepted;};
    RigidResult stopped;
    QString problem;
    const auto state=solveNativeMotion(input,stopped,problem,callbacks);
    const bool cancelled=state==SolveStatus::Stopped && polls>=4 && !accepted &&
                         stopped.channels.empty() && stopped.frames.empty();
    test(cancelled,"平衡期间停止不提交任何结果帧",QString("检查 %1 次，收到 %2 帧。").arg(polls).arg(accepted)+problem);
    if (!cancelled) return false;

    auto moving=input;
    auto model=moving.document.root["motionData"].toObject();
    auto bodies=model["bodies"].toArray();
    auto mount=bodies.first().toObject();
    mount["isFixed"]=false;
    mount["initialVelocity"]=QJsonObject{{"x",20.},{"y",0.},{"z",0.}};
    bodies[0]=mount;
    model["bodies"]=bodies;
    moving.document.root["motionData"]=model;
    for (auto& body:moving.bodies) if (body.body.id==mount["id"].toInt()) body.body.fixed=false;
    RigidResult rejected;
    const auto failure=solveNativeMotion(moving,rejected,problem);
    const bool refused=failure==SolveStatus::Failed && problem.contains("初速度") &&
                       rejected.frames.empty() && rejected.channels.empty();
    test(refused,"拒绝带初速度的夹具，未发布释放结果",problem);
    if (!refused) return false;

    // 已准备的求解输入将工况重力以 m/s² 传入。更换工况后须重算，不得套用保存前的预览坐标。
    for (int multiple:{0,2}) {
        auto copy=input;
        copy.scenario.gravityMS2={0.,0.,-9.80665*multiple};
        auto root=copy.document.root["motionData"].toObject();
        auto scenarios=root["scenarios"].toArray();
        auto scenario=scenarios.first().toObject();
        scenario["gravity"]=QJsonObject{{"x",0.},{"y",0.},{"z",-9806.65*multiple}};
        scenarios[0]=scenario;
        root["scenarios"]=scenarios;
        copy.document.root["motionData"]=root;
        RigidResult run;
        const auto status=solveNativeMotion(copy,run,problem);
        const double* force=data(run,1,"ClampForceI",3);
        const auto* rest=data(run,1,"ReferenceLength");
        bool valid=status==SolveStatus::Completed && run.complete() && run.frames.size()==801 && force && rest;
        double maxError=0.;
        if (valid) {
            const double area=std::acos(-1.)*.25*(std::pow(original["outerDiameter"].toDouble(),2)-
                                              std::pow(original["innerDiameter"].toDouble(),2));
            // 圆管截面积和原长以 mm 计，密度为 kg/m³。
            const double expected=original["density"].toDouble()*area*rest[0]*1.e-9*9.80665*multiple;
            for (int f=0;f<801;++f) {
                const auto* p=force+3*f;
                const double n=std::hypot(p[0],p[1],p[2]);
                valid=valid && std::isfinite(n) && std::abs(rest[f]-213.252969666)<1.e-5;
                maxError=std::max(maxError,std::abs(n-expected));
            }
        }
        valid=valid && maxError<1.e-5;
        test(valid,QString("%1 倍工程重力下重新平衡并完成 801 帧").arg(multiple),
             QString("最大支承力误差 %1 N。").arg(maxError,0,'g',10)+problem);
        if (!valid) return false;
    }
    return input.document.entity("flexibleCables",1)==original;
}

template<class Result,class Test>
bool verifyInstalled(const Result& r,Test test) {
    const auto* f=data(r,1,"ClampForceI",3);
    const double load=f?std::hypot(f[0],f[1],f[2]):0.;
    const bool valid=r.complete() && r.frames.size()==801 && std::abs(load-80.4297321)<1.e-5 &&
        !data(r,1,"InstalledLength");
    test(valid,"缩短原长后从安装姿态释放，保留预拉力",QString::number(load,'g',13)+" N");
    return valid;
}
// 同一工程中只改变动力线束的起算状态，按原工况驱动，独立核对每帧的曲率、夹具反力和线长。
inline bool initialHarness(const MotionOcc::RigidResult& r,const QJsonObject& line,
                           const QDir& out,bool optimized,QString& detail) {
    namespace Arch=MotionOcc::CableArchStudy;
    namespace Field=MotionOcc::CableField;
    const auto field=Field::read(r,0);
    Arch::Evaluation eval;
    if (!MotionOcc::cableStartsInEquilibrium(line) || r.frames.size()!=651 ||
        !Arch::measure(r,0,eval,line) || eval.samples.size()!=r.frames.size() ||
        std::abs(eval.lengthMm-(optimized?369.1369593:359.2369519))>1.e-5) {
        detail+=" 动力线束初态或安装余量不符";
        return false;
    }
    const double *i=data(r,0,"ClampForceI",3),*j=data(r,0,"ClampForceJ",3),
                 *second=data(r,1,"ClampForceI",3),*bend=data(r,0,"MinBendRadius"),
                 *theta=data(r,0,"Coordinate",1,"joints"),*rest=data(r,0,"ReferenceLength"),
                 *length=data(r,0,"CenterlineLength"),*installed=data(r,0,"InstalledLength");
    if (!i || !j || !second || !bend || !rest || !length || !installed ||
        data(r,1,"InstalledLength") || std::abs(installed[0]-length[0])<.001 ||
        std::abs(installed[0]-rest[0])<.01 || !theta) {
        detail+=" 两路线束通道或长度区分错误";
        return false;
    }
    const auto mag=[](const double* v){return std::hypot(v[0],v[1],v[2]);};
    const auto name=optimized?"initial-31-after.csv":"initial-31-before.csv";
    QSaveFile file(out.filePath(name));
    if (!file.open(QIODevice::WriteOnly|QIODevice::Text)) return false;
    QTextStream csv(&file);
    csv.setRealNumberPrecision(16);
    csv<<"time_s,angle_deg,installed_mm,centerline_mm,rest_mm,min_radius_mm,peak_curvature_per_mm,"
          "i_fx_N,i_fy_N,i_fz_N,j_fx_N,j_fy_N,j_fz_N,max_force_N,signal_i_N\n";
    double maxChange=0.,minRadius=bend[0],peak=0.;
    for (int f=0;f<651;++f) {
        const double t=r.frames[f].seconds;
        const double* a=i+3*f;
        const double* b=j+3*f;
        const double* k=field.row(Field::Curvature,f);
        const double kmax=*std::max_element(k,k+field.count);
        const double force=std::max(mag(a),mag(b));
        if (!(std::abs(t-.002*f)<1.e-9 && installed[f]==eval.lengthMm && rest[f]==rest[0] &&
              length[f]>0. && std::isfinite(length[f]) && std::isfinite(theta[f]) &&
              std::isfinite(mag(second+3*f)) && kmax>0. && std::abs(bend[f]-1./kmax)<=1.e-5 &&
              std::abs(force-eval.samples[size_t(f)].mountForceN)<=1.e-5)) {
            detail+=QString(" 第 %1 帧线长、半径或反力与分量不符").arg(f);
            return false;
        }
        if (f<50) {
            if (std::abs(theta[f])>1.e-7 || std::abs(bend[f]-bend[0])>1.e-5) return false;
            for (int d=0;d<3;++d)
                maxChange=std::max({maxChange,std::abs(a[d]-i[d]),std::abs(b[d]-j[d])});
        }
        minRadius=std::min(minRadius,bend[f]);
        peak=std::max(peak,force);
        csv<<t<<','<<theta[f]<<','<<installed[f]<<','<<length[f]<<','<<rest[f]<<','<<bend[f]<<','<<kmax
           <<','<<a[0]<<','<<a[1]<<','<<a[2]<<','<<b[0]<<','<<b[1]<<','<<b[2]<<','<<force<<','<<mag(second+3*f)<<'\n';
    }
    csv.flush();
    detail+=QString(" 静止段力分量最大变化 %1 N，首端 %2 N，0.1 s 时 %3 N，最小弯曲半径 %4 mm，夹具峰值 %5 N")
        .arg(maxChange,0,'g',8).arg(mag(i),0,'g',9).arg(mag(i+150),0,'g',9).arg(minRadius).arg(peak);
    if (!(maxChange<=1.e-5 && std::abs(mag(i+150)-mag(i))>.001 && bend[0]-minRadius>1. &&
          std::abs(theta[180]-10.)<1.e-6 && std::abs(theta[420]+10.)<1.e-6 &&
          std::abs(eval.forceN-peak)<1.e-5 && peak>100. &&
          std::abs(1./eval.bends.peakPerMm-minRadius)<1.e-5 &&
          csv.status()==QTextStream::Ok && file.commit())) return false;
    // 初态选择写入工程后，长度预算不能误用已经变形的首帧中心线。
    if (!optimized) {
        MotionOcc::RigidResult bad=r;
        auto pos=std::find_if(bad.channels.begin(),bad.channels.end(),[](const auto& c){
            return c.sourceType=="flexibleCables" && c.sourceId==0 && c.variable=="InstalledLength";
        });
        if (pos==bad.channels.end()) return false;
        const auto original=*pos;
        pos->unit="m";
        if (Arch::measure(bad,0,eval,line)) return false;
        *pos=original;
        pos->values.back()+=1.;
        if (Arch::measure(bad,0,eval,line)) return false;
        bad.channels.erase(pos);
        if (Arch::measure(bad,0,eval,line)) return false;
        bad.channels.push_back(original);
        bad.channels.push_back(original);
        if (Arch::measure(bad,0,eval,line)) return false;
    }
    return true;
}
} // namespace TrialCableStart
} // namespace MxMotionExt
