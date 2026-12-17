#pragma execution_character_set("utf-8")

#include "NativeMotionCables.h"
#include "RigidMotion.h"
#include "NativeMotionRuntime.h"

#include "motion/collision/CollisionModel.h"
#include "motion/collision/CollisionUtils.h"
#include "motion/fea/BeamSectionCable.h"
#include "motion/fea/BeamSectionEuler.h"
#include "motion/fea/ContactSurfaceNodeCloud.h"
#include "motion/fea/ElementBeamEuler.h"
#include "motion/fea/ElementCableANCF.h"
#include "motion/fea/LinkDirFrame.h"
#include "motion/fea/LinkPointFrame.h"
#include "motion/fea/Mesh.h"
#include "motion/fea/NodeFEAxyzD.h"
#include "motion/fea/NodeFEAxyzrot.h"
#include "motion/physics/Body.h"
#include "motion/physics/ContactContainer.h"
#include "motion/physics/LinkMate.h"
#include "motion/physics/LoadContainer.h"
#include "motion/physics/MaterialSurfaceSMC.h"

#include <QJsonArray>
#include <QSet>

#include <Eigen/Dense>
#include <Eigen/Geometry>

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <stdexcept>

namespace MotionOcc {
namespace {

constexpr double kPi = 3.14159265358979323846;

[[noreturn]] void failCable(const QString& message)
{
    throw std::runtime_error(message.toStdString());
}

motion::MotionVector<> jsonVec(const QJsonValue& value, const motion::MotionVector<>& fallback = motion::MotionVector<>(0, 0, 0))
{
    if (value.isUndefined() || value.isNull())
        return fallback;
    if (value.isArray()) {
        const auto a = value.toArray();
        if (a.size() >= 3)
            return {a.at(0).toDouble(fallback.x()), a.at(1).toDouble(fallback.y()), a.at(2).toDouble(fallback.z())};
        return fallback;
    }
    const auto o = value.toObject();
    return {o.value("x").toDouble(fallback.x()), o.value("y").toDouble(fallback.y()), o.value("z").toDouble(fallback.z())};
}

motion::MotionVector<> normalizedOr(const motion::MotionVector<>& v, const motion::MotionVector<>& fallback)
{
    const double len = v.Length();
    if (std::isfinite(len) && len > 1e-12)
        return v / len;
    const double flen = fallback.Length();
    return (flen > 1e-12) ? (fallback / flen) : motion::MotionVector<>(0, 0, 1);
}

motion::MotionVector<> orthogonalUnit(const motion::MotionVector<>& t)
{
    const motion::MotionVector<> unitT = normalizedOr(t, motion::MotionVector<>(1, 0, 0));
    motion::MotionVector<> cand = (std::abs(unitT.z()) < 0.85) ? motion::MotionVector<>(0, 0, 1) : motion::MotionVector<>(0, 1, 0);
    motion::MotionVector<> ortho = Vcross(unitT, cand);
    if (ortho.Length() < 1e-10)
        ortho = Vcross(unitT, motion::MotionVector<>(1, 0, 0));
    return ortho.GetNormalized();
}

std::vector<motion::MotionQuaternion<>> buildBishopFrames(const std::vector<motion::MotionVector<>>& pts,
                                                          std::vector<motion::MotionVector<>>* outTangents = nullptr)
{
    const int n = static_cast<int>(pts.size());
    std::vector<motion::MotionVector<>> tangents(n, motion::MotionVector<>(1, 0, 0));
    for (int i = 0; i < n; ++i) {
        motion::MotionVector<> dir(1, 0, 0);
        if (i == 0 && n > 1) dir = pts[1] - pts[0];
        else if (i == n - 1 && n > 1) dir = pts[n - 1] - pts[n - 2];
        else if (n > 2) dir = pts[i + 1] - pts[i - 1];
        tangents[i] = normalizedOr(dir, (i > 0) ? tangents[i - 1] : motion::MotionVector<>(1, 0, 0));
    }
    if (outTangents)
        *outTangents = tangents;

    std::vector<motion::MotionQuaternion<>> rots(n, motion::QUNIT);
    motion::MotionVector<> xAxis = tangents[0];
    motion::MotionVector<> yAxis = orthogonalUnit(xAxis);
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
        const double dot = std::clamp(prevX.Dot(xAxis), -1.0, 1.0);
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

double polylineLength(const std::vector<motion::MotionVector<>>& pts)
{
    double total = 0.0;
    for (std::size_t i = 1; i < pts.size(); ++i)
        total += (pts[i] - pts[i - 1]).Length();
    return total;
}

double pointCurvatureFromNeighbors(const motion::MotionVector<>& pPrev,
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

std::vector<motion::MotionVector<>> resamplePolylineByArcLength(const std::vector<motion::MotionVector<>>& dense,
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
            const double u = (seg > 1e-12) ? std::clamp((target - cum[lo]) / seg, 0.0, 1.0) : 0.0;
            out.push_back(clean[lo] * (1.0 - u) + clean[hi] * u);
        }
    }
    return out;
}

// 基于离散曲率监控函数对弧长进行自适应重新参数化，同时约束相邻单元长度分级比 <= 1.35
std::vector<motion::MotionVector<>> resamplePolylineCurvatureAdaptive(const std::vector<motion::MotionVector<>>& dense,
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
        const int dIdx = std::clamp(static_cast<int>(std::round(uMid * static_cast<double>(nD - 1))), 0, nD - 1);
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
            const double u = (seg > 1e-12) ? std::clamp((target - sArc[lo]) / seg, 0.0, 1.0) : 0.0;
            out.push_back(uniformDense[lo] * (1.0 - u) + uniformDense[hi] * u);
        }
        if (i < nElems)
            accum += elemWeights[i];
    }
    return out;
}

std::vector<motion::MotionVector<>> evaluateCatmullRomChain(const std::vector<motion::MotionVector<>>& ctrl,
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
        const int steps = (s == nSeg - 1) ? (denseSamplesPerSeg + 1) : denseSamplesPerSeg;
        for (int j = 0; j < steps; ++j) {
            const double t = static_cast<double>(j) / static_cast<double>(denseSamplesPerSeg);
            const double t2 = t * t;
            const double t3 = t2 * t;
            const motion::MotionVector<> pt =
                (p1 * 2.0
                 + (p2 - p0) * t
                 + (p0 * 2.0 - p1 * 5.0 + p2 * 4.0 - p3) * t2
                 + (-p0 + p1 * 3.0 - p2 * 3.0 + p3) * t3) * 0.5;
            dense.push_back(pt);
        }
    }
    return dense;
}

std::shared_ptr<motion::MotionBody> resolveCableBody(NativeMotionSystem& system,
                                                     int bodyId,
                                                     const std::map<QString, std::string>& bodyOverrides,
                                                     const QString& overrideKey)
{
    if (!overrideKey.isEmpty()) {
        const auto ov = bodyOverrides.find(overrideKey);
        if (ov != bodyOverrides.end()) {
            if (auto b = system.SearchBody(ov->second.c_str()))
                return b;
        }
    }
    if (bodyId < 0)
        return system.SearchBody("ground");
    const std::string bKey = std::to_string(bodyId);
    if (auto b = system.SearchBody(bKey.c_str()))
        return b;
    if (const auto nbIt = system.nativeBodies.find(bodyId); nbIt != system.nativeBodies.end() && nbIt->second)
        return nbIt->second;
    return nullptr;
}

struct TangentWrapGeometry {
    std::vector<motion::MotionVector<>> tangentInWorld;
    std::vector<motion::MotionVector<>> tangentOutWorld;
    std::vector<double> wrapAngleRad;
    std::vector<double> spanLengthsMm;
    double totalLengthMm = 0.0;
};

struct PulleyDef {
    int bodyId = -1;
    std::shared_ptr<motion::MotionBody> body;
    motion::MotionVector<> localCenter;
    motion::MotionVector<> localAxis;
    double radiusMm = 10.0;
    int wrapSide = 1;
    double frictionCoeff = 0.0;
};

motion::MotionVector<> transformBodyPoint(const std::shared_ptr<motion::MotionBody>& body,
                                          const motion::MotionVector<>& localPt,
                                          const motion::MotionVector<>& overridePos,
                                          const motion::MotionQuaternion<>& overrideRot,
                                          bool hasOverride)
{
    if (!body)
        return localPt;
    if (!hasOverride)
        return body->TransformPointLocalToParent(localPt);
    return overridePos + overrideRot.Rotate(localPt);
}

motion::MotionVector<> transformBodyDir(const std::shared_ptr<motion::MotionBody>& body,
                                        const motion::MotionVector<>& localDir,
                                        const motion::MotionQuaternion<>& overrideRot,
                                        bool hasOverride)
{
    if (!body)
        return localDir;
    if (!hasOverride)
        return body->TransformDirectionLocalToParent(localDir);
    return overrideRot.Rotate(localDir);
}

TangentWrapGeometry computePulleyChainGeometry(const motion::MotionVector<>& anchorIWorld,
                                               const motion::MotionVector<>& anchorJWorld,
                                               const std::vector<motion::MotionVector<>>& centersWorld,
                                               const std::vector<motion::MotionVector<>>& axesWorld,
                                               const std::vector<double>& radii,
                                               const std::vector<int>& wrapSides)
{
    const int nP = static_cast<int>(centersWorld.size());
    TangentWrapGeometry g;
    g.tangentInWorld = centersWorld;
    g.tangentOutWorld = centersWorld;
    g.wrapAngleRad.assign(nP, 0.0);

    for (int iter = 0; iter < 3; ++iter) {
        for (int i = 0; i < nP; ++i) {
            const motion::MotionVector<>& c = centersWorld[i];
            const double R = std::max(0.0, radii[i]);
            if (R <= 1e-4) {
                g.tangentInWorld[i] = c;
                g.tangentOutWorld[i] = c;
                g.wrapAngleRad[i] = 0.0;
                continue;
            }
            const motion::MotionVector<> a = normalizedOr(axesWorld[i], motion::MotionVector<>(0, 0, 1)) * static_cast<double>(wrapSides[i] >= 0 ? 1 : -1);
            const motion::MotionVector<> prevPt = (i == 0) ? anchorIWorld : g.tangentOutWorld[i - 1];
            const motion::MotionVector<> nextPt = (i + 1 == nP) ? anchorJWorld : g.tangentInWorld[i + 1];

            auto radialFrom = [&](const motion::MotionVector<>& pt, double tangentSign) -> std::pair<bool, motion::MotionVector<>> {
                const motion::MotionVector<> rel = pt - c;
                const motion::MotionVector<> planar = rel - a * rel.Dot(a);
                const double d = planar.Length();
                if (d <= R * (1.0 + 1e-4))
                    return {false, normalizedOr(planar, orthogonalUnit(a))};
                const motion::MotionVector<> e = planar / d;
                const motion::MotionVector<> t = Vcross(a, e);
                const double s = std::clamp(R / d, 0.0, 1.0);
                const double co = std::sqrt(std::max(0.0, 1.0 - s * s));
                return {true, normalizedOr(e * s + t * (tangentSign * co), e)};
            };

            const auto [okIn, rIn] = radialFrom(prevPt, +1.0);
            const auto [okOut, rOut] = radialFrom(nextPt, -1.0);
            if (!okIn || !okOut) {
                g.tangentInWorld[i] = c;
                g.tangentOutWorld[i] = c;
                g.wrapAngleRad[i] = 0.0;
                continue;
            }
            const motion::MotionVector<> relPrev = prevPt - c;
            const motion::MotionVector<> relNext = nextPt - c;
            const motion::MotionVector<> uPrev = normalizedOr(relPrev - a * relPrev.Dot(a), rIn);
            const motion::MotionVector<> uNext = normalizedOr(relNext - a * relNext.Dot(a), rOut);
            double beta = std::atan2(a.Dot(Vcross(rIn, rOut)), std::clamp(rIn.Dot(rOut), -1.0, 1.0));
            if (beta < -kPi * 0.5 && uPrev.Dot(uNext) > -0.25) {
                // 真实大于 180° 的同侧折返包角
                beta += 2.0 * kPi;
            }
            if (beta <= 0.0) {
                // 导向滑轮轻度脱离包络：沿进出端直连弦投影保持长度与切点 C1 连续，消除 2*pi 包角分支跳变
                const motion::MotionVector<> chord = nextPt - prevPt;
                const double chordLen = chord.Length();
                const motion::MotionVector<> chordDir = (chordLen > 1e-6) ? (chord / chordLen) : motion::MotionVector<>(0, 1, 0);
                const double proj = std::clamp((c - prevPt).Dot(chordDir), 0.0, chordLen);
                const motion::MotionVector<> liftPt = prevPt + chordDir * proj;
                g.tangentInWorld[i] = liftPt;
                g.tangentOutWorld[i] = liftPt;
                g.wrapAngleRad[i] = 0.0;
            } else {
                g.tangentInWorld[i] = c + rIn * R;
                g.tangentOutWorld[i] = c + rOut * R;
                g.wrapAngleRad[i] = beta;
            }
        }
    }

    g.spanLengthsMm.resize(nP + 1, 0.0);
    g.totalLengthMm = 0.0;
    for (int s = 0; s <= nP; ++s) {
        const motion::MotionVector<> p0 = (s == 0) ? anchorIWorld : g.tangentOutWorld[s - 1];
        const motion::MotionVector<> p1 = (s == nP) ? anchorJWorld : g.tangentInWorld[s];
        const double len = (p1 - p0).Length();
        g.spanLengthsMm[s] = len;
        g.totalLengthMm += len;
        if (s < nP)
            g.totalLengthMm += std::max(0.0, radii[s]) * g.wrapAngleRad[s];
    }
    return g;
}

} // namespace

