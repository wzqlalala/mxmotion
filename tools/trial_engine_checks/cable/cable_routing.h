#pragma once
#include "NativeCableRouteSearch.h"
#include "cable_stations.h"
#include <QElapsedTimer>

namespace cable_routing_tests {
namespace cr=MotionOcc::CableRoute;
using cr::Vec;
inline void box(cr::Space& s,int id,const Vec& a,const Vec& b) {
    std::vector<double> v;
    for (int i=0;i<8;++i)
        for (int j=0;j<3;++j) v.push_back((i&(1<<j))?b[j]:a[j]);
    require(s.add(id,v,{0,1,2, 2,1,3, 4,6,5, 5,6,7, 0,4,5, 0,5,1, 2,3,7, 7,6,2,
                        0,2,6, 0,6,4, 1,5,7, 1,7,3}),"障碍装载失败");
}
inline QJsonObject initial() {
    auto o=MotionOcc::newCableGeometry("flexibleCables",0);
    o["id"]=1;o["localI"]=cr::position({0,0,25});o["localJ"]=cr::position({200,0,25});
    o["elementCount"]=32;o["minimumBendRadius"]=15.;o["outerDiameter"]=4.;
    o["routeMode"]="Straight";
    return cr::replaceControls(o,{{{0.,0.,25.},{}},cr::freePoint({35,-5,63}),cr::freePoint({80,5,91}),
        cr::freePoint({120,5,91}),cr::freePoint({165,-5,63}),{{200.,0.,25.},{}}});
}
inline void run() {
    cr::Space empty;
    require(empty.build(),"空环境初始化");
    auto row=initial();
    const auto original=row;
    auto straight=row;straight["routeMode"]="Straight";straight["waypoints"]=QJsonArray{};
    cr::Limits opt;opt.gapMm=2.;opt.minRadiusMm=15.;
    const auto result=cr::optimize(row,empty,opt);
    test("无障碍退化为直线",result.available() && result.row==straight &&
         std::abs(result.result.bend.lengthMm-200.)<1.e-8 && !result.result.bend.curved(),result.issue);
    test("不回写输入与不虚构优化",row==original && !cr::optimize(straight,empty,opt).available());
    cr::Space space;
    box(space,0,{66,-23,0},{134,23,51});
    box(space,1,{-30,-65,-6},{230,65,0});
    require(space.build(),"实体预处理失败");
    test("直连穿盒",!cr::inspect(straight,&space).passes(opt));
    QElapsedTimer timer;timer.start();
    const auto best=cr::optimize(row,space,opt);
    const auto r=cr::inspect(best.row,&space);
    test("绕开接线盒并缩短",best.available() && r.passes(opt) && r.bend.lengthMm<245. &&
         best.initial.passes(opt) && best.initial.bend.lengthMm>249. && best.visited>0,
         QString("%1 耗时 %2 ms 迭代 %3 候选 %4 长度 %5 -> %6 净距 %7 R %8 %9").arg(best.issue).arg(timer.elapsed())
         .arg(best.visited).arg(best.checked).arg(best.initial.bend.lengthMm).arg(r.bend.lengthMm)
         .arg(r.lowerGapMm).arg(r.bendRadius()).arg(QString::fromUtf8(QJsonDocument(best.row["waypoints"].toArray()).toJson(QJsonDocument::Compact))));
    if (best.available()) {
        test("原长模式与安装端不变",best.row["localI"]==row["localI"] && best.row["localJ"]==row["localJ"] &&
                best.row["bodyIId"]==row["bodyIId"] && best.row["bodyJId"]==row["bodyJId"] &&
                best.row["restLengthScale"]==row["restLengthScale"] && best.row["elementCount"]==32);
        // 独立解析盒体距离，不使用三角网格查询。
        double d=1.e20;
        for (size_t k=1;k<r.nodes.size();++k) for (int i=0;i<=200;++i) {
            const auto p=cr::mix(r.nodes[k-1],r.nodes[k],i/200.);
            const Vec e{std::max(0.,std::abs(p[0]-100.)-34.),std::max(0.,std::abs(p[1])-23.),
                        std::max(0.,std::abs(p[2]-25.5)-25.5)};
            d=std::min({d,cr::norm(e)-2.,p[2]-2.});
        }
        test("独立实体净距",d>=2. && r.lowerGapMm<d+1.e-8,QString::number(d,'g',12));
    }
    {
        auto fixed=cable_station_tests::cable();
        auto k=cr::controls(fixed);
        k.insert(k.end()-1,cr::freePoint({98.,-10.,6.}));
        const auto m=cr::replaceControls(fixed,k);
        const auto plain=cr::optimize(m,empty,{});
        test("保留中夹及其材料位置",plain.available() && plain.row==fixed,plain.issue);
        auto pin=opt;pin.keepVia=true;pin.minRadiusMm=0.;
        test("保留所有途经点",!cr::optimize(m,empty,pin).available());
    }
    auto pinned=opt;pinned.keepVia=true;
    test("不允许删除必经点",!cr::optimize(row,space,pinned).available());
    auto blocked=straight;blocked["localI"]=cr::position({100,0,20});
    auto none=cr::optimize(blocked,space,opt);
    test("实体内部的端点",!none.available() && none.issue.contains("首端"));
    auto bad=opt;bad.minRadiusMm=1.e8;
    test("弯曲下限过高",!cr::optimize(straight,space,bad).available());
    auto rect=straight;rect["sectionMode"]="Rectangular";rect["widthY"]=8.;rect["thicknessZ"]=6.;
    test("排线按截面外接圆",std::abs(cr::sectionRadius(rect)-5.)<1.e-9);
    auto direct=row;direct["sectionMode"]="DirectRigidity";direct["visualDiameter"]=6.;
    test("可视尺寸不替代检查外径",!cr::optimize(direct,space,opt).available());
    direct["inspectionDiameter"]=5.;
    test("直接刚度的检查外径",cr::sectionRadius(direct)==2.5);
    std::atomic_bool cancel{true};
    const auto aborted=cr::optimize(row,space,opt,&cancel);
    test("已停止不提供可写候选",aborted.cancelled && !aborted.available() && aborted.row.isEmpty());
    cr::Space wall;
    box(wall,1,{99.99,-1000,-1000},{100.01,1000,1000});require(wall.build(),"薄板装载");
    const auto stopped=cr::optimize(straight,wall,opt);
    test("跨越搜索范围的薄板不得穿透",!stopped.available(),QString::number(stopped.visited));
}
} // namespace cable_routing_tests
