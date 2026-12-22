#pragma once
#include "flexible_regression.h"
#include "NativeMotionCables.h"
#include "NativeCableDefaults.h"
#include "NativeCableBend.h"
#include "NativeCableReport.h"

namespace cable_route_tests {
using V=motion::MotionVector<>;

inline void geometry() {
    NativeCableBend bend;
    const auto s = CableBendDetail::Segment(V(0,0,0),V(100,0,0),V(100,5,0),V(100,5,0));
    s.append(bend);
    const double expected=3000./std::pow(10025.,1.5);
    test("反弯中点曲率零仍检出两端",s.curvature(.5)<1.e-12 && std::abs(bend.maxCurvature-expected)<1.e-10 &&
         std::abs(bend.stationMm)<1.e-8 && bend.violates(1.01/expected) && !bend.violates(1./expected),
         QString("最大曲率 %1 /mm").arg(bend.maxCurvature));
    std::vector<V> points, slopes;
    std::vector<double> lengths;
    const double pi=std::acos(-1.);
    for (int i=0;i<=24;++i) {
        const double a=pi*i/48.;
        points.emplace_back(100.*std::cos(a),100.*std::sin(a),23.);
        slopes.emplace_back(-std::sin(a),std::cos(a),0.);
        if (i>0) lengths.push_back(100.*pi/48.);
    }
    const auto quarter=measureCableBend(points,slopes,lengths);
    test("四分之一圆弧 R100", std::abs(1./quarter.maxCurvature-100.)<.05 &&
         std::abs(quarter.lengthMm-50.*pi)<.001 && std::abs(quarter.point.z()-23.)<1.e-7,
         QString("最小半径 %1 mm 中心线长 %2 mm").arg(1./quarter.maxCurvature).arg(quarter.lengthMm));
    const V unit(1.,0.,0.);
    const auto line=measureCableBend({V(0.,1.,0.),V(100.,1.,0.)},{unit,unit});
    test("直线无有限半径",!line.curved() && !line.violates(100000.) && std::abs(line.lengthMm-100.)<1.e-8);
}

inline void routing() {
    using flexible_regression::point;
    auto doc=flexible_regression::fixture(point(1.));
    auto row=doc.entity("flexibleCables",1);
    row["routeMode"]="Waypoints";
    row["elementCount"]=4;
    const auto anchor=[](double x){return QJsonObject{{"point",point(x)},{"bodyId",0},{"clampMode","Pinned"}};};
    row["waypoints"]=QJsonArray{anchor(33.),anchor(34.)};
    for (const auto mode:{"Uniform","CurvatureAdaptive"}) {
        row["discretizationMode"]=mode;
        const auto grid=buildCableInitialPolyline(row,5);
        bool pass=grid.size()==5;
        for (const double x:{33.,34.})
            pass &= std::count_if(grid.begin(),grid.end(),[&](const V& pt){return std::abs(pt.x()-x)<1.e-10;})==1;
        for (size_t i=1;i<grid.size();++i) pass &= grid[i].x()>grid[i-1].x();
        test(QString("相邻夹具精确落点 %1").arg(mode),pass && cableRouteIssue(row).isEmpty());
    }
    row["elementCount"]=2;
    test("夹具多于中间网格节点时提示所需单元数",cableRouteIssue(row).contains("3"));
    row["elementCount"]=12;
    row["waypoints"]=QJsonArray{anchor(33.),anchor(33.)};
    test("相邻重复夹点不静默丢弃",cableRouteIssue(row).contains("重合"));
    const auto guide=[](double x){return QJsonObject{{"point",point(x)},{"clampMode","Free"}};};
    row["waypoints"]=QJsonArray{guide(.75e-6),anchor(-.75e-6)};
    MotionOcc::FlexibleCableLengths lengths;
    test("重复自由点不可掩盖首端夹具",cableRouteIssue(row).contains("重合") &&
         cableAnalysisIssue(row).contains("重合") && flexibleCableLengths(row,lengths).contains("重合"));
    row["waypoints"]=QJsonArray{guide(25.),guide(25.+.75e-6),anchor(25.-.75e-6)};
    test("中途去重后仍逐夹核对",cableAnalysisIssue(row).contains("路径点 3"));
    row["waypoints"]=QJsonArray{guide(25.),guide(25.+.75e-6),anchor(36.)};
    test("自由点允许去重且后续夹持有效",cableAnalysisIssue(row).isEmpty() && flexibleCableLengths(row,lengths).isEmpty());
    row["waypoints"]=QJsonArray{QJsonObject{{"point",point(15.)},{"clampMode","Free"}},anchor(23.)};
    row["formulation"]="CorotationalBeam";
    put(doc,"flexibleCables",row);
    const auto solved=solve(doc);
    const auto& mid=channel(solved,"flexibleCables",1,"ClampForce_2");
    const auto& fj=channel(solved,"flexibleCables",1,"ClampForceJ");
    const double expected=10000.*.1/77.;
    test("非等分中间夹具按路径点序号输出",std::abs(mid.at(mid.size()-3)-expected)<.01 &&
         std::abs(fj.at(fj.size()-3)+expected)<.01,QString("解析 %1 N 中夹 %2 N").arg(expected).arg(mid.at(mid.size()-3)));
}

inline QString data(const QString& path) {
    QFile file(path);
    return file.open(QIODevice::ReadOnly)?QString::fromUtf8(file.readAll()):QString();
}

inline void report(bool arch) {
    using flexible_regression::point;
    auto doc=flexible_regression::fixture(point(1.),arch);
    auto row=doc.entity("flexibleCables",1);
    row["name"]="=试件,\"预弯\"";
    if (arch) row["minimumBendRadius"]=350.;
    put(doc,"flexibleCables",row);
    auto r=solve(doc);
    const auto first=initialCableBend(row);
    const auto& curve=channel(r,"flexibleCables",1,"PeakCurvature");
    const auto& length=channel(r,"flexibleCables",1,"CenterlineLength");
    test("装配测量与求解初帧一致",hasCableBendData(&r) && std::abs(first.maxCurvature-curve.front())<1.e-9 &&
         std::abs(first.lengthMm-length.front())<1.e-8,QString("中心线长 %1 mm 最大曲率 %2").arg(length.front()).arg(curve.front()));
    const auto file=arch?QStringLiteral("bend-check.csv"):QStringLiteral("straight-check.csv");
    QString msg;
    if (arch) {
        const auto& radius=channel(r,"flexibleCables",1,"MinBendRadius");
        const auto& percent=channel(r,"flexibleCables",1,"BendUtilization");
        test("预弯时几何曲率和材料弯矩分开",radius.front()>0. && std::abs(radius.front()*curve.front()-1.)<1.e-9 &&
             percent.front()>100. && channel(r,"flexibleCables",1,"MaxBendingMoment").front()<1.e-7);
        row["minimumBendRadius"]=1.;
        put(doc,"flexibleCables",row);
    }
    const bool ok=exportCableBends(file,r,doc,1,2,msg);
    const auto saved=data(file);
    const auto lines=saved.trimmed().split('\n');
    test(arch?"区间导出按已求解的限值判断":"直线帧不写假半径",ok && lines.size()==3 && lines[1].startsWith("2,")
         && lines[2].startsWith("3,") && saved.contains("\"'=试件,\"\"预弯\"\"\"")
         && (arch ? (saved.contains(",350,") && saved.contains(",超限,")) : saved.contains(",,,,直线,,,,")),msg);
    if (!arch) return;
    auto corrupt=r;
    for (auto& c:corrupt.channels)
        if(c.variable=="BendStation") c.values.at(2)=std::numeric_limits<double>::quiet_NaN();
    test("非法帧取消写入并保留旧 CSV",!exportCableBends(file,corrupt,doc,0,2,msg) && data(file)==saved);
    for (auto& c:corrupt.channels)
        if(c.variable=="BendPoint") c.values.pop_back();
    test("不接受残缺通道",!exportCableBends(file,corrupt,doc,0,2,msg) && data(file)==saved);
    const auto b=std::find_if(r.channels.begin(),r.channels.end(),[](const auto& c){return c.variable=="PeakCurvature";});
    require(b!=r.channels.end(),"缺少曲率");
    const auto duplicate=*b;
    r.channels.push_back(duplicate);
    test("不接受重复通道",!exportCableBends(file,r,doc,0,2,msg) && data(file)==saved);
}
} // namespace cable_route_tests

inline void checkCableRoute() {
    using namespace cable_route_tests;
    geometry();
    routing();
    report(false);
    report(true);
}
