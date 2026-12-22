#pragma once
#pragma execution_character_set("utf-8")
#include <algorithm>
#include <vector>
#include <cmath>
#include <QString>

namespace MxMotionExt {
// 第 25 项固定几何和工况的独立验收。遍历所有截面，不能只看终时与约束节点。
template<class Result>
bool pressHistory(const Result& r, QString& info) {
    const size_t n=r.frames.size();
    auto fail=[&](QString why) {info=why; return false;};
    if (n<2 || std::abs(r.frames.back().seconds-.1)>1e-9) return fail("终时或帧数不正确");
    const auto get=[&](const QString& key,const QString& unit) -> const std::vector<double>* {
        for (const auto& c:r.channels)
            if (c.sourceType=="flexibleCables" && c.sourceId==0 && c.variable==key &&
                c.unit==unit && c.components==1 && c.values.size()==n) return &c.values;
        return nullptr;
    };
    const auto* lengths=get("CenterlineLength","mm");
    const auto* forces=get("CableContactNormal","N");
    const auto* depths=get("CableContactDepth","mm");
    if (!lengths || !forces || !depths) return fail("中心线长、法向力或压入量通道缺失");
    double peakF=0.,peakD=0.,peakZ=0.,peakL=0.,peakY=0.;
    for (const auto& part:r.flexBodies) if (part.bodyId==-10000) {
        if (part.surfaceTriangles.size()<6 || part.nodePositions.size()!=n) return fail("无逐帧截面");
        const int sides=part.surfaceTriangles.at(5);
        if (sides!=8 && sides!=16) return fail("压头算例的圆截面异常");
        for (size_t i=0;i<n;++i) {
            const auto& row=part.nodePositions.at(i);
            const auto t=r.frames.at(i).seconds;
            const double l=lengths->at(i),f=forces->at(i),d=depths->at(i);
            const auto msg=QString("第 %1 帧  t=%2 s  L=%3 mm  F=%4 N  d=%5 mm").arg(int(i)+1).arg(t).arg(l).arg(f).arg(d);
            if (row.size()!=size_t(33*sides*3+6) || !(std::abs(t-.1*i/(n-1))<1e-8 &&
                l>159.9 && l<160.3 && f>=0 && f<3. && d>=0 && d<.21)) return fail(msg);
            if ((t<.018 || t>.085) && (f>1e-5 || d>1e-6)) return fail("非接触区间有残余载荷 "+msg);
            peakL=std::max(peakL,l);peakF=std::max(peakF,f);peakD=std::max(peakD,d);
            for (int j=0;j<33;++j) {
                auto center=[&](int k) {
                    double sum=0.;
                    for (int s=0;s<sides;++s) sum+=row[(j*sides+s)*3+k];
                    return sum/sides;
                };
                const auto x=center(0),y=center(1),z=center(2);
                const bool clamped=j==0 || j==8 || j==32;
                if (!(std::abs(y)<.01 && std::abs(x-j*5.)<.1 && z>39. && z<43.) ||
                    (clamped && (std::abs(x-j*5.)>.001 || std::abs(z-40.)>.001)) ||
                    (i+1==n && std::abs(z-40.)>.04))
                    return fail(msg+QString("  节点 %1 (%2, %3, %4)").arg(j+1).arg(x).arg(y).arg(z));
                peakY=std::max(peakY,std::abs(y));
                if (j==20) peakZ=std::max(peakZ,z);
            }
        }
        info=QString("%1 帧  ymax=%2 mm  zmax=%3 mm  Lmax=%4 mm  Fmax=%5 N  dmax=%6 mm")
            .arg(int(n)).arg(peakY).arg(peakZ).arg(peakL).arg(peakF).arg(peakD);
        return peakF>1. && peakD>.11 && peakZ>41.8 && peakZ<41.95 && std::abs(lengths->back()-160.)<.03;
    }
    return fail("无压头圆线");
}
} // namespace MxMotionExt
