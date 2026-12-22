#pragma once

#include "motion/core/Vector.h"
#include "motion/fea/CableArch.h"
#include "motion/core/Matrix33.h"
#include <stdexcept>
#include <array>
#include <algorithm>
#include <cmath>
#include <vector>

namespace motion {
namespace fea {

struct CableBend {
    double lengthMm = 0.0;
    double maxCurvature = 0.0;
    double stationMm = 0.0;
    motion::MotionVector<> point{0.,0.,0.};

    bool curved() const { return maxCurvature > 1e-12; }
    bool violates(double minRadiusMm) const {
        return minRadiusMm>0. && maxCurvature*minRadiusMm > 1.0+1e-9;
    }
};

// 当前帧的单元弧长和最大曲率位置。弧长坐标从整根线缆的首端起算。
struct CableArcSample {
    double firstMm = 0.;
    double lastMm = 0.;
    double peakMm = 0.;
    double curvaturePerMm = 0.;
    motion::MotionVector<> pointMm{0.,0.,0.};
};

namespace CableBendDetail {
using V = motion::MotionVector<>;

// 以两个端点和端部切向导数定义三次中心线，参数区间 [0,1]。
struct Segment {
    V origin, a, b, c;

    Segment(const V& p, const V& next, const V& start, const V& end)
        : origin(p), a(start), b((next-p)*3.0-start*2.0-end), c(start+end-(next-p)*2.0) {}

    V point(double u) const { return origin + (a+(b+c*u)*u)*u; }
    V tangent(double u) const { return a+(b*2.0+c*(3.0*u))*u; }
    double curvature(double u) const {
        const auto t=tangent(u);
        const auto tt=t.Length2();
        if (tt<1.e-24) return 0.;
        return Vcross(t,b*2.0+c*(6.0*u)).Length()/(std::sqrt(tt)*tt);
    }

    double length(double end) const {
        // 两段五点高斯积分。最弯位置也使用相同的弧长定义。
        double out=0.;
        const double span=end*.25;
        for (int half=0;half<2;++half) {
            const double m=(2*half+1)*span;
            const auto pair=[&](double x) {
                return tangent(m-x*span).Length()+tangent(m+x*span).Length();
            };
            out+=.568888888888889*tangent(m).Length()+.478628670499366*pair(.538469310105683)
               +.236926885056189*pair(.906179845938664);
        }
        return span*out;
    }

