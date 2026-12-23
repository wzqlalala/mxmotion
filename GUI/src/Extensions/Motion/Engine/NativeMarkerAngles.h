#pragma once
#include "motion/core/Quaternion.h"
#include <cmath>
#include <stdexcept>

namespace MotionOcc {
// 按测量轴的右手顺序，将 I 的下一根轴投影到 J 的法平面。分量是弧度。
inline double markerProjectedAngle(const motion::Quaternion& i,const motion::Quaternion& j,int axis,double previous)
{
    const auto q=j.GetConjugate()*i;
    using V=motion::MotionVector<>;
    const auto p=q.Rotate(axis==0?V(0,1,0):axis==1?V(0,0,1):V(1,0,0));
    const double x=axis==0?p.y():axis==1?p.z():p.x();
    const double y=axis==0?p.z():axis==1?p.x():p.y();
    if (!(std::hypot(x,y)>1.e-10)) throw std::runtime_error("角位移参考轴投影退化，请检查标记点方向。");
    const auto raw=std::atan2(y,x);
    const double turn=2.*std::acos(-1.);
    if (!std::isfinite(previous)) return raw;
    return raw+turn*std::round((previous-raw)/turn);
}
} // namespace MotionOcc