NativeCableSectionProps computeCableSectionProps(const QJsonObject& o)
{
    NativeCableSectionProps p;
    p.sectionMode = o.value("sectionMode").toString("Circular");
    const double nu = std::clamp(o.value("poissonRatio").toDouble(0.32), 0.0, 0.49);
    if (p.sectionMode == QLatin1String("Rectangular")) {
        p.widthYMm = std::max(1e-2, o.value("widthY").toDouble(10.0));
        p.thicknessZMm = std::max(1e-2, o.value("thicknessZ").toDouble(3.0));
        p.youngModulusMPa = std::max(1e-3, o.value("youngModulus").toDouble(1500.0));
        p.shearModulusMPa = p.youngModulusMPa / (2.0 * (1.0 + nu));
        p.densityKgM3 = std::max(1e-3, o.value("density").toDouble(1800.0));
        p.areaMm2 = p.widthYMm * p.thicknessZMm;
        p.izzMm4 = (1.0 / 12.0) * p.thicknessZMm * std::pow(p.widthYMm, 3);
        p.iyyMm4 = (1.0 / 12.0) * p.widthYMm * std::pow(p.thicknessZMm, 3);
        const double t = std::min(p.widthYMm, p.thicknessZMm);
        const double b = std::max(p.widthYMm, p.thicknessZMm);
        p.jMm4 = b * std::pow(t, 3) * (1.0 / 3.0 - 0.210 * (t / b) * (1.0 - std::pow(t / b, 4) / 12.0));
        p.outerRadiusMm = 0.5 * std::max(p.widthYMm, p.thicknessZMm);
        p.visualRadiusMm = std::max(0.3, 0.5 * std::sqrt(p.widthYMm * p.thicknessZMm));
        if (o.value("visualDiameter").toDouble(0.0) > 0.2)
            p.visualRadiusMm = 0.5 * o.value("visualDiameter").toDouble();
        p.EA_N = p.areaMm2 * p.youngModulusMPa;
        p.EIy_Nmm2 = p.iyyMm4 * p.youngModulusMPa;
        p.EIz_Nmm2 = p.izzMm4 * p.youngModulusMPa;
        p.GJ_Nmm2 = p.jMm4 * p.shearModulusMPa;
        p.massPerLengthKgM = p.areaMm2 * p.densityKgM3 * 1e-6;
    } else if (p.sectionMode == QLatin1String("DirectRigidity")) {
        const double visDiam = std::max(0.2, o.value("visualDiameter").toDouble(6.0));
        p.visualRadiusMm = 0.5 * visDiam;
        p.outerRadiusMm = p.visualRadiusMm;
        p.EA_N = std::max(1e-2, o.value("axialRigidityEA").toDouble(50000.0));
        p.EIy_Nmm2 = std::max(0.0, o.value("bendingRigidityEIy").toDouble(180000.0));
        p.EIz_Nmm2 = std::max(0.0, o.value("bendingRigidityEIz").toDouble(180000.0));
        p.GJ_Nmm2 = std::max(0.0, o.value("torsionRigidityGJ").toDouble(120000.0));
        p.massPerLengthKgM = std::max(1e-6, o.value("massPerLength").toDouble(0.08));
        p.areaMm2 = std::max(1e-2, kPi * p.visualRadiusMm * p.visualRadiusMm);
        p.youngModulusMPa = p.EA_N / p.areaMm2;
        p.iyyMm4 = std::max(1e-8, p.EIy_Nmm2 / p.youngModulusMPa);
        p.izzMm4 = std::max(1e-8, p.EIz_Nmm2 / p.youngModulusMPa);
        p.shearModulusMPa = std::max(1e-3, p.youngModulusMPa / 2.6);
        p.jMm4 = std::max(1e-8, p.GJ_Nmm2 / p.shearModulusMPa);
        p.densityKgM3 = (p.massPerLengthKgM * 1e6) / p.areaMm2;
    } else {
        p.sectionMode = QStringLiteral("Circular");
        const double od = std::max(0.2, o.value("outerDiameter").toDouble(6.0));
        const double id = std::clamp(o.value("innerDiameter").toDouble(0.0), 0.0, od * 0.99);
        const double ro = 0.5 * od;
        const double ri = 0.5 * id;
        p.outerRadiusMm = ro;
        p.visualRadiusMm = ro;
        if (o.value("visualDiameter").toDouble(0.0) > 0.2)
            p.visualRadiusMm = 0.5 * o.value("visualDiameter").toDouble();
        p.areaMm2 = std::max(1e-4, kPi * (ro * ro - ri * ri));
        p.iyyMm4 = (kPi / 4.0) * (std::pow(ro, 4) - std::pow(ri, 4));
        p.izzMm4 = p.iyyMm4;
        p.jMm4 = p.iyyMm4 + p.izzMm4;
        p.youngModulusMPa = std::max(1e-3, o.value("youngModulus").toDouble(2500.0));
        p.shearModulusMPa = p.youngModulusMPa / (2.0 * (1.0 + nu));
        p.densityKgM3 = std::max(1e-3, o.value("density").toDouble(1800.0));
        p.EA_N = p.areaMm2 * p.youngModulusMPa;
        p.EIy_Nmm2 = p.iyyMm4 * p.youngModulusMPa;
        p.EIz_Nmm2 = p.izzMm4 * p.youngModulusMPa;
        p.GJ_Nmm2 = p.jMm4 * p.shearModulusMPa;
        p.massPerLengthKgM = p.areaMm2 * p.densityKgM3 * 1e-6;
    }
    return p;
}

std::vector<motion::MotionVector<>> buildCableInitialPolyline(const QJsonObject& definition,
                                                              int sampleCount,
                                                              double* outArcLengthMm)
{
    const motion::MotionVector<> pI = jsonVec(definition.value("localI"), motion::MotionVector<>(0, 0, 0));
    const motion::MotionVector<> pJ = jsonVec(definition.value("localJ"), motion::MotionVector<>(100, 0, 0));
    const QString routeMode = definition.value("routeMode").toString("Straight");
    std::vector<motion::MotionVector<>> dense;

    if (routeMode == QLatin1String("Arch")) {
        const double archH = definition.value("archHeight").toDouble(25.0);
        const motion::MotionVector<> span = pJ - pI;
        const motion::MotionVector<> chord = normalizedOr(span, motion::MotionVector<>(1, 0, 0));
        motion::MotionVector<> archDir = jsonVec(definition.value("archDirection"), motion::MotionVector<>(0, 0, 1));
        archDir = archDir - chord * archDir.Dot(chord);
        archDir = normalizedOr(archDir, orthogonalUnit(chord));
        const int nDense = std::max(32, sampleCount * 4);
        dense.reserve(nDense + 1);
        for (int i = 0; i <= nDense; ++i) {
            const double u = static_cast<double>(i) / static_cast<double>(nDense);
            const double archProfile = std::sin(kPi * u);
            dense.push_back(pI + span * u + archDir * (archH * archProfile));
        }
    } else if (routeMode == QLatin1String("Waypoints")) {
        std::vector<motion::MotionVector<>> ctrl;
        ctrl.push_back(pI);
        for (const auto& wv : definition.value("waypoints").toArray()) {
            if (!wv.isObject()) continue;
            const auto pt = jsonVec(wv.toObject().value("point"), pI);
            if ((pt - ctrl.back()).Length() > 1e-6)
                ctrl.push_back(pt);
        }
        if ((pJ - ctrl.back()).Length() > 1e-6)
            ctrl.push_back(pJ);
        dense = evaluateCatmullRomChain(ctrl, 16);
    } else {
        dense.push_back(pI);
        dense.push_back(pJ);
    }

    const QString discMode = definition.value("discretizationMode").toString(QStringLiteral("Uniform"));
    if (discMode == QLatin1String("CurvatureAdaptive") && routeMode != QLatin1String("Straight"))
        return resamplePolylineCurvatureAdaptive(dense, std::max(2, sampleCount), outArcLengthMm);
    return resamplePolylineByArcLength(dense, std::max(2, sampleCount), outArcLengthMm);
}

void buildCablePreviewTubeMesh(const std::vector<motion::MotionVector<>>& points,
                               double radiusMm,
                               const std::vector<double>& pointScalars,
                               NativeCablePolylineSample& outMesh,
                               bool buildTopology)
{
    constexpr int kSides = 8;
    const int nPts = static_cast<int>(points.size());
    outMesh.vertexPositions.clear();
    outMesh.vertexStressMPa.clear();
    if (nPts < 2) {
        if (buildTopology) {
            outMesh.referenceNodes.clear();
            outMesh.surfaceTriangles.clear();
        }
        return;
    }

    const double rUse = std::max(0.2, radiusMm);
    const int nVerts = kSides * nPts + 2;
    outMesh.vertexPositions.resize(static_cast<std::size_t>(nVerts) * 3, 0.0);
    outMesh.vertexStressMPa.resize(static_cast<std::size_t>(nVerts), 0.0);

    std::vector<motion::MotionVector<>> tangents;
    const auto rots = buildBishopFrames(points, &tangents);

    for (int i = 0; i < nPts; ++i) {
        const double scalar = (i < static_cast<int>(pointScalars.size())) ? pointScalars[i] : 0.0;
        const motion::MotionVector<> radialY = rots[i].Rotate(motion::MotionVector<>(0, 1, 0));
        const motion::MotionVector<> radialZ = rots[i].Rotate(motion::MotionVector<>(0, 0, 1));
        for (int s = 0; s < kSides; ++s) {
            const double ang = (2.0 * kPi * static_cast<double>(s)) / static_cast<double>(kSides);
            const motion::MotionVector<> pt = points[i] + radialY * (rUse * std::cos(ang)) + radialZ * (rUse * std::sin(ang));
            const std::size_t idx = static_cast<std::size_t>(i * kSides + s) * 3;
            outMesh.vertexPositions[idx] = pt.x();
            outMesh.vertexPositions[idx + 1] = pt.y();
            outMesh.vertexPositions[idx + 2] = pt.z();
            outMesh.vertexStressMPa[static_cast<std::size_t>(i * kSides + s)] = scalar;
        }
    }

    const int capStart = kSides * nPts;
    const int capEnd = capStart + 1;
    outMesh.vertexPositions[capStart * 3 + 0] = points.front().x();
    outMesh.vertexPositions[capStart * 3 + 1] = points.front().y();
    outMesh.vertexPositions[capStart * 3 + 2] = points.front().z();
    outMesh.vertexStressMPa[capStart] = pointScalars.empty() ? 0.0 : pointScalars.front();

    outMesh.vertexPositions[capEnd * 3 + 0] = points.back().x();
    outMesh.vertexPositions[capEnd * 3 + 1] = points.back().y();
    outMesh.vertexPositions[capEnd * 3 + 2] = points.back().z();
    outMesh.vertexStressMPa[capEnd] = pointScalars.empty() ? 0.0 : pointScalars.back();

    if (buildTopology) {
        outMesh.referenceNodes = outMesh.vertexPositions;
        outMesh.surfaceTriangles.clear();
        outMesh.surfaceTriangles.reserve(static_cast<std::size_t>((nPts - 1) * kSides * 2 + 2 * kSides) * 3);
        for (int i = 0; i + 1 < nPts; ++i) {
            const int r0 = i * kSides;
            const int r1 = (i + 1) * kSides;
            for (int s = 0; s < kSides; ++s) {
                const int sn = (s + 1) % kSides;
                outMesh.surfaceTriangles.push_back(r0 + s);
                outMesh.surfaceTriangles.push_back(r0 + sn);
                outMesh.surfaceTriangles.push_back(r1 + sn);

                outMesh.surfaceTriangles.push_back(r0 + s);
                outMesh.surfaceTriangles.push_back(r1 + sn);
                outMesh.surfaceTriangles.push_back(r1 + s);
            }
        }
        for (int s = 0; s < kSides; ++s) {
            const int sn = (s + 1) % kSides;
            outMesh.surfaceTriangles.push_back(capStart);
            outMesh.surfaceTriangles.push_back(sn);
            outMesh.surfaceTriangles.push_back(s);

            const int lastRing = (nPts - 1) * kSides;
            outMesh.surfaceTriangles.push_back(capEnd);
            outMesh.surfaceTriangles.push_back(lastRing + s);
            outMesh.surfaceTriangles.push_back(lastRing + sn);
        }
    }
}

