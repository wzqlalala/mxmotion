#pragma once

#include <array>
#include <cmath>

namespace MxMotionExt::Migration {

// 标准轮实例的实测几何，以轮轴为 Z。只有缺少显式质量属性时才用该截面估计惯量。
// 轮缘由直槽壁和分段圆底组成。几何、质量积分共用同一组轮廓坐标。
struct GroovedRim {
    double outer,width,depth,groove,angle;
    struct Point {double x,y;};
    double bore() const {return .75*outer;}
    double flagWidth() const {return width*.1;}
    double shoulder() const {
        return groove*std::cos(angle)+(depth-groove*(1.-std::sin(angle)))*std::tan(angle);
    }
    bool valid() const {
        return outer>4.*depth && depth>0 && groove>0 && angle>0 && angle<.5*std::acos(-1.) &&
            depth>groove*(1-std::sin(angle)) && width>2*shoulder();
    }
    std::array<Point,6> section() const {
        const double phi=.5*std::acos(-1.)-angle;
        auto part=[&](double t) {
            return Point{outer-depth+groove*(1.-std::cos(t)),groove*std::sin(t)};
        };
        return {part(phi/9.),part(phi/3.),part(2*phi/3.),part(phi),Point{outer,shoulder()},Point{outer,.5*width}};
    }
    // 内侧随动的薄片给出绕向，质量和偏心矩按其实际面积计算。
    std::array<Point,8> indicator() const {
        const double da=std::acos(-1.)/9.;
        auto at=[&](int i,double ratio) {
            return Point{ratio*outer*std::cos(i*da),ratio*outer*std::sin(i*da)};
        };
        return {at(0,.625),at(1,.625),at(2,.625),at(2,.75),at(3,.5),at(2,.5),at(1,.5),at(0,.5)};
    }
};

} // namespace MxMotionExt::Migration
