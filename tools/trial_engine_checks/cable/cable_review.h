#pragma once

#include "NativeCableReview.h"
#include "NativeCableInspection.h"
#include "NativeCableDefaults.h"

namespace cable_review_tests {
inline void add(RigidResult& result,int id,const std::vector<double>& k,double limit) {
    const auto column=[&](QString name,QString unit,std::vector<double> data,int components=1) {
        result.channels.push_back({"flexibleCables",id,name,unit,components,std::move(data)});
    };
    column("CenterlineLength","mm",{10.,11.,12.,13.});
    column("BendStation","mm",{0.,3.,5.,4.});
    column("BendPoint","mm",{0.,0.,0.,1.,1.,1.,2.,2.,2.,3.,3.,3.},3);
    column("PeakCurvature","1/mm",k);
    if (limit>0.) column("MinBendLimit","mm",std::vector<double>(4,limit));
}
inline void run() {
    auto result=std::make_shared<RigidResult>();
    result->frames.resize(4);
    for (int i=0;i<4;++i) result->frames[i].seconds=.05*i*i;
    add(*result,5,{0.,.02,.025,.03},50.);
    add(*result,1,{0.,.016,.02,.02},75.);
    add(*result,2,{0.,.02,.03,.03},0.);
    CableBendReview review;
    BendSample peak,first;
    int observed=0,exceeded=0;
    auto visit=[&](const BendSample& sample) {
        ++observed;
        if (sample.overLimit()) ++exceeded;
    };
    const auto all=[](int){return true;};
    bool valid=review.prepare(result) && review.evaluate(1,all,visit,peak,first);
    test("多线缆按各自限值判断，最早超限独立于全局最小半径",valid && observed==3 && exceeded==1 &&
         peak.id==2 && peak.frame==2 && std::abs(peak.time-.2)<1.e-12 && first.id==1 &&
         first.frame==1 && std::abs(first.time-.05)<1.e-12);
    test("单线范围按保存时刻定位，等于下限视为满足",review.evaluate(2,[](int id){return id==5;},visit,peak,first)
         && peak.id==5 && peak.frame==3 && first.id==5 && first.frame==2 && first.station==5. && first.point[2]==2.);
    test("未设半径下限没有首次超限帧",review.evaluate(0,[](int id){return id==2;},visit,peak,first)
         && peak.id==2 && first.frame<0);
    test("范围为空或时刻不在记录内时清空定位",!review.evaluate(2,[](int){return false;},visit,peak,first)
         && peak.frame<0 && first.frame<0 && !review.evaluate(4,all,visit,peak,first));
    auto bad=std::make_shared<RigidResult>(*result);
    bad->channels[1].values[2]=30.;
    test("拒绝越出中心线的弧长",!review.prepare(bad) && !review.evaluate(1,all,visit,peak,first));
    test("更换结果后不会沿用原极值",review.prepare(result) && review.evaluate(0,all,visit,peak,first) && peak.frame==2);
    result.reset();
    test("归档释放后不再访问旧索引",!review.evaluate(0,all,visit,peak,first));
    auto row=newCableGeometry("flexibleCables",1);
    const auto p=computeCableSectionProps(row);
    row["poissonRatio"]=.4997;
    const auto incompressible=computeCableSectionProps(row);
    test("接近不可压缩材料按输入泊松比计算扭转刚度",std::abs(p.GJ_Nmm2*1.32/1.4997-incompressible.GJ_Nmm2)<1.e-7);
    row["minimumBendRadius"]=1.e4;
    test("安装超限和不可求解分别判定",cableInstallationOverLimit(row));
    row["archDirection"]=row["localJ"];
    test("拱起方向与端点连线平行时无安装半径提示",!cableInstallationOverLimit(row) && !cableAnalysisIssue(row).isEmpty());
    const auto pc=newCableGeometry("pulleyCables",5);
    test("固定的端点和轮架不视为可动",!pulleyMountIssue(pc,QJsonArray{QJsonObject{{"id",5},{"isFixed",true}}}).isEmpty() &&
         pulleyMountIssue(pc,QJsonArray{QJsonObject{{"id",5},{"isFixed",false}}}).isEmpty());
    RigidResult old;old.frames.resize(2);
    NativeMotionDocument doc;
    old.channels.push_back({"pulleyCables",0,"MaxNominalStress","MPa",1,{0.,2.}});
    test("同编号只拉绳索不能借用滑轮拉索应力",supportsCableStress(old,-20000,doc) &&
        !supportsCableStress(old,-30000,doc));
    old.channels.front().unit="N";
    test("力不能用作拉索应力",!supportsCableStress(old,-20000,doc));
    doc.root["motionData"]=QJsonObject{{"flexibleCables",QJsonArray{QJsonObject{{"id",7},{"sectionMode","DirectRigidity"}}}}};
    old.channels.push_back({"flexibleCables",7,"MaxEquivalentStress","MPa",1,{0.,3.}});
    test("直接刚度旧结果不显示推算的截面应力",!supportsCableStress(old,-10007,doc));
}
} // namespace cable_review_tests