void buildPulleyPreviewPolyline(const QJsonObject& definition,
                                std::vector<motion::MotionVector<>>& outPoints,
                                double* outTotalLengthMm)
{
    outPoints.clear();
    const motion::MotionVector<> pI = jsonVec(definition.value("localI"), motion::MotionVector<>(0, 0, 0));
    const motion::MotionVector<> pJ = jsonVec(definition.value("localJ"), motion::MotionVector<>(100, 0, 0));
    std::vector<motion::MotionVector<>> centers, axes;
    std::vector<double> radii;
    std::vector<int> sides;
    for (const auto& pv : definition.value("pulleys").toArray()) {
        if (!pv.isObject()) continue;
        const auto po = pv.toObject();
        centers.push_back(jsonVec(po.value("center"), pI));
        axes.push_back(normalizedOr(jsonVec(po.value("axis"), motion::MotionVector<>(0, 0, 1)), motion::MotionVector<>(0, 0, 1)));
        radii.push_back(std::max(0.0, po.value("radius").toDouble(10.0)));
        sides.push_back(po.value("wrapSide").toInt(1) >= 0 ? 1 : -1);
    }
    if (centers.empty()) {
        outPoints = {pI, pJ};
        if (outTotalLengthMm) *outTotalLengthMm = (pJ - pI).Length();
        return;
    }

    const auto geom = computePulleyChainGeometry(pI, pJ, centers, axes, radii, sides);
    if (outTotalLengthMm)
        *outTotalLengthMm = geom.totalLengthMm;

    outPoints.push_back(pI);
    for (std::size_t i = 0; i < centers.size(); ++i) {
        const auto& qIn = geom.tangentInWorld[i];
        const auto& qOut = geom.tangentOutWorld[i];
        if ((qIn - outPoints.back()).Length() > 1e-5)
            outPoints.push_back(qIn);
        const double R = radii[i];
        if (R > 1e-4 && geom.wrapAngleRad[i] > 1e-4) {
            const motion::MotionVector<> a = axes[i] * static_cast<double>(sides[i]);
            const motion::MotionVector<> r0 = normalizedOr(qIn - centers[i], orthogonalUnit(a));
            const int arcSegs = std::clamp(static_cast<int>(std::ceil(geom.wrapAngleRad[i] / (kPi / 10.0))), 2, 16);
            for (int k = 1; k < arcSegs; ++k) {
                const double theta = geom.wrapAngleRad[i] * static_cast<double>(k) / static_cast<double>(arcSegs);
                motion::MotionQuaternion<> dq;
                dq.Q_from_AngAxis(theta, a);
                const motion::MotionVector<> pt = centers[i] + dq.Rotate(r0) * R;
                if ((pt - outPoints.back()).Length() > 1e-5)
                    outPoints.push_back(pt);
            }
        }
        if ((qOut - outPoints.back()).Length() > 1e-5)
            outPoints.push_back(qOut);
    }
    if ((pJ - outPoints.back()).Length() > 1e-5)
        outPoints.push_back(pJ);
}

double resolveTensionCableFreeLength(const QJsonObject& o,
                                     const motion::MotionVector<>& worldI,
                                     const motion::MotionVector<>& worldJ,
                                     double stiffnessNmm)
{
    const QString mode = o.value("preloadMode").toString("FreeLength");
    if (mode != QLatin1String("PreloadForce"))
        return std::max(1e-6, o.value("freeLength").toDouble(100.0));
    const double d0 = (worldI - worldJ).Length();
    const double preloadN = std::max(0.0, o.value("preloadForce").toDouble(0.0));
    const double slackMm = std::max(0.0, o.value("initialSlack").toDouble(0.0));
    const double freeLen = d0 + slackMm - (stiffnessNmm > 1e-12 ? (preloadN / stiffnessNmm) : 0.0);
    if (freeLen <= 1e-4)
        failCable(QStringLiteral("只拉绳索 %1 指定的初始预张力过大，导致无应力自由长度非正。").arg(o.value("id").toInt()));
    return freeLen;
}

void resolveCableBodyOverrides(const NativeMotionDocument& doc,
                               const std::function<std::string(int, const motion::MotionVector<>&)>& makeHubFn,
                               std::map<QString, std::string>& outOverrides)
{
    outOverrides.clear();
    if (!makeHubFn)
        return;

    for (const auto& v : doc.collection("flexibleCables")) {
        const auto o = v.toObject();
        if (!o.value("enabled").toBool(true)) continue;
        const int cid = o.value("id").toInt(-1);
        const int bI = o.value("bodyIId").toInt(-1);
        const int bJ = o.value("bodyJId").toInt(-1);
        if (bI >= 0) {
            const std::string hub = makeHubFn(bI, jsonVec(o.value("localI")));
            if (!hub.empty()) outOverrides[QStringLiteral("fc_%1_I").arg(cid)] = hub;
        }
        if (bJ >= 0 && o.value("endConditionJ").toString("Clamped") != QLatin1String("Free")) {
            const std::string hub = makeHubFn(bJ, jsonVec(o.value("localJ")));
            if (!hub.empty()) outOverrides[QStringLiteral("fc_%1_J").arg(cid)] = hub;
        }
        if (o.value("routeMode").toString() == QLatin1String("Waypoints")) {
            const auto wps = o.value("waypoints").toArray();
            for (int wi = 0; wi < wps.size(); ++wi) {
                const auto wp = wps.at(wi).toObject();
                const int wb = wp.value("bodyId").toInt(-1);
                if (wb >= 0 && wp.value("clampMode").toString("Free") != QLatin1String("Free")) {
                    const std::string hub = makeHubFn(wb, jsonVec(wp.value("point")));
                    if (!hub.empty()) outOverrides[QStringLiteral("fc_%1_wp_%2").arg(cid).arg(wi)] = hub;
                }
            }
        }
    }
    for (const auto& v : doc.collection("pulleyCables")) {
        const auto o = v.toObject();
        if (!o.value("enabled").toBool(true)) continue;
        const int pid = o.value("id").toInt(-1);
        const int bI = o.value("bodyIId").toInt(-1);
        const int bJ = o.value("bodyJId").toInt(-1);
        if (bI >= 0) {
            const std::string hub = makeHubFn(bI, jsonVec(o.value("localI")));
            if (!hub.empty()) outOverrides[QStringLiteral("pc_%1_I").arg(pid)] = hub;
        }
        if (bJ >= 0) {
            const std::string hub = makeHubFn(bJ, jsonVec(o.value("localJ")));
            if (!hub.empty()) outOverrides[QStringLiteral("pc_%1_J").arg(pid)] = hub;
        }
        const auto pulleys = o.value("pulleys").toArray();
        for (int pi = 0; pi < pulleys.size(); ++pi) {
            const auto po = pulleys.at(pi).toObject();
            const int pb = po.value("bodyId").toInt(-1);
            if (pb >= 0) {
                const std::string hub = makeHubFn(pb, jsonVec(po.value("center")));
                if (!hub.empty()) outOverrides[QStringLiteral("pc_%1_P_%2").arg(pid).arg(pi)] = hub;
            }
        }
    }
}

namespace {

// 为多滑轮穿绕钢索实现的自定义多刚体力元（支持 state_x / state_w 解析/差分切线）
struct PulleyEndpointRef {
    int slot = -1; // -1 表示固定体或地面，无需写入 state_x / load_Q
    std::shared_ptr<motion::MotionBody> body;
    motion::MotionVector<> localPoint;
};

struct PulleyWheelRef {
    int slot = -1;
    std::shared_ptr<motion::MotionBody> body;
    motion::MotionVector<> localCenter;
    motion::MotionVector<> localAxis;
    double radiusMm = 10.0;
    int wrapSide = 1;
    double frictionCoeff = 0.0;
};

} // namespace

struct NativePulleyCableLoad final : public motion::MotionLoadCustomMultiple {
    std::vector<std::shared_ptr<motion::MotionBody>> uniqueBodies;
    std::map<const motion::MotionBody*, int> bodySlot;
    PulleyEndpointRef anchorI;
    PulleyEndpointRef anchorJ;
    std::vector<PulleyWheelRef> pulleys;

    bool capstanFriction = false;
    double freeLengthMm = 100.0;
    double stiffnessMNmm = 10000.0;
    double dampingMNsMm = 100.0;
    double engagementWidthMm = 0.1;

    // 最近一次全状态评价结果（供结果采样使用）
    mutable double lastMaxTensionN = 0.0;
    mutable double lastMinTensionN = 0.0;
    mutable double lastTotalLengthMm = 0.0;
    mutable double lastExtensionMm = 0.0;
    mutable std::array<double, 3> lastAnchorForceIN{0.0, 0.0, 0.0};
    mutable std::array<double, 3> lastAnchorForceJN{0.0, 0.0, 0.0};
    mutable std::vector<std::array<double, 3>> lastPulleyReactionsN;
    mutable std::vector<motion::MotionVector<>> lastCenterlinePoints;
    mutable std::vector<double> lastPointStressMPa;

    explicit NativePulleyCableLoad(std::vector<std::shared_ptr<motion::MotionLoadable>>& loadables,
                                   std::vector<std::shared_ptr<motion::MotionBody>> bodies)
        : motion::MotionLoadCustomMultiple(loadables)
        , uniqueBodies(std::move(bodies))
    {
        for (int i = 0; i < static_cast<int>(uniqueBodies.size()); ++i)
            bodySlot[uniqueBodies[i].get()] = i;
    }

    int registerBodySlot(const std::shared_ptr<motion::MotionBody>& b) const
    {
        if (!b || b->GetBodyFixed())
            return -1;
        const auto it = bodySlot.find(b.get());
        return (it != bodySlot.end()) ? it->second : -1;
    }

    motion::MotionObj* Clone() const override { return new NativePulleyCableLoad(*this); }
    bool IsStiff() override { return true; }
    void LoadIntLoadResidual_Mv(motion::MotionVectorDynamic<>&,
                                const motion::MotionVectorDynamic<>&,
                                double) override {}

    void ComputeQ(motion::MotionState* state_x, motion::MotionStateDelta* state_w) override
    {
        evaluateState(state_x, state_w, false, 1.0);
    }

