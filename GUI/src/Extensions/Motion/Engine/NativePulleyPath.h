#pragma once
#pragma execution_character_set("utf-8")

#include "motion/core/Vector.h"

#include <QString>
#include <algorithm>
#include <cmath>
#include <limits>
#include <vector>

namespace MotionOcc::PulleyPath {

using V = motion::MotionVector<>;
constexpr double pi = 3.14159265358979323846;

struct Support {
    V center{0.,0.,0.};
    V axis{0.,0.,1.};  // 正向绕绳所对应的有向单位轴
    double radius = 0.;
};

// 从首端到尾端。left=-1 为首端，right=轮数为尾端。中间已脱离的滑轮不承担载荷。
struct Span {
    int left=-1, right=0;
    V start{0.,0.,0.}, end{0.,0.,0.};
    V gradient{0.,0.,0.};             // 对两端相对平移求导
    V coupleL{0.,0.,0.}, coupleR{0.,0.,0.}; // 偏斜切点沿轮槽移动造成的转角项
    double length=0.;
    // 直跨微分不含接触圆弧。随轮缘转动的点速中还要扣除切点在轮槽中的迁移。
    V straightGradient{0.,0.,0.};
    V straightCoupleL{0.,0.,0.}, straightCoupleR{0.,0.,0.};

    double straightRate(const V& vLeft,const V& vRight,const V& wLeft,const V& wRight) const {
        return straightGradient.Dot(vRight-vLeft)-straightCoupleL.Dot(wLeft)-straightCoupleR.Dot(wRight);
    }

