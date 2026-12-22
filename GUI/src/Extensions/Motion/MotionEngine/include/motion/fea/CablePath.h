#pragma once
#include "motion/fea/CableCenterline.h"
#include <limits>
#include <utility>

namespace motion {
namespace fea {

// 安装形状。所有位置及长度使用 mm。夹具编号由调用端分配，回传为 (编号, 节点下标)。
struct CableWaypoint {
    MotionVector<> positionMm{0.,0.,0.};
    bool attached=false;
    int id=-1;
};
struct CablePath {
    MotionVector<> startMm{0.,0.,0.},endMm{100.,0.,0.};
    CableFrameOptions frame;
    std::vector<CableWaypoint> waypoints;
    bool adaptive=false;
};
namespace CablePathDetail {
using CableBendDetail::normalizedOr;
using CableBendDetail::orthogonalUnit;
template<class T> inline T bound(T x,T lo,T hi) {return x<lo?lo:x>hi?hi:x;}

inline double polylineLength(const std::vector<motion::MotionVector<>>& pts)
{
    double total = 0.0;
    for (std::size_t i = 1; i < pts.size(); ++i)
        total += (pts[i] - pts[i - 1]).Length();
    return total;
}

inline double pointCurvatureFromNeighbors(const motion::MotionVector<>& pPrev,
                                   const motion::MotionVector<>& pCurr,
                                   const motion::MotionVector<>& pNext)
{
    const double a = (pCurr - pPrev).Length();
    const double b = (pNext - pCurr).Length();
    const double c = (pNext - pPrev).Length();
    const double denom = a * b * c;
    if (denom <= 1e-12)
        return 0.0;
    const double twiceArea = Vcross(pCurr - pPrev, pNext - pCurr).Length();
    return std::max(0.0, (2.0 * twiceArea) / denom);
}

inline std::vector<motion::MotionVector<>> resamplePolylineByArcLength(const std::vector<motion::MotionVector<>>& dense,
                                                                int sampleCount,
                                                                double* outTotalLength)
{
    std::vector<motion::MotionVector<>> clean;
    clean.reserve(dense.size());
    for (const auto& p : dense) {
        if (clean.empty() || (p - clean.back()).Length() > 1e-9)
            clean.push_back(p);
    }
    if (clean.size() < 2) {
        const motion::MotionVector<> base = clean.empty() ? motion::MotionVector<>(0, 0, 0) : clean.front();
        if (outTotalLength) *outTotalLength = 0.0;
        return std::vector<motion::MotionVector<>>(std::max(2, sampleCount), base);
    }

    std::vector<double> cum(clean.size(), 0.0);
    for (std::size_t i = 1; i < clean.size(); ++i)
        cum[i] = cum[i - 1] + (clean[i] - clean[i - 1]).Length();
    const double total = cum.back();
    if (outTotalLength) *outTotalLength = total;

    const int nOut = std::max(2, sampleCount);
    std::vector<motion::MotionVector<>> out;
    out.reserve(nOut);
    for (int i = 0; i < nOut; ++i) {
        const double target = (total * static_cast<double>(i)) / static_cast<double>(nOut - 1);
        auto it = std::lower_bound(cum.begin(), cum.end(), target);
        if (it == cum.begin()) {
            out.push_back(clean.front());
        } else if (it == cum.end()) {
            out.push_back(clean.back());
        } else {
            const std::size_t hi = static_cast<std::size_t>(std::distance(cum.begin(), it));
            const std::size_t lo = hi - 1;
            const double seg = cum[hi] - cum[lo];
            const double u = (seg > 1e-12) ? bound((target - cum[lo]) / seg, 0.0, 1.0) : 0.0;
            out.push_back(clean[lo] * (1.0 - u) + clean[hi] * u);
        }
    }
    return out;
}

// 基于离散曲率监控函数对弧长进行自适应重新参数化，同时约束相邻单元长度分级比 <= 1.35
inline std::vector<motion::MotionVector<>> resamplePolylineCurvatureAdaptive(const std::vector<motion::MotionVector<>>& dense,
                                                                      int sampleCount,
                                                                      double* outTotalLength)
{
    std::vector<motion::MotionVector<>> clean;
    clean.reserve(dense.size());
    for (const auto& p : dense) {
        if (clean.empty() || (p - clean.back()).Length() > 1e-9)
            clean.push_back(p);
    }
    if (clean.size() <= 2)
        return resamplePolylineByArcLength(clean, sampleCount, outTotalLength);

    // 先做中等密度均匀预处理，消除原始折线间隔不均对曲率估计的影响
    const int nEval = std::max(64, std::max(sampleCount * 4, static_cast<int>(clean.size())));
    double total = 0.0;
    const auto uniformDense = resamplePolylineByArcLength(clean, nEval, &total);
    if (outTotalLength)
        *outTotalLength = total;
    const int nOut = std::max(2, sampleCount);
    if (total <= 1e-9 || nOut <= 3)
        return resamplePolylineByArcLength(uniformDense, nOut, outTotalLength);

    const int nD = static_cast<int>(uniformDense.size());
    std::vector<double> sArc(nD, 0.0);
    for (int i = 1; i < nD; ++i)
        sArc[i] = sArc[i - 1] + (uniformDense[i] - uniformDense[i - 1]).Length();

    std::vector<double> curv(nD, 0.0);
    double maxCurv = 0.0;
    for (int i = 1; i + 1 < nD; ++i) {
        curv[i] = pointCurvatureFromNeighbors(uniformDense[i - 1], uniformDense[i], uniformDense[i + 1]);
        maxCurv = std::max(maxCurv, curv[i]);
    }
    if (maxCurv <= 1e-6)
        return resamplePolylineByArcLength(uniformDense, nOut, outTotalLength);

    curv[0] = curv[1];
    curv[nD - 1] = curv[nD - 2];

    const int nElems = nOut - 1;
    std::vector<double> elemWeights(nElems, 1.0);
    const double kRef = std::max(1e-4, 0.25 * maxCurv);
    for (int e = 0; e < nElems; ++e) {
        const double uMid = (static_cast<double>(e) + 0.5) / static_cast<double>(nElems);
        const int dIdx = bound(static_cast<int>(std::round(uMid * static_cast<double>(nD - 1))), 0, nD - 1);
        const double densityBoost = 1.0 + 1.8 * std::min(curv[dIdx] / kRef, 3.0);
        elemWeights[e] = 1.0 / densityBoost;
    }

    constexpr double kMaxGrading = 1.35;
    for (int pass = 0; pass < 4; ++pass) {
        for (int e = 1; e < nElems; ++e)
            elemWeights[e] = std::min(elemWeights[e], elemWeights[e - 1] * kMaxGrading);
        for (int e = nElems - 2; e >= 0; --e)
            elemWeights[e] = std::min(elemWeights[e], elemWeights[e + 1] * kMaxGrading);
    }

    double sumLen = 0.0;
    for (double w : elemWeights)
        sumLen += w;
    if (sumLen <= 1e-12)
        return resamplePolylineByArcLength(uniformDense, nOut, outTotalLength);

    std::vector<motion::MotionVector<>> out;
    out.reserve(nOut);
    double accum = 0.0;
    for (int i = 0; i < nOut; ++i) {
        const double target = (i == 0) ? 0.0 : ((i == nOut - 1) ? total : (total * accum / sumLen));
        auto it = std::lower_bound(sArc.begin(), sArc.end(), target);
        if (it == sArc.begin()) {
            out.push_back(uniformDense.front());
        } else if (it == sArc.end()) {
            out.push_back(uniformDense.back());
        } else {
            const int hi = static_cast<int>(std::distance(sArc.begin(), it));
            const int lo = hi - 1;
            const double seg = sArc[hi] - sArc[lo];
            const double u = (seg > 1e-12) ? bound((target - sArc[lo]) / seg, 0.0, 1.0) : 0.0;
            out.push_back(uniformDense[lo] * (1.0 - u) + uniformDense[hi] * u);
        }
        if (i < nElems)
            accum += elemWeights[i];
    }
    return out;
}

inline std::vector<motion::MotionVector<>> evaluateCatmullRomChain(const std::vector<motion::MotionVector<>>& ctrl,
                                                            int denseSamplesPerSeg = 16)
{
    if (ctrl.size() <= 2)
        return ctrl;
    std::vector<motion::MotionVector<>> dense;
    const int nSeg = static_cast<int>(ctrl.size()) - 1;
    dense.reserve(nSeg * denseSamplesPerSeg + 1);
    for (int s = 0; s < nSeg; ++s) {
        const auto& p1 = ctrl[s];
        const auto& p2 = ctrl[s + 1];
        const auto p0 = (s == 0) ? (p1 * 2.0 - p2) : ctrl[s - 1];
        const auto p3 = (s + 2 < static_cast<int>(ctrl.size())) ? ctrl[s + 2] : (p2 * 2.0 - p1);
        // 向心参数化，避免相邻跨长差异很大时在夹点附近出现回折。
        const double h0 = std::sqrt(std::max(1e-12, (p1-p0).Length()));
        const double h1 = std::sqrt(std::max(1e-12, (p2-p1).Length()));
        const double h2 = std::sqrt(std::max(1e-12, (p3-p2).Length()));
        const auto a = ((p1-p0)/h0 - (p2-p0)/(h0+h1) + (p2-p1)/h1) * h1;
        const auto b = ((p2-p1)/h1 - (p3-p1)/(h1+h2) + (p3-p2)/h2) * h1;
        const int steps = (s == nSeg - 1) ? (denseSamplesPerSeg + 1) : denseSamplesPerSeg;
        for (int j = 0; j < steps; ++j) {
            const double t = static_cast<double>(j) / static_cast<double>(denseSamplesPerSeg);
            const double t2 = t*t;
            const double t3 = t2*t;
            const auto pt = p1 + (p2-p1)*(3.0*t2-2.0*t3) + a*(t3-2.0*t2+t) + b*(t3-t2);
            dense.push_back(pt);
        }
    }
    return dense;
}

} // namespace CablePathDetail

// 按弧长或曲率自适应离散。给定夹具映射输出时，不允许采样预算小于端点与夹具总数。
inline std::vector<MotionVector<>> sampleCablePath(const CablePath& path,int sampleCount,
                                                     double* outArcLengthMm=nullptr,
                                                     std::vector<std::pair<int,int>>* clamps=nullptr) {
    using namespace CablePathDetail;
    if (clamps) clamps->clear();
    if (outArcLengthMm) *outArcLengthMm=0.;
    if (sampleCount<0 || sampleCount>std::numeric_limits<int>::max()/32) return {};
    const auto& pI=path.startMm;
    const auto& pJ=path.endMm;
    std::vector<std::pair<std::size_t, int>> anchors;
    std::vector<motion::MotionVector<>> dense;

    if (path.frame.arch) {
        const double archH = path.frame.archHeightMm;
        const auto correction=path.frame.profile;
        const motion::MotionVector<> span = pJ - pI;
        const motion::MotionVector<> chord = normalizedOr(span, motion::MotionVector<>(1, 0, 0));
        motion::MotionVector<> archDir = path.frame.archDirection;
        archDir = archDir - chord * archDir.Dot(chord);
        archDir = normalizedOr(archDir, orthogonalUnit(chord));
        const int nDense = std::max(128, sampleCount * 8);
        dense.reserve(nDense + 1);
        for (int i = 0; i <= nDense; ++i) {
            const double u = static_cast<double>(i) / static_cast<double>(nDense);
            dense.push_back(pI + span * u + archDir * correction.height(archH,u));
        }
    } else if (!path.waypoints.empty()) {
        std::vector<motion::MotionVector<>> ctrl;
        ctrl.push_back(pI);
        constexpr int steps = 24;
        for (const auto& wp : path.waypoints) {
            const auto& pt = wp.positionMm;
            if ((pt - ctrl.back()).Length() <= 1e-6) continue;
            if (wp.attached) anchors.emplace_back(ctrl.size()*steps, wp.id);
            ctrl.push_back(pt);
        }
        if ((pJ - ctrl.back()).Length() > 1e-6)
            ctrl.push_back(pJ);
        dense = evaluateCatmullRomChain(ctrl, steps);
        if (!anchors.empty() && (dense.size()<2 || anchors.back().first>=dense.size()-1))
            return {};
    } else {
        dense.push_back(pI);
        dense.push_back(pJ);
    }

    const bool adaptive = path.adaptive && (path.frame.arch || !path.waypoints.empty());
    const auto sample = [&](const std::vector<motion::MotionVector<>>& line, int count, double* length) {
        return adaptive ? resamplePolylineCurvatureAdaptive(line, count, length)
                        : resamplePolylineByArcLength(line, count, length);
    };
    if (clamps && int(anchors.size())+2>sampleCount) return {};
    if (anchors.empty() || static_cast<int>(anchors.size()) + 2 > sampleCount) {
        auto nodes = sample(dense, std::max(2, sampleCount), outArcLengthMm);
        const auto span = pJ - pI;
        if (path.frame.arch && span.Length2() > 1.e-12) {
            const auto chord = span.GetNormalized();
            const auto up = path.frame.archDirection;
            const auto direction = normalizedOr(up - chord * up.Dot(chord), orthogonalUnit(chord));
            const double height = path.frame.archHeightMm;
            const auto correction=path.frame.profile;
            for (auto& node : nodes) {
                const double u = bound((node - pI).Dot(span) / span.Length2(), 0., 1.);
                node = pI + span*u + direction*correction.height(height,u);
            }
            nodes.front() = pI;
            nodes.back() = pJ;
        }
        return nodes;
    }

    // 先保留首尾与每个夹具，再按最长单元优先细分各段。按路径顺序处理折返或自交的线缆。
    const auto pieces = anchors.size() + 1;
    std::vector<int> count(pieces, 1);
    std::vector<double> lengths(pieces, 0.0);
    std::size_t first = 0;
    for (std::size_t i = 0; i < pieces; ++i) {
        const auto last = i == anchors.size() ? dense.size()-1 : anchors[i].first;
        for (auto k = first; k < last; ++k)
            lengths[i] += (dense[k+1]-dense[k]).Length();
        first = last;
    }
    for (int n = static_cast<int>(pieces); n < sampleCount-1; ++n) {
        std::size_t longest = 0;
        for (std::size_t i = 1; i < pieces; ++i)
            if (lengths[i] / count[i] > lengths[longest] / count[longest])
                longest = i;
        ++count[longest];
    }
    std::vector<motion::MotionVector<>> nodes;
    nodes.reserve(sampleCount);
    nodes.push_back(dense.front());
    first = 0;
    if (outArcLengthMm) *outArcLengthMm = 0.0;
    for (std::size_t i = 0; i < pieces; ++i) {
        const auto last = i == anchors.size() ? dense.size()-1 : anchors[i].first;
        const std::vector<motion::MotionVector<>> segment(dense.begin()+first, dense.begin()+last+1);
        auto section = sample(segment, count[i]+1, nullptr);
        nodes.insert(nodes.end(), section.begin()+1, section.end());
        nodes.back() = dense[last];
        if (clamps && i < anchors.size())
            clamps->emplace_back(anchors[i].second, static_cast<int>(nodes.size()-1));
        if (outArcLengthMm) *outArcLengthMm += lengths[i];
        first = last;
    }
    return nodes;
}

} // namespace fea
} // namespace motion