    void evaluateState(motion::MotionState* state_x,
                       motion::MotionStateDelta* state_w,
                       bool recordTelemetry,
                       double areaMm2)
    {
        load_Q.setZero();
        const int nBodies = static_cast<int>(uniqueBodies.size());
        std::vector<motion::MotionVector<>> comPos(nBodies);
        std::vector<motion::MotionQuaternion<>> rot(nBodies, motion::QUNIT);
        std::vector<motion::MotionVector<>> vel(nBodies);
        std::vector<motion::MotionVector<>> omegaWorld(nBodies);

        for (int bi = 0; bi < nBodies; ++bi) {
            const auto& b = uniqueBodies[bi];
            if (state_x && state_x->size() >= (bi + 1) * 7) {
                comPos[bi] = motion::MotionVector<>(state_x->coeff(bi * 7 + 0),
                                                    state_x->coeff(bi * 7 + 1),
                                                    state_x->coeff(bi * 7 + 2));
                rot[bi] = motion::MotionQuaternion<>(state_x->coeff(bi * 7 + 3),
                                                     state_x->coeff(bi * 7 + 4),
                                                     state_x->coeff(bi * 7 + 5),
                                                     state_x->coeff(bi * 7 + 6));
                rot[bi].Normalize();
            } else {
                comPos[bi] = b->GetPos();
                rot[bi] = b->GetRot();
            }
            if (state_w && state_w->size() >= (bi + 1) * 6) {
                vel[bi] = motion::MotionVector<>(state_w->coeff(bi * 6 + 0),
                                                 state_w->coeff(bi * 6 + 1),
                                                 state_w->coeff(bi * 6 + 2));
                const motion::MotionVector<> wLoc(state_w->coeff(bi * 6 + 3),
                                                  state_w->coeff(bi * 6 + 4),
                                                  state_w->coeff(bi * 6 + 5));
                omegaWorld[bi] = rot[bi].Rotate(wLoc);
            } else {
                vel[bi] = b->GetPos_dt();
                omegaWorld[bi] = rot[bi].Rotate(b->GetWvel_loc());
            }
        }

        auto evalPointAndVel = [&](int slot, const std::shared_ptr<motion::MotionBody>& b, const motion::MotionVector<>& loc)
            -> std::pair<motion::MotionVector<>, motion::MotionVector<>> {
            if (slot >= 0) {
                const motion::MotionVector<> rArm = rot[slot].Rotate(loc);
                return {comPos[slot] + rArm, vel[slot] + Vcross(omegaWorld[slot], rArm)};
            }
            if (b)
                return {b->TransformPointLocalToParent(loc), motion::MotionVector<>(0, 0, 0)};
            return {loc, motion::MotionVector<>(0, 0, 0)};
        };

        auto evalDir = [&](int slot, const std::shared_ptr<motion::MotionBody>& b, const motion::MotionVector<>& locDir)
            -> motion::MotionVector<> {
            if (slot >= 0)
                return normalizedOr(rot[slot].Rotate(locDir), motion::MotionVector<>(0, 0, 1));
            if (b)
                return normalizedOr(b->TransformDirectionLocalToParent(locDir), motion::MotionVector<>(0, 0, 1));
            return normalizedOr(locDir, motion::MotionVector<>(0, 0, 1));
        };

        const auto [pI, vI] = evalPointAndVel(anchorI.slot, anchorI.body, anchorI.localPoint);
        const auto [pJ, vJ] = evalPointAndVel(anchorJ.slot, anchorJ.body, anchorJ.localPoint);

        const int nP = static_cast<int>(pulleys.size());
        std::vector<motion::MotionVector<>> centers(nP), axes(nP), wheelVel(nP), wheelOmega(nP);
        std::vector<double> radii(nP), muList(nP);
        std::vector<int> sides(nP);
        for (int i = 0; i < nP; ++i) {
            const auto& pl = pulleys[i];
            const auto [cW, vW] = evalPointAndVel(pl.slot, pl.body, pl.localCenter);
            centers[i] = cW;
            wheelVel[i] = vW;
            wheelOmega[i] = (pl.slot >= 0) ? omegaWorld[pl.slot] : motion::MotionVector<>(0, 0, 0);
            axes[i] = evalDir(pl.slot, pl.body, pl.localAxis);
            radii[i] = pl.radiusMm;
            muList[i] = pl.frictionCoeff;
            sides[i] = pl.wrapSide;
        }

        const auto geom = computePulleyChainGeometry(pI, pJ, centers, axes, radii, sides);
        const double extension = geom.totalLengthMm - freeLengthMm;

        // 计算各切线跨长变化速率
        double totalRate = 0.0;
        std::vector<double> spanRates(nP + 1, 0.0);
        for (int s = 0; s <= nP; ++s) {
            const motion::MotionVector<> p0 = (s == 0) ? pI : geom.tangentOutWorld[s - 1];
            const motion::MotionVector<> p1 = (s == nP) ? pJ : geom.tangentInWorld[s];
            const motion::MotionVector<> v0 = (s == 0)
                ? vI
                : (wheelVel[s - 1] + Vcross(wheelOmega[s - 1], geom.tangentOutWorld[s - 1] - centers[s - 1]));
            const motion::MotionVector<> v1 = (s == nP)
                ? vJ
                : (wheelVel[s] + Vcross(wheelOmega[s], geom.tangentInWorld[s] - centers[s]));
            const motion::MotionVector<> u = normalizedOr(p1 - p0, motion::MotionVector<>(1, 0, 0));
            const double rate = (v1 - v0).Dot(u);
            spanRates[s] = rate;
            totalRate += rate;
        }

        double baseTensionMN = 0.0;
        if (extension > 0.0) {
            double engage = 1.0;
            if (engagementWidthMm > 1e-12 && extension < engagementWidthMm) {
                const double r = std::clamp(extension / engagementWidthMm, 0.0, 1.0);
                engage = r * r * (3.0 - 2.0 * r);
            }
            const double elasticMN = stiffnessMNmm * extension;
            const double dampMN = dampingMNsMm * totalRate * engage;
            baseTensionMN = std::max(0.0, elasticMN + dampMN);
        }

        std::vector<double> spanTensionMN(nP + 1, baseTensionMN);
        if (capstanFriction && baseTensionMN > 0.0 && nP > 0) {
            std::vector<double> w(nP + 1, 1.0);
            constexpr double kVReg = 2.0; // mm/s 摩擦速度正则化阈值
            for (int i = 0; i < nP; ++i) {
                const double beta = geom.wrapAngleRad[i];
                const double mu = std::max(0.0, muList[i]);
                if (mu > 0.0 && beta > 1e-5) {
                    const motion::MotionVector<> a = axes[i] * static_cast<double>(sides[i] >= 0 ? 1 : -1);
                    const double vRim = wheelOmega[i].Dot(a) * radii[i];
                    const double vSlip = 0.5 * (spanRates[i] + spanRates[i + 1]) - vRim;
                    const double factor = std::exp(std::clamp(mu * beta * std::tanh(vSlip / kVReg), -6.0, 6.0));
                    w[i + 1] = w[i] * factor;
                } else {
                    w[i + 1] = w[i];
                }
            }
            double meanW = 0.0;
            for (double wi : w) meanW += wi;
            meanW /= static_cast<double>(w.size());
            if (meanW > 1e-9) {
                for (int s = 0; s <= nP; ++s)
                    spanTensionMN[s] = baseTensionMN * (w[s] / meanW);
            }
        }

        auto addWorldForceOnSlot = [&](int slot, const motion::MotionVector<>& worldPt, const motion::MotionVector<>& forceMN) {
            if (slot < 0)
                return;
            load_Q(slot * 6 + 0) += forceMN.x();
            load_Q(slot * 6 + 1) += forceMN.y();
            load_Q(slot * 6 + 2) += forceMN.z();
            const motion::MotionVector<> tauLoc = rot[slot].RotateBack(Vcross(worldPt - comPos[slot], forceMN));
            load_Q(slot * 6 + 3) += tauLoc.x();
            load_Q(slot * 6 + 4) += tauLoc.y();
            load_Q(slot * 6 + 5) += tauLoc.z();
        };

        motion::MotionVector<> forceOnI(0, 0, 0);
        motion::MotionVector<> forceOnJ(0, 0, 0);
        std::vector<motion::MotionVector<>> forceOnPulley(nP, motion::MotionVector<>(0, 0, 0));

        for (int s = 0; s <= nP; ++s) {
            const double T = spanTensionMN[s];
            const motion::MotionVector<> p0 = (s == 0) ? pI : geom.tangentOutWorld[s - 1];
            const motion::MotionVector<> p1 = (s == nP) ? pJ : geom.tangentInWorld[s];
            const motion::MotionVector<> u = normalizedOr(p1 - p0, motion::MotionVector<>(1, 0, 0));
            const motion::MotionVector<> fPos = u * T;
            const motion::MotionVector<> fNeg = -fPos;

            if (s == 0) {
                addWorldForceOnSlot(anchorI.slot, p0, fPos);
                forceOnI += fPos;
            } else {
                addWorldForceOnSlot(pulleys[s - 1].slot, p0, fPos);
                forceOnPulley[s - 1] += fPos;
            }

            if (s == nP) {
                addWorldForceOnSlot(anchorJ.slot, p1, fNeg);
                forceOnJ += fNeg;
            } else {
                addWorldForceOnSlot(pulleys[s].slot, p1, fNeg);
                forceOnPulley[s] += fNeg;
            }
        }

        if (recordTelemetry) {
            double maxTN = 0.0;
            double minTN = std::numeric_limits<double>::infinity();
            for (double T : spanTensionMN) {
                const double tN = T * 0.001;
                maxTN = std::max(maxTN, tN);
                minTN = std::min(minTN, tN);
            }
            if (!std::isfinite(minTN))
                minTN = 0.0;
            lastMaxTensionN = maxTN;
            lastMinTensionN = minTN;
            lastTotalLengthMm = geom.totalLengthMm;
            lastExtensionMm = extension;
            lastAnchorForceIN = {forceOnI.x() * 0.001, forceOnI.y() * 0.001, forceOnI.z() * 0.001};
            lastAnchorForceJN = {forceOnJ.x() * 0.001, forceOnJ.y() * 0.001, forceOnJ.z() * 0.001};
            lastPulleyReactionsN.resize(nP);
            for (int i = 0; i < nP; ++i)
                lastPulleyReactionsN[i] = {forceOnPulley[i].x() * 0.001, forceOnPulley[i].y() * 0.001, forceOnPulley[i].z() * 0.001};

            lastCenterlinePoints.clear();
            lastPointStressMPa.clear();
            const double invArea = (areaMm2 > 1e-9) ? (1.0 / areaMm2) : 0.0;
            lastCenterlinePoints.push_back(pI);
            lastPointStressMPa.push_back((spanTensionMN[0] * 0.001) * invArea);
            for (int i = 0; i < nP; ++i) {
                const double stressIn = (spanTensionMN[i] * 0.001) * invArea;
                const double stressOut = (spanTensionMN[i + 1] * 0.001) * invArea;
                const auto& qIn = geom.tangentInWorld[i];
                const auto& qOut = geom.tangentOutWorld[i];
                if ((qIn - lastCenterlinePoints.back()).Length() > 1e-5) {
                    lastCenterlinePoints.push_back(qIn);
                    lastPointStressMPa.push_back(stressIn);
                }
                const double R = radii[i];
                if (R > 1e-4 && geom.wrapAngleRad[i] > 1e-4) {
                    const motion::MotionVector<> a = axes[i] * static_cast<double>(sides[i] >= 0 ? 1 : -1);
                    const motion::MotionVector<> r0 = normalizedOr(qIn - centers[i], orthogonalUnit(a));
                    const int arcSegs = std::clamp(static_cast<int>(std::ceil(geom.wrapAngleRad[i] / (kPi / 10.0))), 2, 16);
                    for (int k = 1; k < arcSegs; ++k) {
                        const double frac = static_cast<double>(k) / static_cast<double>(arcSegs);
                        motion::MotionQuaternion<> dq;
                        dq.Q_from_AngAxis(geom.wrapAngleRad[i] * frac, a);
                        const motion::MotionVector<> pt = centers[i] + dq.Rotate(r0) * R;
                        if ((pt - lastCenterlinePoints.back()).Length() > 1e-5) {
                            lastCenterlinePoints.push_back(pt);
                            lastPointStressMPa.push_back(stressIn * (1.0 - frac) + stressOut * frac);
                        }
                    }
                }
                if ((qOut - lastCenterlinePoints.back()).Length() > 1e-5) {
                    lastCenterlinePoints.push_back(qOut);
                    lastPointStressMPa.push_back(stressOut);
                }
            }
            if ((pJ - lastCenterlinePoints.back()).Length() > 1e-5) {
                lastCenterlinePoints.push_back(pJ);
                lastPointStressMPa.push_back((spanTensionMN.back() * 0.001) * invArea);
            }
        }
    }
};

