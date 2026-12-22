#pragma once
#pragma execution_character_set("utf-8")

#include <algorithm>
#include <cstddef>
#include <vector>

namespace MotionOcc::CableField {

// 只缓存分段输出，不保存指向当前工程的引用。各帧共享一套截面拓扑，原结果可独立关闭或重开。
struct Contour {
    enum { Utilization=40, Curvature=41, Moment=42, Torsion=43, NormalStrain=44, NormalStress=45 };
    int samples=0;
    int elements=0;
    int sides=0;
    double limit=0.;
    std::vector<double> curvature,moment,torsion;
    std::vector<double> normalStrain;
    double modulusMPa=0.;

    static bool field(int q) {return q>=Utilization && q<=NormalStress;}
    bool supports(int q) const {
        return elements>0 && (q==Curvature || q==Moment || (q==Utilization && limit>0.) ||
                              (q==Torsion && !torsion.empty()) ||
                              ((q==NormalStrain || q==NormalStress) && !normalStrain.empty() && modulusMPa>0.));
    }
    double get(int q,int frame,int element) const {
        const auto i=std::size_t(frame)*elements+element;
        if (q==NormalStrain) return 100.*normalStrain[i];
        if (q==NormalStress) return modulusMPa*normalStrain[i];
        if (q==Moment) return moment[i];
        if (q==Torsion) return torsion[i];
        return q==Utilization?100.*limit*curvature[i]:curvature[i];
    }
    // 截面取两侧较大的分段极值，保留局部峰值。动画仅在时间轴两个输出帧之间作线性插值。
    template<class Array>
    bool project(int q,int left,int right,double alpha,Array& dst) const {
        if (!supports(q) || left<0 || right<0 || left>=samples || right>=samples ||
            std::size_t(dst.size())!=std::size_t(elements+1)*sides+2) return false;
        const auto ring=[&](int f,int j) {
            if (j==0) return get(q,f,0);
            if (j==elements) return get(q,f,j-1);
            return std::max(get(q,f,j-1),get(q,f,j));
        };
        using T=typename Array::value_type;
        for (int j=0;j<=elements;++j) {
            const double a=ring(left,j);
            const auto value=static_cast<T>(a+alpha*(ring(right,j)-a));
            std::fill_n(dst.begin()+j*sides,sides,value);
        }
        dst[dst.size()-2]=dst[0];
        dst[dst.size()-1]=dst[dst.size()-3];
        return true;
    }
};
} // namespace MotionOcc::CableField
