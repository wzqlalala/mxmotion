#pragma once
#include "flexible_regression.h"
#include "NativeCableDefaults.h"
#include "NativeCableSectionUse.h"
#include "NativeCableStudy.h"

namespace cable_station_tests {
using namespace MotionOcc;
using flexible_regression::point;

inline QJsonObject anchor(double x,const QString& mode,double mark=-1.) {
    QJsonObject p{{"point",point(x)},{"bodyId",0},{"clampMode",mode}};
    if (mark>=0.) p.insert("materialStation",mark);
    return p;
}
inline QJsonObject cable() {
    return {{"id",1},{"name","中夹定位"},{"enabled",true},{"formulation","CorotationalBeam"},
        {"routeMode","Waypoints"},{"elementCount",16},{"stressFreeState","Assembled"},
        {"bodyIId",0},{"bodyJId",1},{"localI",point(0.)},{"localJ",point(160.)},
        {"endConditionI","Clamped"},{"endConditionJ","Clamped"},
        {"waypoints",QJsonArray{anchor(40.,"Clamped",39.25)}},
        {"sectionMode","Circular"},{"outerDiameter",4.},{"innerDiameter",0.},
        {"youngModulus",450.},{"poissonRatio",.32},{"density",1500.},
        {"rayleighAlpha",0.},{"rayleighBeta",0.},{"contactEnabled",false},
        {"stretchMode","Length"},{"referenceLength",158.},{"restLengthScale",1.},{"preloadForce",0.}};
}

inline void checkStatic(int n,double x,bool fixed,bool straight,bool pinned) {
    auto doc=flexible_regression::fixture(point(1.),true);
    auto row=cable();
    row["elementCount"]=n;
    row["waypoints"]=QJsonArray{anchor(x,pinned?"Pinned":"Clamped",fixed?39.25:-1.)};
    row["stressFreeState"]=straight?"Straight":"Assembled";
    put(doc,"flexibleCables",row);
    const double ea=450.*std::acos(-1.)*4.;
    const double station=fixed?39.25:x*158./160.;
    const double fi=ea*(x/station-1.);
    const double fj=ea*((160.-x)/(158.-station)-1.);
    const double expected=fj-fi;
    const auto r=solve(doc);
    const auto& a=channel(r,"flexibleCables",1,"ClampForceI");
    const auto& b=channel(r,"flexibleCables",1,"ClampForceJ");
    const auto& m=channel(r,"flexibleCables",1,"ClampForce_1");
    const auto& l=channel(r,"flexibleCables",1,"ReferenceLength");
    const auto& s=channel(r,"flexibleCables",1,"MaterialStation_1");
    require(l.size()>=3 && l.size()==s.size() && a.size()==s.size()*3 && b.size()==a.size() && m.size()==a.size(),"夹具分段通道不完整");
    double peak=0.;
    bool held=true;
    for (std::size_t k=0;k<l.size();++k) {
        held&=l[k]==158. && std::abs(s[k]-station)<1.e-9;
        if (k==0) continue;
        peak=std::max({peak,std::abs(a[3*k]-fi),std::abs(b[3*k]+fj),std::abs(m[3*k]-expected),
            std::abs(m[3*k+1]),std::abs(m[3*k+2]),std::abs(a[3*k]+b[3*k]+m[3*k])});
    }
    test(QString("静态中夹 %1 %2 %3 %4 单元，X=%5 mm").arg(fixed?"指定":"按比例",straight?"直线原形":"安装原形",pinned?"铰接":"固接").arg(n).arg(x),
         held && peak<2.e-4,QString("料长 %1 mm，理论 %2 N，实算 %3 N，最大误差 %4 N").arg(s.back(),0,'g',10)
             .arg(expected,0,'g',12).arg(m[3],0,'g',12).arg(peak,0,'g',9));
}

// 分量为线缆作用于夹具的有符号全局载荷。使用同一求解的原始三分量独立投影。
inline void checkProjections() {
    namespace Study=MotionOcc::CableStudy;
    auto doc=flexible_regression::fixture(point(1.),true);
    put(doc,"flexibleCables",cable());
    auto r=solve(doc);
    r.scenarioId=0;r.runId="分量 A";
    QString error;
    for (const QString& key:QStringList{"ClampForceI","ClampForceJ","ClampForce_1","ClampTorque_1"}) {
        const auto& vals=channel(r,"flexibleCables",1,key);
        Study::Snapshot magnitude,ref;
        require(Study::capture(r,doc,1,key,magnitude,error),key+" "+error);
        bool match=true,block=true;
        for (int axis=0;axis<3;++axis) for (bool low:{false,true}) {
            Study::Snapshot s;
            require(Study::capture(r,doc,1,key,s,error,axis,low),key+" "+error);
            int peak=0;
            for (size_t i=0;i<r.frames.size();++i) {
                const auto value=vals[3*i+axis];
                const auto prior=vals[3*peak+axis];
                if (low?value<prior:value>prior) peak=int(i);
                match&=s.trace.frames[i].value==value && s.components[i][axis]==value &&
                    std::abs(magnitude.trace.frames[i].value-std::hypot(vals[3*i],vals[3*i+1],vals[3*i+2]))<1.e-12;
            }
            match&=s.peak==peak && s.minimum==low && s.trace.globalAxis==axis;
            block&=Study::difference(magnitude,s,error).isEmpty() && error.contains("分量");
            if (low || axis) block&=Study::difference(ref,s,error).isEmpty() && error.contains(axis?"分量":"极值");
            else ref=s;
        }
        test(key+" 有符号极值、合量、首次并列及基准隔离",match && block);
    }
    auto variant=r;variant.runId="分量 B";
    // 人工改变另一批记录，最小值减少 7 N，最大值增加 13 N；检查极值运算和单位守卫。
    const QString key="ClampForce_1";
    auto* data=const_cast<ResultChannel*>(Study::column(variant,1,key));
    require(data && data->values.size()>=6,"载荷向量不完整");
    Study::Snapshot low,high,bottom,top,tmp;
    require(Study::capture(r,doc,1,key,low,error,0,true) && Study::capture(r,doc,1,key,high,error,0,false),error);
    data->values[0]=low.trace.frames[size_t(low.peak)].value-7.;
    data->values[3]=high.trace.frames[size_t(high.peak)].value+13.;
    test("同向同极值可比较负反力",Study::capture(variant,doc,1,key,bottom,error,0,true) &&
        Study::capture(variant,doc,1,key,top,error,0,false) &&
        Study::difference(low,bottom,error)=="-7 N" && Study::difference(high,top,error)=="+13 N",error);
    auto trace=top.trace; trace.globalAxis=1;
    Study::Compare::Request rq;
    rq.fromS=high.trace.frames.front().seconds;
    rq.toS=high.trace.frames.back().seconds;
    rq.maxGapS=high.maxSpacing;
    test("底层比较拒绝不同分量",Study::Compare::compare(high.trace,trace,rq).status==Study::Compare::Status::DifferentQuantity);
    test("禁止标量分解、合量取负峰和非法轴",!Study::capture(r,doc,1,"CenterlineLength",tmp,error,0) &&
        !Study::capture(r,doc,1,key,tmp,error,-1,true) && !Study::capture(r,doc,1,key,tmp,error,3) &&
        !Study::capture(r,doc,1,key,tmp,error,-2));
    data->unit="N·mm";
    test("夹具力单位冲突",!Study::capture(variant,doc,1,key,tmp,error,0) && error.contains("单位"));
    data->unit="N";data->values[2]=std::numeric_limits<double>::quiet_NaN();
    // 请求 X 时同一帧的 Z 缺失，拒绝整组并清空上次捕获的记录。
    tmp=top;
    const bool accepted=Study::capture(variant,doc,1,key,tmp,error,0);
    test("分量不完整时不导出其他分量",!accepted && tmp.trace.frames.empty() &&
        error==QStringLiteral("第 1 帧的向量分量无效。"),error);
}
inline void run() {
    checkProjections();
    auto r=cable();
    FlexibleCableLengths info;
    test("夹具材料位置与原长",flexibleCableLengths(r,info).isEmpty() && info.restMm==158. && info.materialStationMm.value(0)==39.25);
    auto other=r;
    other["stretchMode"]="Scale";other["restLengthScale"]=.9875;other.remove("referenceLength");
    other["waypoints"]=QJsonArray{anchor(40.,"Clamped")};
    test("把自动分配的原长留在同一材料点",setCableStationMode(other,0,true).isEmpty() &&
        other.value("stretchMode")=="Length" && other.value("referenceLength")==158. &&
        other.value("waypoints").toArray()[0].toObject().value("materialStation")==39.5);
    const auto exact=other;
    test("保留中夹位置时不能静默换算为整线预张力或原长比",!switchFlexibleCableDefinition(other,"Force").isEmpty() &&
        !switchFlexibleCableDefinition(other,"Scale").isEmpty() && other==exact);
    test("切回比例分配仅解除所选位置",setCableStationMode(other,0,false).isEmpty() &&
        !hasCableMaterialStations(other) && other.value("referenceLength")==158.);
    for (auto disc:{"Uniform","CurvatureAdaptive"}) {
        auto edited=r;
        edited["discretizationMode"]=disc;
        edited["waypoints"]=QJsonArray{anchor(20.,"Pinned"),anchor(40.,"Clamped",39.25),anchor(65.,"Free"),
            anchor(80.,"Pinned"),anchor(100.,"Pinned",99.),anchor(130.,"Clamped")};
        const auto why=flexibleCableLengths(edited,info);
        const auto mm=info.materialStationMm;
        test(QString("固定位置间按安装弦长分配 %1").arg(disc),why.isEmpty() && mm.size()==5 && !mm.contains(2) &&
             std::abs(mm.value(0)-19.625)<1.e-9 && mm.value(1)==39.25 &&
             std::abs(mm.value(3)-(39.25+59.75*2./3.))<1.e-9 && mm.value(4)==99. && std::abs(mm.value(5)-128.5)<1.e-9,why);
        const auto doc=edited;
        const auto error=setCableStationMode(edited,3,true);
        test(QString("固定一处不移动其他材料点 %1").arg(disc),error.isEmpty() && flexibleCableLengths(edited,info).isEmpty() &&
            std::abs(info.materialStationMm.value(3)-mm.value(3))<1.e-9 && info.materialStationMm.value(1)==39.25 &&
            info.materialStationMm.value(4)==99. && setCableStationMode(edited,3,false).isEmpty() && edited==doc,error);
    }
    {
        CableSectionUse::Plan plan;
        const auto changed=CableSectionUse::material(77,"弹性材料",900.,.29,1.6e-6);
        auto err=CableSectionUse::prepare(r,changed,true,plan);
        bool ok=err.isEmpty() && plan.target.value("waypoints")==r.value("waypoints") &&
            plan.target.value("referenceLength")==158. && plan.target.value("youngModulus")==900.;
        for (const auto& item:plan.changes) if (item.label=="等效拉力") ok=false;
        test("换材料保留分段原长且不显示单一等效拉力",ok,err);
    }
    auto invalid=[](QJsonObject obj,QString name){
        auto doc=flexible_regression::fixture(point(1.),true);
        put(doc,"flexibleCables",obj);
        FlexibleCableLengths info;
        QString full;
        const auto why=cableAnalysisIssue(obj);
        test("拒绝"+name,!why.isEmpty() && !flexibleCableLengths(obj,info).isEmpty() && !validateNativeMotionDocument(doc,full),why);
    };
    for (double bad:{0.,2.,158.,160.}) {
        auto row=r;
        row["waypoints"]=QJsonArray{anchor(40.,"Pinned",bad)};
        invalid(row,QString("超界站位 %1 mm").arg(bad));
    }
    auto row=r;row["routeMode"]="Straight";invalid(row,"非路径点模式残留材料位置");
    row=r;row["formulation"]="ANCFCable";invalid(row,"索单元指定中夹材料位置");
    row=r;row.remove("referenceLength");row["stretchMode"]="Force";invalid(row,"预拉力与中夹分段并用");
    row=r;row["waypoints"]=QJsonArray{anchor(40.,"Free",32.)};invalid(row,"自由点指定夹位");
    row=r;row["waypoints"]=QJsonArray{anchor(40.,"Pinned",35.),anchor(60.,"Clamped",31.)};invalid(row,"夹位逆序");
    row=r;row["waypoints"]=QJsonArray{anchor(40.,"Pinned",35.),anchor(60.,"Clamped",35.8)};invalid(row,"两固定夹间原长过短");
    row=r;row["waypoints"]=QJsonArray{anchor(40.,"Clamped",153.)};invalid(row,"尾跨原长过短");
    auto mark=anchor(40.,"Clamped");mark["materialStation"]="39.25";
    row=r;row["waypoints"]=QJsonArray{mark};invalid(row,"非数值材料位置");
    for (int n:{8,16,32,64})
        for (bool straight:{false,true})
            for (bool pinned:{false,true}) {
                checkStatic(n,40.,true,straight,pinned);
                checkStatic(n,40.25,true,straight,pinned);
                checkStatic(n,40.25,false,straight,pinned);
            }
}
} // namespace cable_station_tests