namespace {

std::array<double, 3> extractMateForceWorldN(const std::shared_ptr<motion::MotionLinkMateGeneric>& link)
{
    if (!link || !link->GetBody2())
        return {0.0, 0.0, 0.0};
    const motion::MotionMatrix33<> A = link->GetBody2()->GetA() * link->GetFrame2().GetA();
    const motion::MotionVector<> fWorld = -(A * link->Get_react_force());
    return {fWorld.x() * 0.001, fWorld.y() * 0.001, fWorld.z() * 0.001};
}

std::array<double, 3> extractMateTorqueWorldNmm(const std::shared_ptr<motion::MotionLinkMateGeneric>& link)
{
    if (!link || !link->GetBody2())
        return {0.0, 0.0, 0.0};
    const motion::MotionMatrix33<> A = link->GetBody2()->GetA() * link->GetFrame2().GetA();
    const motion::MotionVector<> tWorld = -(A * link->Get_react_torque());
    return {tWorld.x() * 0.001, tWorld.y() * 0.001, tWorld.z() * 0.001};
}

void attachEndpointMate(NativeMotionSystem& system,
                        const std::shared_ptr<motion::fea::MotionNodeFEAxyzrot>& node,
                        const std::shared_ptr<motion::MotionBody>& body,
                        const motion::MotionVector<>& worldPt,
                        const motion::MotionQuaternion<>& worldRot,
                        const QString& clampMode,
                        NativeCableEndpointBinding& outBinding)
{
    if (!node || !body || clampMode == QLatin1String("Free"))
        return;
    const bool clampRot = (clampMode == QLatin1String("Clamped"));
    auto link = std::make_shared<motion::MotionLinkMateGeneric>(true, true, true, clampRot, clampRot, clampRot);
    link->Initialize(node, body, motion::MotionFrame<>(worldPt, worldRot));
    system.AddLink(link);
    outBinding.mateLink = link;
}

std::set<motion::MotionBody*> collectCableContactTargets(NativeMotionSystem& system,
                                                         const NativeMotionInput& input,
                                                         const QJsonObject& cableDef,
                                                         const std::set<const motion::MotionBody*>& excludedBodies)
{
    std::set<motion::MotionBody*> targets;
    const auto explicitIds = cableDef.value("contactBodyIds").toArray();
    auto prepareRigidCollision = [&](int bid, const std::shared_ptr<motion::MotionBody>& body) {
        if (!body || excludedBodies.count(body.get()))
            return;
        auto cm = body->GetCollisionModel();
        if (!cm)
            return;
        if (cm->GetNumShapes() == 0 && input.geometry && input.geometry->bodyMeshes.count(bid)) {
            const auto& bm = input.geometry->bodyMeshes.at(bid);
            if (!bm.nodes.empty() && !bm.triangles.empty()) {
                auto mat = motion_types::make_shared<motion::MotionMaterialSurfaceSMC>();
                mat->SetKn(std::max(1.0, cableDef.value("contactStiffness").toDouble(500.0)) * 1000.0);
                mat->SetGn(std::max(0.0, cableDef.value("contactDamping").toDouble(1.0)) * 1000.0);
                const double mu = std::max(0.0, cableDef.value("contactFriction").toDouble(0.2));
                mat->SetSfriction(static_cast<float>(mu));
                mat->SetKfriction(static_cast<float>(mu));
                auto triMesh = motion_types::make_shared<motion::geometry::MotionTriangleMeshConnected>();
                triMesh->getCoordsVertices().reserve(bm.nodes.size() / 3);
                for (std::size_t vi = 0; vi + 2 < bm.nodes.size(); vi += 3)
                    triMesh->getCoordsVertices().emplace_back(bm.nodes[vi], bm.nodes[vi + 1], bm.nodes[vi + 2]);
                triMesh->getIndicesVertexes().reserve(bm.triangles.size() / 3);
                for (std::size_t t = 0; t + 2 < bm.triangles.size(); t += 3)
                    triMesh->getIndicesVertexes().emplace_back(bm.triangles[t], bm.triangles[t + 1], bm.triangles[t + 2]);
                const bool isStatic = body->GetBodyFixed();
                cm->ClearModel();
                cm->SetSafeMargin(0.2);
                cm->SetEnvelope(0.2);
                cm->AddTriangleMesh(mat, triMesh, isStatic, !isStatic);
                cm->BuildModel();
            }
        }
        if (cm->GetNumShapes() > 0) {
            body->SetCollide(true);
            targets.insert(body.get());
        }
    };

    if (!explicitIds.isEmpty()) {
        for (const auto& v : explicitIds) {
            const int bid = v.toInt(-1);
            auto it = system.nativeBodies.find(bid);
            if (it != system.nativeBodies.end())
                prepareRigidCollision(bid, it->second);
        }
    } else {
        for (const auto& kv : system.nativeBodies) {
            prepareRigidCollision(kv.first, kv.second);
        }
    }
    return targets;
}

} // namespace