    void append(CableBend& r) const {
        // 扫描两端及内部。局部峰值逐个细化，避免漏掉中点曲率为零的反向弯折。
        constexpr int intervals=16;
        std::array<double,intervals+1> k{};
        double best=r.maxCurvature;
        double at=-1.;
        auto consider=[&](double u,double value){
            if (value>best*(1.+1.e-12)) {best=value;at=u;}
        };
        for (int i=0;i<=intervals;++i) {
            const double u=double(i)/intervals;
            k[i]=curvature(u);
            consider(u,k[i]);
        }
        for (int i=1;i<intervals;++i) {
            if (k[i]<1.e-12 || k[i]<=k[i-1] || k[i]<k[i+1]) continue;
            double left=double(i-1)/intervals,right=double(i+1)/intervals;
            for (int step=0;step<28;++step) {
                const double x=left+(right-left)/3., y=right-(right-left)/3.;
                if (curvature(x)<curvature(y)) left=x;
                else right=y;
            }
            const double u=.5*(left+right);
            consider(u,curvature(u));
        }
        if (at>=0. && best>1.e-12) {
            r.maxCurvature=best;
            r.stationMm=r.lengthMm+length(at);
            r.point=point(at);
        }
        r.lengthMm+=length(1.);
    }
};
} // namespace CableBendDetail

// 索采用求解单元的参考长度和位置梯度。共旋梁使用节点截面方向和当前弦长重建中心线。
inline CableBend measureCableBend(const std::vector<motion::MotionVector<>>& points,
                                      const std::vector<motion::MotionVector<>>& slopes,
                                      const std::vector<double>& referenceLengths = {},
                                      std::vector<CableArcSample>* arcs = nullptr) {
    if (arcs) arcs->clear();
    CableBend out;
    if (points.size()<2 || points.size()!=slopes.size()) return out;
    out.point=points.front();
    for (std::size_t i=0;i+1<points.size();++i) {
        const double l=i<referenceLengths.size() ? referenceLengths[i] : (points[i+1]-points[i]).Length();
        if (l<=1e-12) continue;
        CableBendDetail::Segment curve(points[i],points[i+1],slopes[i]*l,slopes[i+1]*l);
        if (!arcs) {
            curve.append(out);
            continue;
        }
        CableBend local;
        local.point=points[i];
        curve.append(local);
        arcs->push_back({out.lengthMm, out.lengthMm+local.lengthMm, out.lengthMm+local.stationMm,
                         local.maxCurvature, local.point});
        if (local.maxCurvature > out.maxCurvature*(1.+1.e-12)) {
            out.maxCurvature=local.maxCurvature;
            out.stationMm=out.lengthMm+local.stationMm;
            out.point=local.point;
        }
        out.lengthMm+=local.lengthMm;
    }
    return out;
}

struct CableFrameOptions {
    bool arch = false;
    bool arcDerivative = true;
    bool useSectionY = false;
    double archHeightMm = 25.;
    CableArch profile;
    motion::MotionVector<> archDirection{0.,0.,1.};
    motion::MotionVector<> sectionY{0.,1.,0.};
};

namespace CableBendDetail {
inline motion::MotionVector<> normalizedOr(const motion::MotionVector<>& v, const motion::MotionVector<>& fallback)
{
    const double len = v.Length();
    if (std::isfinite(len) && len > 1e-12)
        return v / len;
    const double flen = fallback.Length();
    return (flen > 1e-12) ? (fallback / flen) : motion::MotionVector<>(0, 0, 1);
}

inline motion::MotionVector<> orthogonalUnit(const motion::MotionVector<>& t)
{
    const motion::MotionVector<> unitT = normalizedOr(t, motion::MotionVector<>(1, 0, 0));
    motion::MotionVector<> cand = (std::abs(unitT.z()) < 0.85) ? motion::MotionVector<>(0, 0, 1) : motion::MotionVector<>(0, 1, 0);
    motion::MotionVector<> ortho = Vcross(unitT, cand);
    if (ortho.Length() < 1e-10)
        ortho = Vcross(unitT, motion::MotionVector<>(1, 0, 0));
    return ortho.GetNormalized();
}

} // namespace CableBendDetail

// 无扭转平行搬移。拱线使用解析切向；分段路径支持不等长弦。
inline std::vector<motion::MotionQuaternion<>> cableSectionFrames(const std::vector<motion::MotionVector<>>& pts,
                                                          std::vector<motion::MotionVector<>>* outTangents = nullptr,
                                                          const CableFrameOptions& options = {})
{
    using namespace CableBendDetail;
    constexpr double kPi = 3.14159265358979323846;
    if (pts.size()<2) throw std::invalid_argument("线缆至少需要两个节点。");
    const int n = static_cast<int>(pts.size());
    std::vector<motion::MotionVector<>> tangents(n, motion::MotionVector<>(1, 0, 0));
    const bool arch = options.arch && n > 1;
    motion::MotionVector<> span, normal;
    if (arch) {
        span = pts.back() - pts.front();
        const auto chord = normalizedOr(span, {1, 0, 0});
        const auto up = options.archDirection;
        normal = normalizedOr(up - chord * up.Dot(chord), orthogonalUnit(chord));
        if (options.profile.original()) normal=normal*(kPi * options.archHeightMm);
    }
    for (int i = 0; i < n; ++i) {
        motion::MotionVector<> dir(1, 0, 0);
        if (i == 0 && n > 1) dir = pts[1] - pts[0];
        else if (i == n - 1 && n > 1) dir = pts[n - 1] - pts[n - 2];
        else if (n > 2) dir = pts[i + 1] - pts[i - 1];
        if (arch && span.Length2() > 1.e-12) {
            // 拱线节点用解析切线。只取相邻弦会让粗网格的首尾曲率严重失真。
            const double u = std::max(0.,std::min(1.,(pts[i] - pts.front()).Dot(span) / span.Length2()));
            dir = span + normal * (options.profile.original()?std::cos(kPi*u):options.profile.derivative(options.archHeightMm,u));
        } else if (options.arcDerivative && n > 2) {
            // 对不等长夹具分段，用弧长参数的三点差分求切向。
            const int k = std::max(1,std::min(n-2,i));
            const auto left = pts[k] - pts[k-1];
            const auto right = pts[k+1] - pts[k];
            const double h1 = left.Length(), h2 = right.Length();
            if (h1 > 1.e-8 && h2 > 1.e-8) {
                const auto u = left / h1, v = right / h2;
                const auto gradient = (v - u) / (h1 + h2);
                if (i == 0) dir = u - gradient * h1;
                else if (i == n-1) dir = v + gradient * h2;
                else dir = u + gradient * h1;
            }
        }
        tangents[i] = normalizedOr(dir, (i > 0) ? tangents[i - 1] : motion::MotionVector<>(1, 0, 0));
    }
    if (outTangents)
        *outTangents = tangents;

    std::vector<motion::MotionQuaternion<>> rots(n, motion::QUNIT);
    motion::MotionVector<> xAxis = tangents[0];
    motion::MotionVector<> yAxis = orthogonalUnit(xAxis);
    if (options.useSectionY) {
        const auto y = options.sectionY;
        yAxis = normalizedOr(y - xAxis * y.Dot(xAxis), yAxis);
    }
    motion::MotionVector<> zAxis = Vcross(xAxis, yAxis).GetNormalized();
    yAxis = Vcross(zAxis, xAxis).GetNormalized();
    {
        motion::MotionMatrix33<> m;
        m.Set_A_axis(xAxis, yAxis, zAxis);
        rots[0] = m.Get_A_quaternion();
    }
    for (int i = 1; i < n; ++i) {
        const motion::MotionVector<> prevX = xAxis;
        xAxis = tangents[i];
        const motion::MotionVector<> cross = Vcross(prevX, xAxis);
        const double dot = std::max(-1.,std::min(1.,prevX.Dot(xAxis)));
        const double crossLen = cross.Length();
        if (crossLen > 1e-10) {
            const double ang = std::atan2(crossLen, dot);
            motion::MotionQuaternion<> dq;
            dq.Q_from_AngAxis(ang, cross / crossLen);
            yAxis = dq.Rotate(yAxis);
        } else if (dot < 0.0) {
            yAxis = -yAxis;
        }
        zAxis = Vcross(xAxis, yAxis).GetNormalized();
        yAxis = Vcross(zAxis, xAxis).GetNormalized();
        motion::MotionMatrix33<> m;
        m.Set_A_axis(xAxis, yAxis, zAxis);
        rots[i] = m.Get_A_quaternion();
    }
    return rots;
}

} // namespace fea
} // namespace motion
