#pragma once

#include <algorithm>
#include <cmath>

namespace motion {
namespace fea {

// 弦长参数 u。按 1/4、1/2、3/4 弦长处的法向位移给定修形量。
// 附加项在两端的值与一阶导数均为零，因此不改变安装点或插头方向。
struct CableArch {
    double quarterMm=0.;
    double middleMm=0.;
    double threeQuarterMm=0.;
    static constexpr double pi() {return 3.14159265358979323846;}
    bool regular() const {
        return std::isfinite(quarterMm) && std::isfinite(middleMm) && std::isfinite(threeQuarterMm);
    }
    bool original() const {return quarterMm==0. && middleMm==0. && threeQuarterMm==0.;}
    double height(double h,double u) const {
        if (u<=0. || u>=1.) return 0.;
        const double s=std::sin(pi()*u);
        if (original()) return h*s;
        const double a=2.*(quarterMm+threeQuarterMm)-middleMm;
        const double b=middleMm-a;
        const double d=2.*(threeQuarterMm-quarterMm);
        return h*s+s*s*(a+b*s*s+d*(2.*u-1.));
    }
    double derivative(double h,double u) const {
        if (u<=0.) return pi()*h;
        if (u>=1.) return -pi()*h;
        const double g=pi()*std::cos(pi()*u);
        if (original()) return h*g;
        const double s=std::sin(pi()*u);
        const double a=2.*(quarterMm+threeQuarterMm)-middleMm;
        const double b=middleMm-a;
        const double d=2.*(threeQuarterMm-quarterMm);
        return h*g+2.*s*g*(a+2.*b*s*s+d*(2.*u-1.))+2.*d*s*s;
    }
    // 设计长度按解析弧长积分。单元离散后的初始长度另由实际求解帧给出。
    double length(double chordMm,double h) const {
        constexpr int n=128;
        double sum=0.;
        for (int k=0;k<=n;++k)
            sum+=(k==0 || k==n?1.:(k%2?4.:2.))*std::hypot(chordMm,derivative(h,double(k)/n));
        return sum/(3.*n);
    }
};

} // namespace fea
} // namespace motion