void buildNativeCables(NativeMotionSystem& system,
                       const NativeMotionInput& input,
                       const std::map<QString, std::string>& bodyOverrides)
{
    system.cables = NativeCableRuntimeSet{};
    bool hasFlexCable = false;
    struct PendingAncfSetup {
        std::size_t cableIndex = 0;
        std::vector<motion::MotionVector<>> pts;
        std::vector<motion::MotionVector<>> tangents;
        std::shared_ptr<motion::MotionBody> bodyI;
        std::shared_ptr<motion::MotionBody> bodyJ;
        QString endCondI;
        QString endCondJ;
        double cNode = 0.5;
    };
    std::vector<PendingAncfSetup> pendingAncf;

    for (const auto& val : input.document.collection("flexibleCables")) {
        const QJsonObject o = val.toObject();
        if (!o.value("enabled").toBool(true))
            continue;
        hasFlexCable = true;

        const int id = o.value("id").toInt(-1);
        const int bodyIId = o.value("bodyIId").toInt(-1);
        const int bodyJId = o.value("bodyJId").toInt(-1);
        auto bodyI = resolveCableBody(system, bodyIId, bodyOverrides, QStringLiteral("fc_%1_I").arg(id));
        auto bodyJ = resolveCableBody(system, bodyJId, bodyOverrides, QStringLiteral("fc_%1_J").arg(id));
        if (!bodyI)
            failCable(QStringLiteral("柔性线缆 %1 的首端安装体不存在。").arg(id));

        const int elemCount = std::clamp(o.value("elementCount").toInt(10), 2, 64);
        const int nodeCount = elemCount + 1;
        double arcLengthMm = 0.0;
        const auto pts = buildCableInitialPolyline(o, nodeCount, &arcLengthMm);
        if (arcLengthMm <= 1e-3)
            failCable(QStringLiteral("柔性线缆 %1 的几何路径总长度过短。").arg(id));

        const NativeCableSectionProps props = computeCableSectionProps(o);
        const double restLengthScale = std::max(1e-3, o.value("restLengthScale").toDouble(1.0));
        const double preloadN = std::max(0.0, o.value("preloadForce").toDouble(0.0));
        const double nominalLenMm = restLengthScale * arcLengthMm;
        const double restLenMm = nominalLenMm * (1.0 - preloadN / std::max(1.0, props.EA_N));
        if (restLenMm <= 0.05 * arcLengthMm)
            failCable(QStringLiteral("柔性线缆 %1 预张力 %2 N 过大，导致无应力自由长度不足原长 5%。").arg(id).arg(preloadN));
        const double scaleLen = restLenMm / arcLengthMm;

        std::vector<motion::MotionVector<>> tangents;
        const auto rots = buildBishopFrames(pts, &tangents);

        const QString formulation = o.value("formulation").toString("CorotationalBeam");
        const QString stressFreeState = o.value("stressFreeState").toString("Assembled");
        const QString endCondI = o.value("endConditionI").toString("Clamped");
        const QString endCondJ = o.value("endConditionJ").toString("Clamped");
        const double rayleighAlpha = std::max(0.0, o.value("rayleighAlpha").toDouble(0.0));
        const double rayleighBeta = std::max(0.0, o.value("rayleighBeta").toDouble(0.002));

        NativeFlexibleCableRuntime rt;
        rt.id = id;
        rt.name = o.value("name").toString(QStringLiteral("柔性线缆_%1").arg(id));
        rt.useAncf = (formulation == QLatin1String("ANCFCable"));
        rt.props = props;
        rt.mesh = motion_types::make_shared<motion::fea::MotionMesh>();
        rt.mesh->SetAutomaticGravity(true);

        std::set<int> constrainedNodeIndices;
        if (endCondI != QLatin1String("Free"))
            constrainedNodeIndices.insert(0);
        if (endCondJ != QLatin1String("Free") && bodyJ)
            constrainedNodeIndices.insert(nodeCount - 1);

        if (!rt.useAncf) {
            auto sec = motion_types::make_shared<motion::fea::MotionBeamSectionRayleighSimple>();
            sec->SetArea(props.areaMm2);
            sec->SetIyy(props.iyyMm4);
            sec->SetIzz(props.izzMm4);
            sec->SetJ(props.jMm4);
            sec->SetYoungModulus(props.youngModulusMPa * 1000.0);
            sec->SetGshearModulus(props.shearModulusMPa * 1000.0);
            sec->SetDensity(props.densityKgM3 * 1e-9);
            const double poisson = std::clamp(o.value("poissonRatio").toDouble(0.32), 0.0, 0.49);
            const double ks = 10.0 * (1.0 + poisson) / (12.0 + 11.0 * poisson);
            sec->SetKsy(ks);
            sec->SetKsz(ks);
            sec->SetBeamRaleyghDamping(rayleighBeta, rayleighAlpha);

            std::vector<motion::MotionVector<>> x0Pos(nodeCount);
            if (stressFreeState == QLatin1String("Straight")) {
                const double elemRest = restLenMm / static_cast<double>(elemCount);
                for (int k = 0; k < nodeCount; ++k)
                    x0Pos[k] = pts.front() + tangents.front() * (elemRest * static_cast<double>(k));
            } else {
                x0Pos[0] = pts[0];
                for (int k = 1; k < nodeCount; ++k)
                    x0Pos[k] = x0Pos[k - 1] + (pts[k] - pts[k - 1]) * scaleLen;
            }

            rt.eulerNodes.reserve(nodeCount);
            for (int k = 0; k < nodeCount; ++k) {
                const motion::MotionFrame<> x0Frame(
                    x0Pos[k],
                    (stressFreeState == QLatin1String("Straight")) ? rots.front() : rots[k]);
                auto node = motion_types::make_shared<motion::fea::MotionNodeFEAxyzrot>(x0Frame);
                node->Frame() = motion::MotionFrame<>(pts[k], rots[k]);
                rt.mesh->AddNode(node);
                rt.eulerNodes.push_back(node);
            }

            rt.eulerElems.reserve(elemCount);
            for (int e = 0; e < elemCount; ++e) {
                auto elem = motion_types::make_shared<motion::fea::MotionElementBeamEuler>();
                elem->SetNodes(rt.eulerNodes[e], rt.eulerNodes[e + 1]);
                elem->SetSection(sec);
                elem->SetUseGeometricStiffness(true);
                if (stressFreeState == QLatin1String("Assembled")) {
                    const motion::MotionVector<> dx = x0Pos[e + 1] - x0Pos[e];
                    const motion::MotionVector<> yRef = (rots[e].Rotate(motion::MotionVector<>(0, 1, 0))
                                                       + rots[e + 1].Rotate(motion::MotionVector<>(0, 1, 0))).GetNormalized();
                    motion::MotionMatrix33<> A0;
                    A0.Set_A_Xdir(dx, yRef);
                    const motion::MotionQuaternion<> qElem = A0.Get_A_quaternion();
                    elem->SetNodeAreferenceRot(qElem.GetConjugate() % rots[e]);
                    elem->SetNodeBreferenceRot(qElem.GetConjugate() % rots[e + 1]);
                }
                rt.mesh->AddElement(elem);
                rt.eulerElems.push_back(elem);
            }

            system.Add(rt.mesh);

            NativeCableEndpointBinding bindI{bodyI, bodyI->TransformPointParentToLocal(pts.front()), 0, endCondI, nullptr};
            attachEndpointMate(system, rt.eulerNodes.front(), bodyI, pts.front(), rots.front(), endCondI, bindI);
            rt.bindings.push_back(bindI);

            if (endCondJ != QLatin1String("Free") && bodyJ) {
                NativeCableEndpointBinding bindJ{bodyJ, bodyJ->TransformPointParentToLocal(pts.back()), nodeCount - 1, endCondJ, nullptr};
                attachEndpointMate(system, rt.eulerNodes.back(), bodyJ, pts.back(), rots.back(), endCondJ, bindJ);
                rt.bindings.push_back(bindJ);
            }

            if (o.value("routeMode").toString() == QLatin1String("Waypoints")) {
                const auto wps = o.value("waypoints").toArray();
                for (int wi = 0; wi < wps.size(); ++wi) {
                    const auto wp = wps.at(wi).toObject();
                    const QString cMode = wp.value("clampMode").toString("Free");
                    if (cMode == QLatin1String("Free"))
                        continue;
                    const int wb = wp.value("bodyId").toInt(-1);
                    auto clampBody = resolveCableBody(system, wb, bodyOverrides, QStringLiteral("fc_%1_wp_%2").arg(id).arg(wi));
                    if (!clampBody)
                        continue;
                    const motion::MotionVector<> wPt = jsonVec(wp.value("point"));
                    int bestIdx = -1;
                    double bestDist = 1e30;
                    for (int k = 1; k + 1 < nodeCount; ++k) {
                        const double d = (pts[k] - wPt).Length();
                        if (d < bestDist) {
                            bestDist = d;
                            bestIdx = k;
                        }
                    }
                    if (bestIdx > 0 && bestIdx + 1 < nodeCount && !constrainedNodeIndices.count(bestIdx)) {
                        constrainedNodeIndices.insert(bestIdx);
                        NativeCableEndpointBinding bindW{clampBody, clampBody->TransformPointParentToLocal(pts[bestIdx]), bestIdx, cMode, nullptr};
                        attachEndpointMate(system, rt.eulerNodes[bestIdx], clampBody, pts[bestIdx], rots[bestIdx], cMode, bindW);
                        rt.bindings.push_back(bindW);
                    }
                }
            }
        } else {
            // ANCF 三维索单元：规避 MotionElementCableANCF 内建阻尼矩阵覆盖 Bug，保持 m_use_damping=false，
            // 先在无应力参考构型调用 SetupInitial 以清零 m_GenForceVec0，再置回真实预紧折弯构型
            auto sec = motion_types::make_shared<motion::fea::MotionBeamSectionCable>();
            sec->SetArea(props.areaMm2);
            sec->SetI(0.5 * (props.iyyMm4 + props.izzMm4));
            sec->SetYoungModulus(props.youngModulusMPa * 1000.0);
            sec->SetDensity(props.densityKgM3 * 1e-9);
            sec->SetBeamRaleyghDamping(0.0);

            std::vector<motion::MotionVector<>> x0Pos(nodeCount);
            std::vector<motion::MotionVector<>> d0Dir(nodeCount);
            if (stressFreeState == QLatin1String("Straight")) {
                const double elemRest = restLenMm / static_cast<double>(elemCount);
                for (int k = 0; k < nodeCount; ++k) {
                    x0Pos[k] = pts.front() + tangents.front() * (elemRest * static_cast<double>(k));
                    d0Dir[k] = tangents.front();
                }
            } else {
                x0Pos[0] = pts[0];
                d0Dir[0] = tangents[0];
                for (int k = 1; k < nodeCount; ++k) {
                    x0Pos[k] = x0Pos[k - 1] + (pts[k] - pts[k - 1]) * scaleLen;
                    d0Dir[k] = tangents[k];
                }
            }

            rt.ancfNodes.reserve(nodeCount);
            for (int k = 0; k < nodeCount; ++k) {
                auto node = motion_types::make_shared<motion::fea::MotionNodeFEAxyzD>(x0Pos[k], d0Dir[k]);
                rt.mesh->AddNode(node);
                rt.ancfNodes.push_back(node);
            }
            rt.ancfElems.reserve(elemCount);
            for (int e = 0; e < elemCount; ++e) {
                auto elem = motion_types::make_shared<motion::fea::MotionElementCableANCF>();
                elem->SetNodes(rt.ancfNodes[e], rt.ancfNodes[e + 1]);
                elem->SetSection(sec);
                elem->SetAlphaDamp(0.0);
                rt.mesh->AddElement(elem);
                rt.ancfElems.push_back(elem);
            }
            system.Add(rt.mesh);

            const double cNode = std::max(0.5, rayleighBeta * props.EA_N * 1000.0 / std::max(1.0, arcLengthMm));
            pendingAncf.push_back({system.cables.flexibleCables.size(), pts, tangents, bodyI, bodyJ, endCondI, endCondJ, cNode});
        }

        // 可选节点包络球接触防穿透
        if (o.value("contactEnabled").toBool(false) && !rt.useAncf) {
            const double cRad = std::max(0.2, o.value("contactRadius").toDouble(props.visualRadiusMm));
            const double cKn = std::max(1.0, o.value("contactStiffness").toDouble(500.0)) * 1000.0;
            const double cGn = std::max(0.0, o.value("contactDamping").toDouble(1.0)) * 1000.0;
            const double cMu = std::max(0.0, o.value("contactFriction").toDouble(0.2));

            auto mat = motion_types::make_shared<motion::MotionMaterialSurfaceSMC>();
            mat->SetKn(static_cast<float>(cKn));
            mat->SetKt(static_cast<float>(0.25 * cKn));
            mat->SetGn(static_cast<float>(cGn));
            mat->SetGt(static_cast<float>(cGn));
            mat->SetSfriction(static_cast<float>(cMu));
            mat->SetKfriction(static_cast<float>(cMu));

            auto cloud = motion_types::make_shared<motion::fea::MotionContactSurfaceNodeCloud>(mat, rt.mesh.get());
            std::set<const motion::MotionBody*> excluded;
            for (const auto& b : rt.bindings)
                if (b.body) excluded.insert(b.body.get());
            const auto targetBodies = collectCableContactTargets(system, input, o, excluded);

            for (int k = 1; k + 1 < nodeCount; ++k) {
                if (constrainedNodeIndices.count(k))
                    continue;
                cloud->AddNode(rt.eulerNodes[k], cRad);
                auto proxy = cloud->GetNodeRot(cloud->GetNnodesRot() - 1);
                if (proxy && proxy->GetCollisionModel()) {
                    proxy->GetCollisionModel()->SetFamily(14);
                    proxy->GetCollisionModel()->SetFamilyMaskNoCollisionWithFamily(14);
                    if (system.GetContactContainer() && !targetBodies.empty()) {
                        for (auto* tb : targetBodies)
                            system.GetContactContainer()->AddAllowedContactPair(proxy.get(), tb, mat);
                    }
                }
            }
            if (cloud->GetNnodesRot() > 0 && !targetBodies.empty()) {
                rt.mesh->AddContactSurface(cloud);
                rt.contactCloud = cloud;
                system.SetStiffContact(true);
            }
        }

        NativeCablePolylineSample initSample;
        buildCablePreviewTubeMesh(pts, props.visualRadiusMm, std::vector<double>(nodeCount, 0.0), initSample, true);
        rt.referenceNodes = std::move(initSample.referenceNodes);
        rt.surfaceTriangles = std::move(initSample.surfaceTriangles);
        system.cables.flexibleCables.push_back(std::move(rt));
    }

    if (!pendingAncf.empty()) {
        struct AncfNodeDamperLoad final : public motion::MotionLoadCustomMultiple {
            double dampC = 1.0;
            int nNodes = 0;
            AncfNodeDamperLoad(std::vector<std::shared_ptr<motion::MotionLoadable>>& lds, double c)
                : motion::MotionLoadCustomMultiple(lds), dampC(c), nNodes(static_cast<int>(lds.size())) {}
            motion::MotionObj* Clone() const override { return new AncfNodeDamperLoad(*this); }
            bool IsStiff() override { return true; }
            void LoadIntLoadResidual_Mv(motion::MotionVectorDynamic<>&,
                                        const motion::MotionVectorDynamic<>&,
                                        double) override {}
            void ComputeQ(motion::MotionState*, motion::MotionStateDelta* state_w) override
            {
                const int nw = LoadGet_ndof_w();
                if (load_Q.size() != nw)
                    load_Q.setZero(nw);
                else
                    load_Q.setZero();
                if (!state_w || nw < 6 * nNodes || state_w->size() < 6 * nNodes)
                    return;
                for (int k = 1; k + 1 < nNodes; ++k) {
                    const int off = k * 6;
                    const double dvx = state_w->coeff(off + 0) - 0.5 * (state_w->coeff((k - 1) * 6 + 0) + state_w->coeff((k + 1) * 6 + 0));
                    const double dvy = state_w->coeff(off + 1) - 0.5 * (state_w->coeff((k - 1) * 6 + 1) + state_w->coeff((k + 1) * 6 + 1));
                    const double dvz = state_w->coeff(off + 2) - 0.5 * (state_w->coeff((k - 1) * 6 + 2) + state_w->coeff((k + 1) * 6 + 2));
                    load_Q(off + 0) = -dampC * dvx;
                    load_Q(off + 1) = -dampC * dvy;
                    load_Q(off + 2) = -dampC * dvz;
                }
            }
        };

        system.runSetupInitial();
        for (const auto& item : pendingAncf) {
            auto& rt = system.cables.flexibleCables[item.cableIndex];
            const int nodeCount = static_cast<int>(rt.ancfNodes.size());
            for (int k = 0; k < nodeCount; ++k) {
                rt.ancfNodes[k]->SetPos(item.pts[k]);
                rt.ancfNodes[k]->SetD(item.tangents[k]);
            }
            // 在 SetupInitial 确定 MotionNodeFEAxyzD 节点自由度(m_dof_actual=6)后再挂接外挂阻尼，避免 load_Q 尺寸为零
            std::vector<std::shared_ptr<motion::MotionLoadable>> ancfLoadables;
            ancfLoadables.reserve(nodeCount);
            for (const auto& nd : rt.ancfNodes)
                ancfLoadables.push_back(nd);
            auto damperContainer = std::make_shared<motion::MotionLoadContainer>();
            damperContainer->Add(std::make_shared<AncfNodeDamperLoad>(ancfLoadables, item.cNode));
            system.Add(damperContainer);

            auto linkPI = std::make_shared<motion::fea::MotionLinkPointFrame>();
            linkPI->Initialize(rt.ancfNodes.front(), item.bodyI);
            system.AddLink(linkPI);
            if (item.endCondI == QLatin1String("Clamped")) {
                auto linkDI = std::make_shared<motion::fea::MotionLinkDirFrame>();
                linkDI->Initialize(rt.ancfNodes.front(), item.bodyI);
                system.AddLink(linkDI);
            }
            if (item.endCondJ != QLatin1String("Free") && item.bodyJ) {
                auto linkPJ = std::make_shared<motion::fea::MotionLinkPointFrame>();
                linkPJ->Initialize(rt.ancfNodes.back(), item.bodyJ);
                system.AddLink(linkPJ);
                if (item.endCondJ == QLatin1String("Clamped")) {
                    auto linkDJ = std::make_shared<motion::fea::MotionLinkDirFrame>();
                    linkDJ->Initialize(rt.ancfNodes.back(), item.bodyJ);
                    system.AddLink(linkDJ);
                }
            }
        }
    }

    for (const auto& val : input.document.collection("pulleyCables")) {
        const QJsonObject o = val.toObject();
        if (!o.value("enabled").toBool(true))
            continue;

        const int id = o.value("id").toInt(-1);
        const int bI = o.value("bodyIId").toInt(-1);
        const int bJ = o.value("bodyJId").toInt(-1);
        auto bodyI = resolveCableBody(system, bI, bodyOverrides, QStringLiteral("pc_%1_I").arg(id));
        auto bodyJ = resolveCableBody(system, bJ, bodyOverrides, QStringLiteral("pc_%1_J").arg(id));
        if (!bodyI || !bodyJ)
            failCable(QStringLiteral("滑轮拉索 %1 的首尾锚点安装体不存在。").arg(id));

        const motion::MotionVector<> worldI = jsonVec(o.value("localI"));
        const motion::MotionVector<> worldJ = jsonVec(o.value("localJ"));

        std::vector<PulleyWheelRef> wheels;
        std::vector<std::shared_ptr<motion::MotionBody>> uniqueBodyList;
        std::set<const motion::MotionBody*> seenBodies;
        auto trackBody = [&](const std::shared_ptr<motion::MotionBody>& b) {
            if (b && !b->GetBodyFixed() && seenBodies.insert(b.get()).second)
                uniqueBodyList.push_back(b);
        };
        trackBody(bodyI);
        trackBody(bodyJ);

        const auto pulleyArr = o.value("pulleys").toArray();
        for (int pi = 0; pi < pulleyArr.size(); ++pi) {
            const auto po = pulleyArr.at(pi).toObject();
            const int pb = po.value("bodyId").toInt(-1);
            auto pBody = resolveCableBody(system, pb, bodyOverrides, QStringLiteral("pc_%1_P_%2").arg(id).arg(pi));
            if (!pBody)
                failCable(QStringLiteral("滑轮拉索 %1 的第 %2 个滑轮挂载体不存在。").arg(id).arg(pi + 1));
            trackBody(pBody);
            PulleyWheelRef ref;
            ref.body = pBody;
            ref.localCenter = pBody->TransformPointParentToLocal(jsonVec(po.value("center")));
            ref.localAxis = normalizedOr(pBody->TransformDirectionParentToLocal(
                                             normalizedOr(jsonVec(po.value("axis")), motion::MotionVector<>(0, 0, 1))),
                                         motion::MotionVector<>(0, 0, 1));
            ref.radiusMm = std::max(0.0, po.value("radius").toDouble(10.0));
            ref.wrapSide = po.value("wrapSide").toInt(1) >= 0 ? 1 : -1;
            ref.frictionCoeff = std::max(0.0, po.value("frictionCoeff").toDouble(0.0));
            wheels.push_back(std::move(ref));
        }

        if (uniqueBodyList.empty())
            failCable(QStringLiteral("滑轮拉索 %1 没有挂载任何可动运动体，至少一端或滑轮需位于活动刚体上。").arg(id));

        std::vector<std::shared_ptr<motion::MotionLoadable>> loadables;
        loadables.reserve(uniqueBodyList.size());
        for (const auto& b : uniqueBodyList)
            loadables.push_back(b);

        auto load = std::make_shared<NativePulleyCableLoad>(loadables, uniqueBodyList);
        load->anchorI = {load->registerBodySlot(bodyI), bodyI, bodyI->TransformPointParentToLocal(worldI)};
        load->anchorJ = {load->registerBodySlot(bodyJ), bodyJ, bodyJ->TransformPointParentToLocal(worldJ)};
        for (auto& w : wheels)
            w.slot = load->registerBodySlot(w.body);
        load->pulleys = std::move(wheels);
        load->capstanFriction = (o.value("tensionMode").toString("EqualTension") == QLatin1String("CapstanFriction"));
        load->stiffnessMNmm = std::max(1e-3, o.value("stiffness").toDouble(500.0)) * 1000.0;
        load->dampingMNsMm = std::max(0.0, o.value("damping").toDouble(1.0)) * 1000.0;
        load->engagementWidthMm = std::max(0.0, o.value("engagementWidth").toDouble(0.1));

        std::vector<motion::MotionVector<>> initPoly;
        double initTotalLen = 0.0;
        buildPulleyPreviewPolyline(o, initPoly, &initTotalLen);

        if (o.value("preloadMode").toString("PreloadForce") == QLatin1String("FreeLength")) {
            load->freeLengthMm = std::max(1e-3, o.value("freeLength").toDouble(initTotalLen));
        } else {
            const double preloadN = std::max(0.0, o.value("preloadForce").toDouble(0.0));
            const double slackMm = std::max(0.0, o.value("initialSlack").toDouble(0.0));
            const double kNmm = std::max(1e-6, o.value("stiffness").toDouble(500.0));
            load->freeLengthMm = initTotalLen + slackMm - preloadN / kNmm;
            if (load->freeLengthMm <= 1e-3)
                failCable(QStringLiteral("滑轮拉索 %1 初始预张力 %2 N 过大，导致无应力自由长非正。").arg(id).arg(preloadN));
        }

        auto container = std::make_shared<motion::MotionLoadContainer>();
        container->Add(load);
        system.Add(container);

        NativePulleyCableRuntime rt;
        rt.id = id;
        rt.name = o.value("name").toString(QStringLiteral("滑轮拉索_%1").arg(id));
        rt.radiusMm = 0.5 * std::max(0.4, o.value("visualDiameter").toDouble(4.0));
        rt.areaMm2 = std::max(0.1, kPi * rt.radiusMm * rt.radiusMm);

        NativeCablePolylineSample initTube;
        buildCablePreviewTubeMesh(initPoly, rt.radiusMm, std::vector<double>(initPoly.size(), 0.0), initTube, true);
        rt.referenceNodes = std::move(initTube.referenceNodes);
        rt.surfaceTriangles = std::move(initTube.surfaceTriangles);
        rt.load = load;
        system.cables.pulleyCables.push_back(std::move(rt));
    }

    system.hasNativeFlexibleCables = hasFlexCable;
}