    double rate(const V& vLeft,const V& vRight,const V& wLeft,const V& wRight) const {
        return gradient.Dot(vRight-vLeft) - coupleL.Dot(wLeft) - coupleR.Dot(wRight);
    }
};

struct Path {
    std::vector<V> tangentInWorld;
    std::vector<V> tangentOutWorld;
    std::vector<double> wrapAngleRad;
    std::vector<double> entryRad, exitRad;
    std::vector<double> spanLengthsMm;
    std::vector<bool> lifted;
    std::vector<Span> spans;
    double totalLengthMm = 0.;
    QString error;
};

inline V rotate(const V& v, const V& a, double angle)
{
    return v*std::cos(angle) + Vcross(a,v)*std::sin(angle);
}

inline V seed(const V& delta, const V& axis)
{
    auto e = Vcross(delta,axis);
    if (e.Length2() <= 1.e-24*delta.Length2())
        e = Vcross(std::abs(axis.x())<.8 ? V(1.,0.,0.) : V(0.,1.,0.),axis);
    return e.GetNormalized();
}

// 两轮异轴时，同时满足跨向量和左右两半径正交。只取两个切点都沿指定绕向行进的根。
inline bool skewRadii(const Support& a, const Support& b, V& left, V& right)
{
    const auto d = b.center-a.center;
    const auto l0 = seed(d,a.axis), r0 = seed(d,b.axis);
    const double tolerance = 2.e-12*std::max({1.,d.Length(),a.radius,b.radius});
    for (const double l : {0.,pi/2.,-pi/2.,pi}) {
        for (const double r : {0.,pi/2.,-pi/2.,pi}) {
            left = rotate(l0,a.axis,l);
            right = rotate(r0,b.axis,r);
            for (int k=0;k<32;++k) {
                const auto diff = d + right*b.radius - left*a.radius;
                const auto tL = Vcross(a.axis,left), tR = Vcross(b.axis,right);
                const double f = left.Dot(diff), g = right.Dot(diff);
                const double u = tL.Dot(diff), v = tR.Dot(diff);
                const double residual = std::hypot(f,g);
                if (residual <= tolerance) {
                    if (u>tolerance && v>tolerance) return true;
                    break;
                }
                const double m = b.radius*left.Dot(tR), n = -a.radius*right.Dot(tL);
                const double det = u*v-m*n;
                if (std::abs(det) <= tolerance*tolerance) break;
                const double dl = (m*g-v*f)/det, dr = (n*f-u*g)/det;
                double scale = 1./std::max({1.,std::abs(dl),std::abs(dr)});
                bool improved = false;
                for (int j=0;j<12;++j,scale*=.5) {
                    const auto x=rotate(left,a.axis,dl*scale), y=rotate(right,b.axis,dr*scale);
                    const auto p=d+y*b.radius-x*a.radius;
                    if (std::hypot(x.Dot(p),y.Dot(p)) < residual) {
                        left=x;
                        right=y;
                        improved=true;
                        break;
                    }
                }
                if (!improved) break;
            }
        }
    }
    return false;
}

inline bool tangent(const Support& a, const Support& b, Span& result)
{
    const V offset=b.center-a.center;
    const double tol = 1.e-10*std::max({1.,a.radius,b.radius,offset.Length()});
    if (!(offset.Length()>tol)) return false;
    const bool hasL=a.radius>0., hasR=b.radius>0.;
    V left(0.,0.,0.), right(0.,0.,0.);
    if (hasL && hasR && Vcross(a.axis,b.axis).Length2()>1.e-22) {
        if (!skewRadii(a,b,left,right)) return false;
    } else if (hasL || hasR) {
        // 平行轮或单轮直接解内、外公切线。半径为零表示不包绕的点导向。
        const auto& axis=hasL ? a.axis : b.axis;
        const double sign=hasL && hasR && a.axis.Dot(b.axis)<0. ? -1. : 1.;
        const double axial=offset.Dot(axis);
        const auto proj=offset-axis*axial;
        const double distance=proj.Length(), difference=a.radius-sign*b.radius;
        if (distance<=std::abs(difference)+tol) return false;
        if (hasL && hasR && std::abs(axial)<=tol && distance < a.radius+b.radius-tol) return false;
        const auto u=proj/distance;
        const double x=difference/distance;
        const V dir=u*x-Vcross(axis,u)*std::sqrt(std::max(0.,1.-x*x));
        if (hasL) left=dir;
        if (hasR) right=dir*sign;
    }
    result.start=a.center+left*a.radius;
    result.end=b.center+right*b.radius;
    const V p=offset+right*b.radius-left*a.radius;
    result.length=p.Length();
    if (!(result.length>tol)) return false;
    const V u=p/result.length;
    const V tL=Vcross(a.axis,left), tR=Vcross(b.axis,right);

    // 设 f=(e左·p,e右·p)=0，K=∂f/∂φ。绳长微分包括两段圆弧的变化。
    // Kᵀ b = (R左(1-t左·u), -R右(1-t右·u))，消去两个切点的局部转角，
    // 得到与总绳长变化率功率共轭的力和力偶。平面内 b=0，退化为沿跨方向的拉力。
    const double k11=hasL ? p.Dot(tL) : result.length;
    const double k22=hasR ? p.Dot(tR) : result.length;
    const double k12=b.radius*left.Dot(tR), k21=-a.radius*right.Dot(tL);
    const double det=k11*k22-k12*k21;
    if (k11<=tol || k22<=tol || std::abs(det)<=tol*result.length) return false;
    const double l=a.radius*std::max(0.,1.-u.Dot(tL));
    const double r=-b.radius*std::max(0.,1.-u.Dot(tR));
    const double bl=(l*k22-r*k21)/det, br=(r*k11-l*k12)/det;
    result.gradient=u-left*bl-right*br;
    result.coupleL=Vcross(left,p)*bl;
    result.coupleR=Vcross(right,p)*br;
    // 只求 |p| 的微分时，转角偏导分别为 −R左 t左·u 和 R右 t右·u。
    // 与总长共用切点正交条件的雅可比，纯轮轴自转不会改变直跨长。
    const double fl=-a.radius*u.Dot(tL),fr=b.radius*u.Dot(tR);
    const double dl=(fl*k22-fr*k21)/det,dr=(fr*k11-fl*k12)/det;
    result.straightGradient=u-left*dl-right*dr;
    result.straightCoupleL=Vcross(left,p)*dl;
    result.straightCoupleR=Vcross(right,p)*dr;
    return std::isfinite(result.gradient.Length2()) && std::isfinite(result.straightGradient.Length2());
}

inline double arc(const V& entry, const V& exit, const Support& wheel)
{
    if (wheel.radius<=0.) return 0.;
    const auto u=(entry-wheel.center)/wheel.radius, v=(exit-wheel.center)/wheel.radius;
    const double alpha=std::atan2(wheel.axis.Dot(Vcross(u,v)),std::clamp(u.Dot(v),-1.,1.));
    if (std::abs(alpha)<1.e-11) return 0.;
    return alpha<0. ? alpha+2.*pi : alpha;
}

inline bool canLift(const Support& wheel, const Span& direct)
{
    const auto d=direct.end-direct.start;
    const auto proj=d-wheel.axis*wheel.axis.Dot(d);
    if (proj.Length2()<1.e-18) return false;
    const double f=(wheel.center-direct.start).Dot(proj)/proj.Length2();
    if (f<=0. || f>=1.) return false;
    const auto radial=Vcross(proj,wheel.axis).GetNormalized();
    return (direct.start-wheel.center).Dot(radial)>=wheel.radius-1.e-10*std::max(1.,wheel.radius);
}

// 投影相切时，把直跨上对应的点沿轴向移到轮槽平面。由此多出的折线长度只允许有舍入误差。
// 同时限制两侧斜率，防止某段极短、长差很小但轮上反力发生有限变化。
inline bool continuousLift(double left,double right,double gap,double axialCos)
{
    if (!(left>0. && right>0.) || !std::isfinite(gap)) return false;
    const double a=left-gap*axialCos, b=right+gap*axialCos;
    if (!(a>0. && b>0.)) return false;
    const double h2=gap*gap*std::max(0.,1.-axialCos*axialCos);
    constexpr double eps=std::numeric_limits<double>::epsilon();
    const double shortest=std::min(a,b);
    if (gap*gap>1024.*eps*shortest*shortest) return false;
    const double excess=h2/(std::sqrt(a*a+h2)+a)+h2/(std::sqrt(b*b+h2)+b);
    return excess<=64.*eps*(left+right);
}

inline Path compute(const V& anchorI, const V& anchorJ, const std::vector<V>& centers,
                    const std::vector<V>& axes, const std::vector<double>& radii,
                    const std::vector<int>& sides, const std::vector<bool>& keepWrap={},
                    const std::vector<double>& previous={}, const std::vector<bool>& previousLifted={})
{
    Path path;
    const int n=int(centers.size());
    if (n>16 || axes.size()!=centers.size() || radii.size()!=centers.size() || sides.size()!=centers.size()) {
        path.error=QStringLiteral("请检查滑轮数量、轴向和绕向。");
        return path;
    }
    const auto name=[&](int i) {
        return i<0 ? QStringLiteral("首端") : i==n ? QStringLiteral("尾端") :
            radii[i]>0. ? QStringLiteral("滑轮 %1").arg(i+1) : QStringLiteral("导向孔 %1").arg(i+1);
    };
    std::vector<Support> mounts(n+2);
    mounts[0].center=anchorI;
    mounts[n+1].center=anchorJ;
    for (int i=0;i<n;++i) {
        if (radii[i]<0. || !std::isfinite(radii[i]) || !(axes[i].Length2()>1.e-18)) {
            path.error=QStringLiteral("%1 的半径或轴向无效。").arg(name(i));
            return path;
        }
        mounts[i+1]={centers[i],axes[i].GetNormalized()*(sides[i]<0 ? -1. : 1.),radii[i]};
    }
    path.lifted.assign(n,false);
    path.tangentInWorld=centers;
    path.tangentOutWorld=centers;
    path.wrapAngleRad.assign(n,0.);
    path.entryRad.assign(n,0.);
    path.exitRad.assign(n,0.);
    path.spanLengthsMm.assign(n+1,0.);
    const auto connect=[&](int l,int r,Span& span) {
        span.left=l;
        span.right=r;
        return tangent(mounts[l+1],mounts[r+1],span);
    };
    for (int i=0;i<=n;++i) {
        Span span;
        if (!connect(i-1,i,span)) {
            path.error=QStringLiteral("%1与%2之间无法建立切线，请检查端点、轮距、半径和绕向。")
                       .arg(name(i-1),name(i));
            return path;
        }
        path.spans.push_back(span);
    }

    // 切点只能给出一圈内的角度。依据已接收帧选择最近的连续支，允许保留已绕的整圈；
    // 包角由正变负则需要脱离，不能用新的一圈补出负包角。
    const auto continuousArc = [&](int i, double principal) {
        if (i>=int(previous.size())) return principal;
        return principal + (2.*pi)*std::round((previous[i]-principal)/(2.*pi));
    };
    // 导向轮脱开时直接连接仍承载的相邻支点，再复核两侧切线。禁止虚构一段穿过轮心的绳。
    for (int pass=0;pass<n;++pass) {
        bool changed=false;
        for (int k=1;k<int(path.spans.size());++k) {
            const auto& l=path.spans[k-1];
            const auto& r=path.spans[k];
            const int i=l.right;
            if (radii[i]<=0. || (i<int(keepWrap.size()) && keepWrap[i])) continue;
            const auto& wheel=mounts[i+1];
            const double beta=arc(l.end,r.start,wheel);
            if (i<int(previous.size()) ? continuousArc(i,beta)>0. : (beta>0. && beta<=pi)) continue;
            Span direct;
            if (!connect(l.left,r.right,direct) || !canLift(wheel,direct)) continue;
            bool clear=true;
            for (int j=l.left+1;j<r.right;++j)
                if (!canLift(mounts[j+1],direct)) { clear=false; break; }
            if (!clear) continue;
            path.lifted[i]=true;
            path.spans[k-1]=direct;
            path.spans.erase(path.spans.begin()+k);
            changed=true;
            break;
        }
        if (!changed) break;
    }
    // 空间索沿轮槽的切点位于轮中心平面。仅在投影中相切，并不意味着三维直跨也经过该接触位置。
    // 初始布线可直接绕过轮。运动中改变接触状态前，检查脱离一侧的直跨，避免更新拓扑时索长突跳。
    for (int i=0;i<n && i<int(previous.size());++i) {
        const bool wasLifted=i<int(previousLifted.size()) && previousLifted[i];
        if (wasLifted==path.lifted[i]) continue;
        const auto& freeState=wasLifted ? previousLifted : path.lifted;
        int l=i-1, r=i+1;
        while (l>=0 && l<int(freeState.size()) && freeState[l]) --l;
        while (r<n && r<int(freeState.size()) && freeState[r]) ++r;
        const auto& wheel=mounts[i+1];
        Span direct;
        QString reason;
        if (connect(l,r,direct)) {
            const auto d=direct.end-direct.start;
            const auto proj=d-wheel.axis*d.Dot(wheel.axis);
            if (proj.Length2()>1.e-18) {
                const double f=(wheel.center-direct.start).Dot(proj)/proj.Length2();
                const double gap=(d*f-(wheel.center-direct.start)).Dot(wheel.axis);
                if (continuousLift(f*direct.length,(1.-f)*direct.length,gap,
                                   d.Dot(wheel.axis)/direct.length)) continue;
                if (f>0. && f<1.)
                    reason=QStringLiteral("轮槽轴向偏差为 %1 mm。").arg(std::abs(gap),0,'g',6);
            }
        }
        path.error=QStringLiteral("滑轮 %1 %2时，直跨与轮槽在空间中不相切。%3请检查轮槽位置、绕向和相邻支点。")
            .arg(i+1).arg(wasLifted?QStringLiteral("回槽"):QStringLiteral("脱离")).arg(reason);
        return path;
    }
    for (const auto& s : path.spans) {
        const int l=s.left, r=s.right;
        const auto u=(s.end-s.start)/s.length;
        if (l>=0) {
            path.tangentOutWorld[l]=s.start;
            if (radii[l]>0.) path.exitRad[l]=std::asin(std::clamp(u.Dot(axes[l].GetNormalized()),-1.,1.));
        }
        if (r<n) {
            path.tangentInWorld[r]=s.end;
            if (radii[r]>0.) path.entryRad[r]=std::asin(std::clamp(u.Dot(axes[r].GetNormalized()),-1.,1.));
        }
        path.totalLengthMm+=s.length;
        for (int j=l+1;j<=r;++j) {
            path.spanLengthsMm[j]=s.length/double(r-l);
            if (j<r) {
                const V pt=s.start+(s.end-s.start)*(double(j-l)/(r-l));
                path.tangentInWorld[j]=path.tangentOutWorld[j]=pt;
            }
        }
    }
    for (int i=0;i<n;++i) {
        if (radii[i]<=0.) continue;
        const double beta=path.lifted[i] ? 0. :
            continuousArc(i,arc(path.tangentInWorld[i],path.tangentOutWorld[i],mounts[i+1]));
        if (beta<0.) {
            path.error=QStringLiteral("滑轮 %1 的包角将小于零，不能自动增加整圈。请检查绕向、相邻切线与脱离设置。").arg(i+1);
            return path;
        }
        if (i<int(previous.size()) && std::abs(beta-previous[i])>=pi-1.e-10) {
            path.error=QStringLiteral("滑轮 %1 的单步包角变化达到半圈，无法确定绕向。请减小步长。").arg(i+1);
            return path;
        }
        path.wrapAngleRad[i]=beta;
        path.totalLengthMm+=radii[i]*beta;
    }
    return path;
}

} // namespace MotionOcc::PulleyPath
