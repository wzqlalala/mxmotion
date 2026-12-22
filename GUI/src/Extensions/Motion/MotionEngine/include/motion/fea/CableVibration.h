#pragma once
// 已接受的中心线时程，mm、s、Hz。参考端只消除同一世界方向的平移，不构造随动标架。
#include "motion/fea/CableClearance.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <utility>
#include <vector>

namespace motion {
namespace fea {
namespace CableVibration {

using Series = CableClearance::Series;
enum class Reference { World, FirstEnd, LastEnd };
enum class Status { InvalidData, InvalidWindow, InvalidFrequency, NonUniformSampling,
                    ShortWindow, UnderSampled, IllConditioned, Complete };
struct Options {
    int axis = 2;
    Reference reference = Reference::World;
    double fromS = 0., toS = 0.;
    double frequencyHz = 0.; // 0 仅统计时域量
};
struct Station {
    double meanMm = 0., rmsMm = 0., minMm = 0., maxMm = 0.;
    double amplitudeMm = 0.; // 仅在已指定频率时有效
    std::size_t minFrame = 0, maxFrame = 0;
    double peakToPeakMm() const { return maxMm-minMm; }
    std::size_t peakFrame() const {
        return maxMm-meanMm >= meanMm-minMm ? maxFrame : minFrame;
    }
};
struct Result {
    Status status = Status::InvalidData;
    Options options;
    std::size_t first = 0, last = 0; // 含两端，原始帧从 0 编号
    double stepS = 0.;
    std::vector<Station> nodes;
    std::size_t highestRms = 0;
    bool ok() const { return status == Status::Complete; }
    bool harmonic() const { return ok() && options.frequencyHz > 0.; }
};

namespace detail {
inline double coordinate(const CableClearance::Frame& frame, std::size_t node, const Options& opt) {
    const auto axis = std::size_t(opt.axis);
    const double v = frame.points[node][axis];
    switch (opt.reference) {
    case Reference::FirstEnd: return v-frame.points.front()[axis];
    case Reference::LastEnd: return v-frame.points.back()[axis];
    default: return v;
    }
}
struct Accumulator {
    double value = 0., correction = 0.;
    void add(double v) {
        const double x = v-correction;
        const double sum = value+x;
        correction = (sum-value)-x;
        value = sum;
    }
};
} // namespace detail

// 对应于同一批帧的相对位移，从整段求解首帧起算，改变统计窗口不移动位移零点。
inline double displacementMm(const Series& frames, const Options& opt, std::size_t frame, std::size_t node) {
    if (frame>=frames.size() || opt.axis<0 || opt.axis>2 ||
        node>=frames[frame].points.size() || node>=frames.front().points.size())
        return std::numeric_limits<double>::quiet_NaN();
    return detail::coordinate(frames[frame],node,opt)-detail::coordinate(frames.front(),node,opt);
}

inline Result analyze(const Series& frames, const Options& opt) {
    Result out;
    out.options = opt;
    const auto fail=[&](Status reason) {
        Result r;
        r.status = reason;
        r.options = opt;
        return r;
    };
    if (frames.size()<2 || opt.axis<0 || opt.axis>2 ||
        (opt.reference!=Reference::World && opt.reference!=Reference::FirstEnd &&
         opt.reference!=Reference::LastEnd)) return out;
    const auto count=frames.front().points.size();
    if (count<2) return out;
    if (!std::isfinite(opt.frequencyHz) || opt.frequencyHz<0.) return fail(Status::InvalidFrequency);
    if (!std::isfinite(opt.fromS) || !std::isfinite(opt.toS) || opt.fromS>=opt.toS)
        return fail(Status::InvalidWindow);
    for (std::size_t i=0; i<frames.size(); ++i) {
        const auto& f=frames[i];
        if (!std::isfinite(f.seconds) || (i && f.seconds<=frames[i-1].seconds) ||
            f.points.size()!=count) return out;
        for (const auto& p : f.points)
            for (double value : p)
                if (!std::isfinite(value)) return out;
    }
    const double first=frames.front().seconds, last=frames.back().seconds, span=last-first;
    if (!std::isfinite(span) || span<=0.) return out;
    // 只容许表示误差，统计边界取窗内实际样点，既不外插也不补造帧。
    const double tol=64.*std::numeric_limits<double>::epsilon()*
                     std::max({std::abs(first),std::abs(last),span});
    if (opt.fromS<first-tol || opt.toS>last+tol) return fail(Status::InvalidWindow);
    out.first=0;
    while (out.first<frames.size() && frames[out.first].seconds<opt.fromS-tol) ++out.first;
    out.last=frames.size()-1;
    while (out.last>0 && frames[out.last].seconds>opt.toS+tol) --out.last;
    if (out.last<=out.first || out.last-out.first<2) return fail(Status::ShortWindow);
    const std::size_t n=out.last-out.first+1;
    const double origin=frames[out.first].seconds;
    const double duration=frames[out.last].seconds-origin;
    out.stepS=duration/double(n-1);
    if (!(out.stepS>0.) || tol>=out.stepS*.5) return fail(Status::NonUniformSampling);
    for (auto i=out.first+1; i<=out.last; ++i) {
        const auto dt=frames[i].seconds-frames[i-1].seconds;
        if (std::abs(dt-out.stepS)>tol+1.e-7*out.stepS) return fail(Status::NonUniformSampling);
    }
    // 先消去常数列，再解 2 × 2 的正余弦最小二乘。含首尾样点与非整周期窗均不要求正交。
    const bool harmonic=opt.frequencyHz>0.;
    double aa=0.,ab=0.,bb=0.,det=0.;
    std::vector<double> cosine,sine;
    if (harmonic) {
        if (opt.frequencyHz*out.stepS>=.5-32.*std::numeric_limits<double>::epsilon())
            return fail(Status::UnderSampled);
        if (opt.frequencyHz*(duration+tol)<1.) return fail(Status::ShortWindow);
        constexpr double tau=6.283185307179586476925286766559;
        cosine.resize(n); sine.resize(n);
        detail::Accumulator a,b;
        for (std::size_t i=0; i<n; ++i) {
            const double cycles=opt.frequencyHz*(frames[out.first+i].seconds-origin);
            const double phase=tau*std::remainder(cycles,1.);
            a.add(cosine[i]=std::cos(phase));
            b.add(sine[i]=std::sin(phase));
        }
        const double ma=a.value/double(n),mb=b.value/double(n);
        detail::Accumulator ac,bc,cc;
        for (std::size_t i=0; i<n; ++i) {
            const double x=(cosine[i]-=ma),y=(sine[i]-=mb);
            ac.add(x*x);bc.add(x*y);cc.add(y*y);
        }
        aa=ac.value;ab=bc.value;bb=cc.value;
        det=aa*bb-ab*ab;
        if (!(det>1.e-12*(aa+bb)*(aa+bb))) return fail(Status::IllConditioned);
    }
    std::vector<Station> stations(count);
    for (std::size_t j=0; j<count; ++j) {
        auto& s=stations[j];
        const double zero=detail::coordinate(frames.front(),j,opt);
        const auto value=[&](std::size_t i){ return detail::coordinate(frames[i],j,opt)-zero; };
        s.minFrame=s.maxFrame=out.first;
        s.minMm=s.maxMm=value(out.first);
        detail::Accumulator offset;
        for (auto i=out.first; i<=out.last; ++i) {
            const double d=value(i);
            if (!std::isfinite(d)) return fail(Status::InvalidData);
            offset.add(d-value(out.first));
            if (d<s.minMm) {s.minMm=d;s.minFrame=i;}
            if (d>s.maxMm) {s.maxMm=d;s.maxFrame=i;}
        }
        s.meanMm=value(out.first)+offset.value/double(n);
        detail::Accumulator energy,ax,bx;
        for (auto i=out.first; i<=out.last; ++i) {
            const double d=value(i)-s.meanMm;
            energy.add(d*d);
            if (harmonic) {ax.add(cosine[i-out.first]*d);bx.add(sine[i-out.first]*d);}
        }
        s.rmsMm=std::sqrt(energy.value/double(n));
        if (harmonic) s.amplitudeMm=std::hypot(bb*ax.value-ab*bx.value,aa*bx.value-ab*ax.value)/det;
        if (!std::isfinite(s.meanMm) || !std::isfinite(s.rmsMm) ||
            !std::isfinite(s.amplitudeMm) || !std::isfinite(s.peakToPeakMm()))
            return fail(Status::InvalidData);
        if (s.rmsMm>stations[out.highestRms].rmsMm) out.highestRms=j;
    }
    out.nodes=std::move(stations);
    out.status=Status::Complete;
    return out;
}
} // namespace CableVibration
} // namespace fea
} // namespace motion