void sampleNativeCables(NativeMotionSystem& system, double time)
{
    for (auto& rt : system.cables.flexibleCables) {
        if (!rt.history.empty() && rt.history.back().time >= time)
            continue;
        NativeFlexibleCableFrameRecord rec;
        rec.time = time;
        rec.minTensionN = std::numeric_limits<double>::infinity();

        std::vector<motion::MotionVector<>> nodePts;
        std::vector<double> nodeStress;

        if (!rt.useAncf) {
            const int nNodes = static_cast<int>(rt.eulerNodes.size());
            const int nElems = static_cast<int>(rt.eulerElems.size());
            nodePts.reserve(nNodes);
            for (const auto& nd : rt.eulerNodes)
                nodePts.push_back(nd->Frame().GetPos());
            nodeStress.assign(nNodes, 0.0);
            std::vector<int> counts(nNodes, 0);

            const double wb = std::max(1e-6, 0.5 * (rt.props.iyyMm4 + rt.props.izzMm4) / std::max(1e-3, rt.props.outerRadiusMm));
            const double wt = std::max(1e-6, rt.props.jMm4 / std::max(1e-3, rt.props.outerRadiusMm));

            for (int e = 0; e < nElems; ++e) {
                motion::MotionVector<> Fforce, Mtorque;
                rt.eulerElems[e]->EvaluateSectionForceTorque(0.0, Fforce, Mtorque);
                const double tN = Fforce.x() * 0.001;
                const double mbNmm = std::hypot(Mtorque.y(), Mtorque.z()) * 0.001;
                const double mtNmm = std::abs(Mtorque.x()) * 0.001;
                const double sigAxial = std::abs(tN) / std::max(1e-6, rt.props.areaMm2);
                const double sigBend = mbNmm / wb;
                const double tauTor = mtNmm / wt;
                const double vmMPa = std::sqrt((sigAxial + sigBend) * (sigAxial + sigBend) + 3.0 * tauTor * tauTor);

                if (e == 0) rec.endTensionIN = tN;
                if (e == nElems - 1) rec.endTensionJN = tN;
                rec.maxTensionN = std::max(rec.maxTensionN, tN);
                rec.minTensionN = std::min(rec.minTensionN, tN);
                rec.maxBendingMomentNmm = std::max(rec.maxBendingMomentNmm, mbNmm);
                rec.maxEquivalentStressMPa = std::max(rec.maxEquivalentStressMPa, vmMPa);

                nodeStress[e] += vmMPa;
                nodeStress[e + 1] += vmMPa;
                counts[e]++;
                counts[e + 1]++;
            }
            for (int k = 0; k < nNodes; ++k)
                if (counts[k] > 0) nodeStress[k] /= static_cast<double>(counts[k]);

            if (!rt.bindings.empty() && rt.bindings.front().mateLink) {
                rec.clampForceIN = extractMateForceWorldN(rt.bindings.front().mateLink);
                rec.clampTorqueINmm = extractMateTorqueWorldNmm(rt.bindings.front().mateLink);
            }
            if (rt.bindings.size() >= 2 && rt.bindings[1].nodeIndex == nNodes - 1 && rt.bindings[1].mateLink) {
                rec.clampForceJN = extractMateForceWorldN(rt.bindings[1].mateLink);
                rec.clampTorqueJNmm = extractMateTorqueWorldNmm(rt.bindings[1].mateLink);
            }
        } else {
            const int nNodes = static_cast<int>(rt.ancfNodes.size());
            const int nElems = static_cast<int>(rt.ancfElems.size());
            nodePts.reserve(nNodes);
            for (const auto& nd : rt.ancfNodes)
                nodePts.push_back(nd->GetPos());
            nodeStress.assign(nNodes, 0.0);
            std::vector<int> counts(nNodes, 0);

            const double wb = std::max(1e-6, 0.5 * (rt.props.iyyMm4 + rt.props.izzMm4) / std::max(1e-3, rt.props.outerRadiusMm));
            for (int e = 0; e < nElems; ++e) {
                motion::MotionVector<> strainV(0, 0, 0);
                rt.ancfElems[e]->EvaluateSectionStrain(0.0, strainV);
                const double epsAxial = 0.5 * strainV.x();
                const double kappa = std::abs(strainV.y());
                const double tN = rt.props.EA_N * epsAxial;
                const double mbNmm = 0.5 * (rt.props.EIy_Nmm2 + rt.props.EIz_Nmm2) * kappa;
                const double sigAxial = std::abs(tN) / std::max(1e-6, rt.props.areaMm2);
                const double vmMPa = sigAxial + mbNmm / wb;

                if (e == 0) rec.endTensionIN = tN;
                if (e == nElems - 1) rec.endTensionJN = tN;
                rec.maxTensionN = std::max(rec.maxTensionN, tN);
                rec.minTensionN = std::min(rec.minTensionN, tN);
                rec.maxBendingMomentNmm = std::max(rec.maxBendingMomentNmm, mbNmm);
                rec.maxEquivalentStressMPa = std::max(rec.maxEquivalentStressMPa, vmMPa);

                nodeStress[e] += vmMPa;
                nodeStress[e + 1] += vmMPa;
                counts[e]++;
                counts[e + 1]++;
            }
            for (int k = 0; k < nNodes; ++k)
                if (counts[k] > 0) nodeStress[k] /= static_cast<double>(counts[k]);
        }

        if (!std::isfinite(rec.minTensionN))
            rec.minTensionN = 0.0;

        NativeCablePolylineSample tube;
        buildCablePreviewTubeMesh(nodePts, rt.props.visualRadiusMm, nodeStress, tube, false);
        rec.vertexPositions = std::move(tube.vertexPositions);
        rec.vertexStressMPa = std::move(tube.vertexStressMPa);
        rt.history.push_back(std::move(rec));
    }

    for (auto& rt : system.cables.pulleyCables) {
        if (!rt.history.empty() && rt.history.back().time >= time)
            continue;
        if (!rt.load)
            continue;
        rt.load->evaluateState(nullptr, nullptr, true, rt.areaMm2);

        NativePulleyCableFrameRecord rec;
        rec.time = time;
        rec.maxTensionN = rt.load->lastMaxTensionN;
        rec.minTensionN = rt.load->lastMinTensionN;
        rec.totalLengthMm = rt.load->lastTotalLengthMm;
        rec.extensionMm = rt.load->lastExtensionMm;
        rec.anchorForceIN = rt.load->lastAnchorForceIN;
        rec.anchorForceJN = rt.load->lastAnchorForceJN;
        rec.pulleyReactionsN = rt.load->lastPulleyReactionsN;

        NativeCablePolylineSample tube;
        const int targetRings = (rt.referenceNodes.size() >= 6)
            ? static_cast<int>((rt.referenceNodes.size() / 3 - 2) / 8)
            : 0;
        std::vector<double> ringStress(targetRings, rt.load->lastMaxTensionN / std::max(0.1, rt.areaMm2));
        if (targetRings >= 2 && !rt.load->lastCenterlinePoints.empty()) {
            const auto& pts = rt.load->lastCenterlinePoints;
            const auto& sts = rt.load->lastPointStressMPa;
            const int nSrc = static_cast<int>(pts.size());
            std::vector<motion::MotionVector<>> ringPts(targetRings);
            for (int r = 0; r < targetRings; ++r) {
                const double f = static_cast<double>(r) / static_cast<double>(targetRings - 1);
                const double pos = f * static_cast<double>(nSrc - 1);
                const int i0 = std::clamp(static_cast<int>(std::floor(pos)), 0, nSrc - 1);
                const int i1 = std::min(nSrc - 1, i0 + 1);
                const double a = pos - static_cast<double>(i0);
                ringPts[r] = pts[i0] * (1.0 - a) + pts[i1] * a;
                if (i0 < static_cast<int>(sts.size()) && i1 < static_cast<int>(sts.size()))
                    ringStress[r] = sts[i0] * (1.0 - a) + sts[i1] * a;
            }
            buildCablePreviewTubeMesh(ringPts, rt.radiusMm, ringStress, tube, false);
        }
        rec.vertexPositions = std::move(tube.vertexPositions);
        rec.vertexStressMPa = std::move(tube.vertexStressMPa);
        rt.history.push_back(std::move(rec));
    }
}

std::vector<std::size_t> captureNativeCableFrameCounts(const NativeMotionSystem& system)
{
    std::vector<std::size_t> counts;
    counts.reserve(system.cables.flexibleCables.size() + system.cables.pulleyCables.size());
    for (const auto& rt : system.cables.flexibleCables)
        counts.push_back(rt.history.size());
    for (const auto& rt : system.cables.pulleyCables)
        counts.push_back(rt.history.size());
    return counts;
}

void restoreNativeCableFrameCounts(NativeMotionSystem& system, const std::vector<std::size_t>& counts)
{
    std::size_t idx = 0;
    for (auto& rt : system.cables.flexibleCables) {
        if (idx >= counts.size()) return;
        if (rt.history.size() > counts[idx])
            rt.history.resize(counts[idx]);
        ++idx;
    }
    for (auto& rt : system.cables.pulleyCables) {
        if (idx >= counts.size()) return;
        if (rt.history.size() > counts[idx])
            rt.history.resize(counts[idx]);
        ++idx;
    }
}

