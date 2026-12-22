#pragma once
#include "flexible_regression.h"
#include "NativeCableDefaults.h"
#include "NativeCableBend.h"

namespace cable_length_tests {
using namespace MotionOcc;
using flexible_regression::point;
using flexible_regression::fixture;

inline void straight(bool beam,bool natural)
{
    auto doc=fixture(point(1.),true);
    auto row=doc.entity("flexibleCables",1);
    row["routeMode"]="Straight";
    row["formulation"]=beam?"CorotationalBeam":"ANCFCable";
    row["torsionRigidityGJ"]=7200.;
    row["endConditionI"]="Clamped";row["endConditionJ"]="Clamped";
    row["stressFreeState"]=natural?"Straight":"Assembled";
    row["stretchMode"]="Length";row["referenceLength"]=99.;
    row["axialRigidityEA"]=1000.;
    const QString name=QString(beam?"共旋梁":"索单元")+(natural?"直线原形":"安装原形");
    const double lambda=100./99.;
    const double expected=1000.*(lambda-1.)*(beam?1.:.5*lambda*(lambda+1.));
    auto byScale=row, byForce=row;
    const auto a=switchFlexibleCableDefinition(byScale,"Scale");
    const auto b=switchFlexibleCableDefinition(byForce,"Force");
    test(name+" 99 mm 换算",a.isEmpty() && b.isEmpty() &&
        !byScale.contains("referenceLength") && !byForce.contains("referenceLength") &&
        std::abs(byScale["restLengthScale"].toDouble()-.99)<1.e-14 &&
        std::abs(byForce["preloadForce"].toDouble()-expected)<1.e-10,a+b);
    int i=0;
    for (auto r:{row,byScale,byForce}) {
        put(doc,"flexibleCables",r);
        const auto result=solve(doc);
        const auto& fi=channel(result,"flexibleCables",1,"ClampForceI");
        const auto& fj=channel(result,"flexibleCables",1,"ClampForceJ");
        const auto& l=channel(result,"flexibleCables",1,"CenterlineLength");
        require(l.size()>=3 && fi.size()==3*l.size() && fj.size()==fi.size(),"原长验算结果不完整");
        double peak=0.;
        for (std::size_t k=1;k<l.size();++k) {
            peak=std::max({peak,std::abs(l[k]-100.),std::abs(fi[3*k]-expected),std::abs(fj[3*k]+expected)});
        }
        test(name+" 三种原长定义逐帧验力 "+QString::number(++i),peak<.0002,
             QString("理论 %1 N，端力 %2 / %3 N，长度 %4 mm，最大偏差 %5")
                 .arg(expected).arg(fi[3]).arg(fj[3]).arg(l[1]).arg(peak));
        const auto error=switchFlexibleCableDefinition(r,"Length");
        test(name+" 切回原长 "+QString::number(i),error.isEmpty() &&
             std::abs(r.value("referenceLength").toDouble()-99.)<1.e-10 &&
             r.value("preloadForce").toDouble()==0. && r.value("restLengthScale").toDouble()==1.,error);
    }
}

inline void run()
{
    for (bool beam:{true,false}) for (bool natural:{true,false}) straight(beam,natural);
    auto doc=fixture(point(1.),true);
    auto row=doc.entity("flexibleCables",1);
    row["archHeight"]=25.;
    row["elementCount"]=4;
    double dense=0.;
    const auto nodes=buildCableInitialPolyline(row,5,&dense);
    double chords=0.;
    for (std::size_t i=1;i<nodes.size();++i) chords+=(nodes[i]-nodes[i-1]).Length();
    const auto measured=initialCableBend(row);
    test("弦长、路径长、中心线长各自有定义",dense>chords+.05 && measured.lengthMm>chords+.05,
        QString("%1 / %2 / %3 mm").arg(chords).arg(dense).arg(measured.lengthMm));
    FlexibleCableLengths values;
    auto issue=flexibleCableLengths(row,values);
    test("安装形状按弦长换算",issue.isEmpty() && values.restMm==chords && values.ratio==1.,issue);
    issue=switchFlexibleCableDefinition(row,"Length");
    test("按毫米固定当前原长",issue.isEmpty() && row.value("referenceLength").toDouble()==chords,issue);
    row["stressFreeState"]="Straight";
    issue=flexibleCableLengths(row,values);
    test("原长不随参考姿态改变",issue.isEmpty() && values.restMm==chords && values.baseMm==dense &&
         std::abs(values.ratio-chords/dense)<1.e-14,issue);
    row["elementCount"]=25;
    row["archHeight"]=30.;
    row["localJ"]=point(106.);
    issue=flexibleCableLengths(row,values);
    test("调安装点和网格保留总原长",issue.isEmpty() && values.restMm==chords && values.baseMm>dense+.1,issue);
    row["referenceLength"]=values.baseMm+1.;
    const auto unchanged=row;
    issue=switchFlexibleCableDefinition(row,"Force");
    test("松弛原长不强制改为零张力",!issue.isEmpty() && unchanged==row,issue);
    issue=switchFlexibleCableDefinition(row,"Scale");
    test("松弛可换为原长比",issue.isEmpty() && row.value("restLengthScale").toDouble()>1.,issue);
    const auto bad=[&](QJsonObject trial,const QString& label) {
        const auto copy=trial;
        put(doc,"flexibleCables",trial);
        QString why;
        const bool valid=validateNativeMotionDocument(doc,why);
        const auto err=switchFlexibleCableDefinition(trial,"Scale");
        test(label,!valid && !err.isEmpty() && trial==copy && !cableAnalysisIssue(trial).isEmpty(),why+" "+err);
    };
    auto damaged=unchanged;
    damaged.remove("stretchMode");bad(damaged,"原长缺少模式");
    damaged=unchanged;damaged.remove("referenceLength");bad(damaged,"按原长时缺值");
    damaged=unchanged;damaged["preloadForce"]=1.;bad(damaged,"原长与预张力冲突");
    damaged=unchanged;damaged["restLengthScale"]=.99;bad(damaged,"原长与原长比冲突");
    damaged=unchanged;
    damaged["routeMode"]="Straight";damaged["elementCount"]=2;damaged["localJ"]=point(.0005);
    damaged["referenceLength"]=.0005;bad(damaged,"千分之一毫米以下的路径不接受换算");
    damaged["localJ"]=point(3.);damaged["referenceLength"]=3.*.05;bad(damaged,"原长恰好等于基准的百分之五");
    const QJsonArray invalid{0.,-1.,1.,true,"120",QJsonValue::Null,QJsonArray{},QJsonObject{},
                             std::numeric_limits<double>::infinity(),std::numeric_limits<double>::quiet_NaN()};
    int i=0;
    for (const auto& x:invalid) {
        damaged=unchanged;damaged["referenceLength"]=x;
        bad(damaged,"无效原长 "+QString::number(++i));
    }
}
} // namespace cable_length_tests
