#pragma once
#pragma execution_character_set("utf-8")
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <cstddef>

namespace MxMotionCore::CableEnvelopeGrid {
using Point = std::array<double,3>;

// 所有输入按网格边长归一。求线段与半径 r 的球的和在一行体素内的 X 投影。
// 在 Y、Z 穿越格面时分段。每段到矩形的平方距离为一元二次式，
// x(t) ± sqrt(r² - d²(t)) 的极值只可能在可行域两端或各自的驻点上。
inline bool project(const Point& a, const Point& b, double r, int y, int z, double& xmin, double& xmax) {
    const double dy=b[1]-a[1],dz=b[2]-a[2],dx=b[0]-a[0];
    double cut[6]={0.,1.};
    int n=2;
    const auto split=[&](double start, double velocity, int side) {
        if (velocity==0.) return;
        for (int k=0;k<2;++k) {
            const double t=(side+k-start)/velocity;
            if (t>0. && t<1.) cut[n++]=t;
        }
    };
    split(a[1],dy,y);split(a[2],dz,z);
    std::sort(cut,cut+n);
    xmin=std::numeric_limits<double>::infinity();
    xmax=-xmin;
    for (int i=1;i<n;++i) {
        const double low=cut[i-1],high=cut[i];
        if (!(high>low)) continue;
        const double mid=(low+high)*.5;
        const auto line=[&](double start,double slope,int side) {
            const double p=start+slope*mid;
            if (p<side) return std::array<double,2>{start-side,slope};
            if (p>side+1) return std::array<double,2>{start-(side+1),slope};
            return std::array<double,2>{0.,0.};
        };
        const auto f=line(a[1],dy,y),g=line(a[2],dz,z);
        const double aa=f[1]*f[1]+g[1]*g[1],ab=f[1]*f[0]+g[1]*g[0];
        const auto remain=[&](double t) {
            const double u=f[0]+t*f[1],v=g[0]+t*g[1];
            return r*r-u*u-v*v;
        };
        // 最近点落在区间外时先用端点判断，避免远处投影参数的消去误差。
        const double t0=aa>0. ? -ab/aa : mid;
        const double nearest=std::clamp(t0,low,high);
        if (remain(nearest)<=0.) continue;
        const auto take=[&](double t) {
            const double res=remain(t);
            if (res<0.) return;
            const double x=a[0]+dx*t, half=std::sqrt(res);
            xmin=std::min(xmin,x-half);
            xmax=std::max(xmax,x+half);
        };
        take(low);take(high);
        if (aa>0.) {
            const double w=std::sqrt(std::max(0.,remain(t0)));
            const double dt=dx/std::hypot(dx,std::sqrt(aa))*w/std::sqrt(aa);
            take(std::clamp(t0-dt,low,high));
            take(std::clamp(t0+dt,low,high));
            take(nearest);
        }
    }
    return xmax>xmin;
}

// 按较长的侧向投影拆分，仅缩小候选行范围，几何仍是原始线段。
// 先筛选行数和坐标范围，再转整数。回调负责合并 X 区间和检查取消。
template<class Add>
bool rasterize(Point a,Point b,double r,size_t& budget,Add add) {
    if (!(r>0. && r<=256.)) return false;
    for (int k=0;k<3;++k)
        if (!(std::abs(a[k])+r<1.e8 && std::abs(b[k])+r<1.e8)) return false;
    // 正向和反向线缆采用同一舍入顺序，避免恰落格面时出现一格差异。
    if (b<a) std::swap(a,b);
    const auto extent=std::max(std::abs(b[1]-a[1]),std::abs(b[2]-a[2]));
    const int parts=std::max(1,int(std::ceil(extent/std::max(6.,r))));
    if (size_t(parts)>budget) return false;
    auto left=a;
    for (int part=1;part<=parts;++part) {
        auto right=b;
        if (part!=parts) for (int k=0;k<3;++k) right[k]=a[k]+(b[k]-a[k])*(double(part)/parts);
        const int y0=int(std::floor(std::min(left[1],right[1])-r));
        const int y1=int(std::ceil(std::max(left[1],right[1])+r));
        const int z0=int(std::floor(std::min(left[2],right[2])-r));
        const int z1=int(std::ceil(std::max(left[2],right[2])+r));
        const auto rows=size_t(y1-y0)*size_t(z1-z0);
        if (budget<rows) return false;
        budget-=rows;
        for (int z=z0;z<z1;++z) for (int y=y0;y<y1;++y) {
            double x0,x1;
            if (!project(left,right,r,y,z,x0,x1)) continue;
            const int lo=int(std::floor(x0)),hi=int(std::ceil(x1));
            if (hi>lo && !add(z,y,lo,hi)) return false;
        }
        left=right;
    }
    return true;
}
} // namespace MxMotionCore::CableEnvelopeGrid