void appendNativeCableResults(const NativeMotionSystem& system, RigidResult& result)
{
    const std::size_t nFrames = result.frames.size();
    if (nFrames == 0)
        return;

    auto matchFrameIndex = [&](const auto& history, double t) -> std::size_t {
        if (history.empty()) return 0;
        auto it = std::lower_bound(history.begin(), history.end(), t - 1e-9,
                                   [](const auto& lhs, double time) { return lhs.time < time; });
        if (it == history.end()) return history.size() - 1;
        return static_cast<std::size_t>(std::distance(history.begin(), it));
    };

    for (const auto& rt : system.cables.flexibleCables) {
        if (rt.history.empty()) continue;
        ResultChannel chMaxT{QStringLiteral("flexibleCables"), rt.id, QStringLiteral("MaxTension"), QStringLiteral("N"), 1, {}};
        ResultChannel chMinT{QStringLiteral("flexibleCables"), rt.id, QStringLiteral("MinTension"), QStringLiteral("N"), 1, {}};
        ResultChannel chMaxM{QStringLiteral("flexibleCables"), rt.id, QStringLiteral("MaxBendingMoment"), QStringLiteral("N·mm"), 1, {}};
        ResultChannel chMaxS{QStringLiteral("flexibleCables"), rt.id, QStringLiteral("MaxEquivalentStress"), QStringLiteral("MPa"), 1, {}};
        ResultChannel chEndTI{QStringLiteral("flexibleCables"), rt.id, QStringLiteral("EndTensionI"), QStringLiteral("N"), 1, {}};
        ResultChannel chEndTJ{QStringLiteral("flexibleCables"), rt.id, QStringLiteral("EndTensionJ"), QStringLiteral("N"), 1, {}};
        ResultChannel chForceI{QStringLiteral("flexibleCables"), rt.id, QStringLiteral("ClampForceI"), QStringLiteral("N"), 3, {}};
        ResultChannel chTorqueI{QStringLiteral("flexibleCables"), rt.id, QStringLiteral("ClampTorqueI"), QStringLiteral("N·mm"), 3, {}};
        ResultChannel chForceJ{QStringLiteral("flexibleCables"), rt.id, QStringLiteral("ClampForceJ"), QStringLiteral("N"), 3, {}};
        ResultChannel chTorqueJ{QStringLiteral("flexibleCables"), rt.id, QStringLiteral("ClampTorqueJ"), QStringLiteral("N·mm"), 3, {}};

        RigidFlexResult meshRes;
        meshRes.flexId = 10000 + rt.id;
        meshRes.bodyId = -10000 - rt.id;
        meshRes.referenceNodes = rt.referenceNodes;
        meshRes.surfaceTriangles = rt.surfaceTriangles;
        meshRes.reducedDynamics = false;

        for (std::size_t fi = 0; fi < nFrames; ++fi) {
            const auto& r = rt.history[matchFrameIndex(rt.history, result.frames[fi].seconds)];
            chMaxT.values.push_back(r.maxTensionN);
            chMinT.values.push_back(r.minTensionN);
            chMaxM.values.push_back(r.maxBendingMomentNmm);
            chMaxS.values.push_back(r.maxEquivalentStressMPa);
            chEndTI.values.push_back(r.endTensionIN);
            chEndTJ.values.push_back(r.endTensionJN);
            chForceI.values.insert(chForceI.values.end(), r.clampForceIN.begin(), r.clampForceIN.end());
            chTorqueI.values.insert(chTorqueI.values.end(), r.clampTorqueINmm.begin(), r.clampTorqueINmm.end());
            chForceJ.values.insert(chForceJ.values.end(), r.clampForceJN.begin(), r.clampForceJN.end());
            chTorqueJ.values.insert(chTorqueJ.values.end(), r.clampTorqueJNmm.begin(), r.clampTorqueJNmm.end());
            meshRes.nodePositions.push_back(r.vertexPositions);
            meshRes.modalCoordinates.push_back(r.vertexStressMPa);
        }
        result.channels.push_back(std::move(chMaxT));
        result.channels.push_back(std::move(chMinT));
        result.channels.push_back(std::move(chMaxM));
        result.channels.push_back(std::move(chMaxS));
        result.channels.push_back(std::move(chEndTI));
        result.channels.push_back(std::move(chEndTJ));
        result.channels.push_back(std::move(chForceI));
        result.channels.push_back(std::move(chTorqueI));
        result.channels.push_back(std::move(chForceJ));
        result.channels.push_back(std::move(chTorqueJ));
        if (!meshRes.surfaceTriangles.empty())
            result.flexBodies.push_back(std::move(meshRes));
    }

    for (const auto& rt : system.cables.pulleyCables) {
        if (rt.history.empty()) continue;
        ResultChannel chMaxT{QStringLiteral("pulleyCables"), rt.id, QStringLiteral("MaxTension"), QStringLiteral("N"), 1, {}};
        ResultChannel chMinT{QStringLiteral("pulleyCables"), rt.id, QStringLiteral("MinTension"), QStringLiteral("N"), 1, {}};
        ResultChannel chLen{QStringLiteral("pulleyCables"), rt.id, QStringLiteral("TotalLength"), QStringLiteral("mm"), 1, {}};
        ResultChannel chExt{QStringLiteral("pulleyCables"), rt.id, QStringLiteral("Extension"), QStringLiteral("mm"), 1, {}};
        ResultChannel chAncI{QStringLiteral("pulleyCables"), rt.id, QStringLiteral("AnchorForceI"), QStringLiteral("N"), 3, {}};
        ResultChannel chAncJ{QStringLiteral("pulleyCables"), rt.id, QStringLiteral("AnchorForceJ"), QStringLiteral("N"), 3, {}};

        const int nP = rt.load ? static_cast<int>(rt.load->pulleys.size()) : 0;
        std::vector<ResultChannel> chPulleys;
        chPulleys.reserve(nP);
        for (int pi = 0; pi < nP; ++pi)
            chPulleys.push_back({QStringLiteral("pulleyCables"), rt.id, QStringLiteral("PulleyReaction_%1").arg(pi + 1), QStringLiteral("N"), 3, {}});

        RigidFlexResult meshRes;
        meshRes.flexId = 20000 + rt.id;
        meshRes.bodyId = -20000 - rt.id;
        meshRes.referenceNodes = rt.referenceNodes;
        meshRes.surfaceTriangles = rt.surfaceTriangles;
        meshRes.reducedDynamics = false;

        for (std::size_t fi = 0; fi < nFrames; ++fi) {
            const auto& r = rt.history[matchFrameIndex(rt.history, result.frames[fi].seconds)];
            chMaxT.values.push_back(r.maxTensionN);
            chMinT.values.push_back(r.minTensionN);
            chLen.values.push_back(r.totalLengthMm);
            chExt.values.push_back(r.extensionMm);
            chAncI.values.insert(chAncI.values.end(), r.anchorForceIN.begin(), r.anchorForceIN.end());
            chAncJ.values.insert(chAncJ.values.end(), r.anchorForceJN.begin(), r.anchorForceJN.end());
            for (int pi = 0; pi < nP; ++pi) {
                const auto f = (pi < static_cast<int>(r.pulleyReactionsN.size()))
                    ? r.pulleyReactionsN[pi]
                    : std::array<double, 3>{0.0, 0.0, 0.0};
                chPulleys[pi].values.insert(chPulleys[pi].values.end(), f.begin(), f.end());
            }
            if (!r.vertexPositions.empty())
                meshRes.nodePositions.push_back(r.vertexPositions);
            if (!r.vertexStressMPa.empty())
                meshRes.modalCoordinates.push_back(r.vertexStressMPa);
        }
        result.channels.push_back(std::move(chMaxT));
        result.channels.push_back(std::move(chMinT));
        result.channels.push_back(std::move(chLen));
        result.channels.push_back(std::move(chExt));
        result.channels.push_back(std::move(chAncI));
        result.channels.push_back(std::move(chAncJ));
        for (auto& cp : chPulleys)
            result.channels.push_back(std::move(cp));
        if (!meshRes.surfaceTriangles.empty() && meshRes.nodePositions.size() == nFrames)
            result.flexBodies.push_back(std::move(meshRes));
    }

    if (system.sourceInput) {
        auto resolveEndpoint = [&](const QJsonObject& tc, bool isEndI, int& outBodyId, motion::MotionVector<>& outPt0) {
            const QString mKey = isEndI ? QStringLiteral("markerIId") : QStringLiteral("markerJId");
            if (tc.contains(mKey)) {
                const int mid = tc.value(mKey).toInt(-1);
                const auto mo = system.sourceInput->document.entity(QStringLiteral("markers"), mid);
                if (!mo.isEmpty()) {
                    outBodyId = mo.value(QStringLiteral("bodyId")).toInt(-1);
                    outPt0 = jsonVec(mo.value(QStringLiteral("position")), motion::MotionVector<>(0, 0, 0));
                    return;
                }
            }
            outBodyId = tc.value(isEndI ? QStringLiteral("bodyIId") : QStringLiteral("bodyJId")).toInt(-1);
            outPt0 = jsonVec(tc.value(isEndI ? QStringLiteral("localI") : QStringLiteral("localJ")), motion::MotionVector<>(0, 0, 0));
        };

        auto findBodyState = [&](std::size_t fi, int bid) -> const BodyState* {
            if (bid < 0 || fi >= result.frames.size())
                return nullptr;
            for (const auto& bs : result.frames[fi].bodies) {
                if (bs.bodyId == bid)
                    return &bs;
            }
            return nullptr;
        };

        auto evalBodyPoint = [&](int bid, const motion::MotionVector<>& pt0, std::size_t fi) -> motion::MotionVector<> {
            if (bid < 0)
                return pt0;
            const BodyState* s0 = findBodyState(0, bid);
            const BodyState* st = findBodyState(fi, bid);
            if (!s0 || !st)
                return pt0;
            const motion::MotionVector<> p0(s0->positionMm[0], s0->positionMm[1], s0->positionMm[2]);
            const motion::MotionVector<> pT(st->positionMm[0], st->positionMm[1], st->positionMm[2]);
            const motion::MotionQuaternion<> q0(s0->rotation[0], s0->rotation[1], s0->rotation[2], s0->rotation[3]);
            const motion::MotionQuaternion<> qT(st->rotation[0], st->rotation[1], st->rotation[2], st->rotation[3]);
            const motion::MotionQuaternion<> dq = qT * q0.GetConjugate();
            return pT + dq.Rotate(pt0 - p0);
        };

        for (const auto& val : system.sourceInput->document.collection(QStringLiteral("tensionCables"))) {
            const auto tc = val.toObject();
            if (!tc.value(QStringLiteral("enabled")).toBool(true))
                continue;
            const int id = tc.value(QStringLiteral("id")).toInt(-1);
            if (id < 0)
                continue;

            int bidI = -1, bidJ = -1;
            motion::MotionVector<> pI0, pJ0;
            resolveEndpoint(tc, true, bidI, pI0);
            resolveEndpoint(tc, false, bidJ, pJ0);
            if ((pJ0 - pI0).Length() <= 1e-4)
                continue;

            const ResultChannel* chMag = nullptr;
            for (const auto& ch : result.channels) {
                if (ch.sourceType == QLatin1String("tensionCables") && ch.sourceId == id
                    && ch.variable == QLatin1String("Magnitude")) {
                    chMag = &ch;
                    break;
                }
            }

            const double visDiam = std::max(0.4, tc.value(QStringLiteral("visualDiameter")).toDouble(2.6));
            const double radiusMm = 0.5 * visDiam;
            const double areaMm2 = std::max(0.1, kPi * radiusMm * radiusMm);

            NativeCablePolylineSample initTube;
            buildCablePreviewTubeMesh({pI0, pJ0}, radiusMm, {0.0, 0.0}, initTube, true);
            if (initTube.surfaceTriangles.empty())
                continue;

            RigidFlexResult meshRes;
            meshRes.flexId = 30000 + id;
            meshRes.bodyId = -30000 - id;
            meshRes.referenceNodes = std::move(initTube.referenceNodes);
            meshRes.surfaceTriangles = std::move(initTube.surfaceTriangles);
            meshRes.reducedDynamics = false;
            meshRes.nodePositions.reserve(nFrames);
            meshRes.modalCoordinates.reserve(nFrames);

            for (std::size_t fi = 0; fi < nFrames; ++fi) {
                const motion::MotionVector<> pI = evalBodyPoint(bidI, pI0, fi);
                const motion::MotionVector<> pJ = evalBodyPoint(bidJ, pJ0, fi);
                const double forceN = (chMag && fi < chMag->values.size()) ? std::max(0.0, chMag->values[fi]) : 0.0;
                const double stressMPa = forceN / areaMm2;
                NativeCablePolylineSample frameTube;
                buildCablePreviewTubeMesh({pI, pJ}, radiusMm, {stressMPa, stressMPa}, frameTube, false);
                meshRes.nodePositions.push_back(std::move(frameTube.vertexPositions));
                meshRes.modalCoordinates.push_back(std::move(frameTube.vertexStressMPa));
            }
            if (meshRes.nodePositions.size() == nFrames)
                result.flexBodies.push_back(std::move(meshRes));
        }
    }
}

} // namespace MotionOcc
