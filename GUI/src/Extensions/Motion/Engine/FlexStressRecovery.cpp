#pragma execution_character_set("utf-8")

#include "FlexStressRecovery.h"

#include "MotionJsonBridge.h"
#include "MotionModelStore.h"
#include "NativeMotionGeometry.h"
#include "NativeMotionSolver.h"
#include "mMotionFlexBridge.h"
#include "mMotionRefMap.h"
#include "mMotionResultData.h"

#include "mMaterialBase.h"
#include "mMaterialManager.h"
#include "mMeshData.h"
#include "mModelData.h"

#include <QJsonArray>
#include <QJsonObject>
#include <QMutex>
#include <QMutexLocker>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <set>
#include <tuple>
#include <unordered_map>

namespace MxMotionExt
{
    namespace
    {
        constexpr double kPi = 3.1415926535897932384626433832795;

        Eigen::Matrix<double, 6, 6> buildIsotropicConstitutiveD(double E, double nu)
        {
            const double c = E / ((1.0 + nu) * (1.0 - 2.0 * nu));
            const double d11 = c * (1.0 - nu);
            const double d12 = c * nu;
            const double d44 = c * 0.5 * (1.0 - 2.0 * nu);
            Eigen::Matrix<double, 6, 6> D = Eigen::Matrix<double, 6, 6>::Zero();
            D(0, 0) = D(1, 1) = D(2, 2) = d11;
            D(0, 1) = D(1, 0) = D(0, 2) = D(2, 0) = D(1, 2) = D(2, 1) = d12;
            D(3, 3) = D(4, 4) = D(5, 5) = d44;
            return D;
        }

        double solidAngleTriangle(
            const Eigen::Vector3d& p,
            const Eigen::Vector3d& a,
            const Eigen::Vector3d& b,
            const Eigen::Vector3d& c)
        {
            const Eigen::Vector3d ra = a - p;
            const Eigen::Vector3d rb = b - p;
            const Eigen::Vector3d rc = c - p;
            const double la = ra.norm();
            const double lb = rb.norm();
            const double lc = rc.norm();
            if (la <= 1e-12 || lb <= 1e-12 || lc <= 1e-12)
                return 0.0;
            const double num = ra.dot(rb.cross(rc));
            const double den = la * lb * lc + ra.dot(rb) * lc + rb.dot(rc) * la + rc.dot(ra) * lb;
            return 2.0 * std::atan2(num, den);
        }

        double generalizedWindingNumber(
            const Eigen::Vector3d& p,
            const QVector<QVector3D>& nodes,
            const std::vector<int>& surfaceTris)
        {
            const int nNodes = nodes.size();
            const int nTris = static_cast<int>(surfaceTris.size() / 3);
            if (nTris < 4)
                return 1.0;
            double omega = 0.0;
            for (int t = 0; t < nTris; ++t)
            {
                const int i0 = surfaceTris[3 * static_cast<size_t>(t)];
                const int i1 = surfaceTris[3 * static_cast<size_t>(t) + 1];
                const int i2 = surfaceTris[3 * static_cast<size_t>(t) + 2];
                if (i0 < 0 || i1 < 0 || i2 < 0 || i0 >= nNodes || i1 >= nNodes || i2 >= nNodes)
                    continue;
                const Eigen::Vector3d a(nodes[i0].x(), nodes[i0].y(), nodes[i0].z());
                const Eigen::Vector3d b(nodes[i1].x(), nodes[i1].y(), nodes[i1].z());
                const Eigen::Vector3d c(nodes[i2].x(), nodes[i2].y(), nodes[i2].z());
                omega += solidAngleTriangle(p, a, b, c);
            }
            return omega / (4.0 * kPi);
        }

        // 将源网格节点精确配准到目标参考节点（兼容缩聚导出按全局节点号重排及 RBE2 附加主节点）
        bool remapTetrahedraByCoordinates(
            const std::vector<double>& srcCoordsFlat,
            const std::vector<int>& srcTetsFlat,
            const QVector<QVector3D>& dstNodes,
            std::vector<std::array<int, 4>>& outTets)
        {
            outTets.clear();
            const int nSrc = static_cast<int>(srcCoordsFlat.size() / 3);
            const int nDst = dstNodes.size();
            const int nTets = static_cast<int>(srcTetsFlat.size() / 4);
            if (nSrc < 4 || nDst < 4 || nTets < 1)
                return false;

            // 先检查直接同序一一对应
            if (nSrc <= nDst)
            {
                double maxDiff2 = 0.0;
                for (int i = 0; i < nSrc; ++i)
                {
                    const double dx = srcCoordsFlat[3 * static_cast<size_t>(i)] - dstNodes[i].x();
                    const double dy = srcCoordsFlat[3 * static_cast<size_t>(i) + 1] - dstNodes[i].y();
                    const double dz = srcCoordsFlat[3 * static_cast<size_t>(i) + 2] - dstNodes[i].z();
                    maxDiff2 = std::max(maxDiff2, dx * dx + dy * dy + dz * dz);
                    if (maxDiff2 > 1e-4)
                        break;
                }
                if (maxDiff2 <= 1e-4)
                {
                    outTets.reserve(static_cast<size_t>(nTets));
                    for (int t = 0; t < nTets; ++t)
                    {
                        const int a = srcTetsFlat[4 * static_cast<size_t>(t)];
                        const int b = srcTetsFlat[4 * static_cast<size_t>(t) + 1];
                        const int c = srcTetsFlat[4 * static_cast<size_t>(t) + 2];
                        const int d = srcTetsFlat[4 * static_cast<size_t>(t) + 3];
                        if (a >= 0 && b >= 0 && c >= 0 && d >= 0 && a < nDst && b < nDst && c < nDst && d < nDst)
                            outTets.push_back({a, b, c, d});
                    }
                    return !outTets.empty();
                }
            }

            // 空间网格哈希精确配准
            std::map<std::tuple<long long, long long, long long>, int> spatialHash;
            for (int j = 0; j < nDst; ++j)
            {
                const auto key = std::make_tuple(
                    std::llround(static_cast<double>(dstNodes[j].x()) * 100.0),
                    std::llround(static_cast<double>(dstNodes[j].y()) * 100.0),
                    std::llround(static_cast<double>(dstNodes[j].z()) * 100.0));
                spatialHash.emplace(key, j);
            }

            std::vector<int> srcToDst(static_cast<size_t>(nSrc), -1);
            int matchedCount = 0;
            for (int i = 0; i < nSrc; ++i)
            {
                const double sx = srcCoordsFlat[3 * static_cast<size_t>(i)];
                const double sy = srcCoordsFlat[3 * static_cast<size_t>(i) + 1];
                const double sz = srcCoordsFlat[3 * static_cast<size_t>(i) + 2];
                const long long kx = std::llround(sx * 100.0);
                const long long ky = std::llround(sy * 100.0);
                const long long kz = std::llround(sz * 100.0);

                int bestJ = -1;
                double bestD2 = 0.04; // <= 0.2 mm
                for (long long dx = -1; dx <= 1; ++dx)
                {
                    for (long long dy = -1; dy <= 1; ++dy)
                    {
                        for (long long dz = -1; dz <= 1; ++dz)
                        {
                            const auto it = spatialHash.find(std::make_tuple(kx + dx, ky + dy, kz + dz));
                            if (it == spatialHash.end())
                                continue;
                            const int j = it->second;
                            const double ex = sx - dstNodes[j].x();
                            const double ey = sy - dstNodes[j].y();
                            const double ez = sz - dstNodes[j].z();
                            const double d2 = ex * ex + ey * ey + ez * ez;
                            if (d2 < bestD2)
                            {
                                bestD2 = d2;
                                bestJ = j;
                            }
                        }
                    }
                }
                if (bestJ >= 0)
                {
                    srcToDst[static_cast<size_t>(i)] = bestJ;
                    ++matchedCount;
                }
            }

            if (matchedCount < std::min(4, nSrc))
                return false;

            outTets.reserve(static_cast<size_t>(nTets));
            for (int t = 0; t < nTets; ++t)
            {
                const int a0 = srcTetsFlat[4 * static_cast<size_t>(t)];
                const int b0 = srcTetsFlat[4 * static_cast<size_t>(t) + 1];
                const int c0 = srcTetsFlat[4 * static_cast<size_t>(t) + 2];
                const int d0 = srcTetsFlat[4 * static_cast<size_t>(t) + 3];
                if (a0 < 0 || b0 < 0 || c0 < 0 || d0 < 0 || a0 >= nSrc || b0 >= nSrc || c0 >= nSrc || d0 >= nSrc)
                    continue;
                const int a = srcToDst[static_cast<size_t>(a0)];
                const int b = srcToDst[static_cast<size_t>(b0)];
                const int c = srcToDst[static_cast<size_t>(c0)];
                const int d = srcToDst[static_cast<size_t>(d0)];
                if (a >= 0 && b >= 0 && c >= 0 && d >= 0 &&
                    a != b && a != c && a != d && b != c && b != d && c != d)
                {
                    outTets.push_back({a, b, c, d});
                }
            }
            return !outTets.empty();
        }

        // 提取弹性模态振型矩阵 Phi (3N x M)
        bool extractElasticModeShapes(
            int nNodes,
            int nInterfaces,
            int nModes,
            const double* psiData,
            size_t psiSize,
            const std::vector<double>& fallbackShapes,
            Eigen::MatrixXd& outModeShapes3NxM)
        {
            if (nNodes <= 0 || nModes <= 0)
                return false;
            const size_t rows = 3 * static_cast<size_t>(nNodes);
            const size_t modes = static_cast<size_t>(nModes);

            // 1) Shared 接口模态缩减：psi 为 3N x (6K + M)，后 M 列为弹性振型
            if (nInterfaces > 0 && psiData != nullptr)
            {
                const size_t offset = 6 * static_cast<size_t>(nInterfaces);
                const size_t cols = offset + modes;
                if (psiSize == rows * cols)
                {
                    outModeShapes3NxM.resize(static_cast<Eigen::Index>(rows), static_cast<Eigen::Index>(modes));
                    for (size_t r = 0; r < rows; ++r)
                    {
                        const double* srcRow = psiData + r * cols + offset;
                        for (size_t m = 0; m < modes; ++m)
                            outModeShapes3NxM(static_cast<Eigen::Index>(r), static_cast<Eigen::Index>(m)) = srcRow[m];
                    }
                    return outModeShapes3NxM.allFinite();
                }
            }

            // 2) MNF 正交归一化弹性模态基 / K=0：psi 为 3N x M
            if (psiData != nullptr && psiSize == rows * modes)
            {
                outModeShapes3NxM.resize(static_cast<Eigen::Index>(rows), static_cast<Eigen::Index>(modes));
                for (size_t r = 0; r < rows; ++r)
                {
                    const double* srcRow = psiData + r * modes;
                    for (size_t m = 0; m < modes; ++m)
                        outModeShapes3NxM(static_cast<Eigen::Index>(r), static_cast<Eigen::Index>(m)) = srcRow[m];
                }
                return outModeShapes3NxM.allFinite();
            }

            // 3) 回退：modalBasis.shapes (3N x M)
            if (fallbackShapes.size() == rows * modes)
            {
                outModeShapes3NxM.resize(static_cast<Eigen::Index>(rows), static_cast<Eigen::Index>(modes));
                for (size_t r = 0; r < rows; ++r)
                {
                    const double* srcRow = fallbackShapes.data() + r * modes;
                    for (size_t m = 0; m < modes; ++m)
                        outModeShapes3NxM(static_cast<Eigen::Index>(r), static_cast<Eigen::Index>(m)) = srcRow[m];
                }
                return outModeShapes3NxM.allFinite();
            }

            return false;
        }

        // 外表面三角面片平面应力 CST 模态应变补充（用于纯表面壳或凹角未覆盖表面节点）
        void accumulateUncoveredSurfaceCst(
            const QVector<QVector3D>& restNodesMm,
            const std::vector<int>& surfaceTriangles,
            double poissonRatio,
            const Eigen::Matrix<double, 6, 6>& D,
            const Eigen::MatrixXd& modeShapes3NxK,
            FlexSmoothingScheme smoothing,
            Eigen::MatrixXd& strainAccum6NxM,
            Eigen::MatrixXd& stressAccum6NxM,
            std::vector<double>& nodalWeights,
            std::vector<int>& nodalValence)
        {
            const int nNodes = restNodesMm.size();
            const int nModes = static_cast<int>(modeShapes3NxK.cols());
            const int nTris = static_cast<int>(surfaceTriangles.size() / 3);
            if (nTris < 1 || nNodes < 3 || nModes <= 0)
                return;

            std::vector<bool> needsFill(static_cast<size_t>(nNodes), false);
            bool anyNeedsFill = false;
            for (int v : surfaceTriangles)
            {
                if (v >= 0 && v < nNodes && nodalWeights[static_cast<size_t>(v)] <= 1e-12)
                {
                    needsFill[static_cast<size_t>(v)] = true;
                    anyNeedsFill = true;
                }
            }
            if (!anyNeedsFill)
                return;

            const double poissonFactor = -poissonRatio / std::max(1e-6, 1.0 - poissonRatio);
            Eigen::MatrixXd elemEps(6, nModes);

            for (int t = 0; t < nTris; ++t)
            {
                const int i0 = surfaceTriangles[3 * static_cast<size_t>(t)];
                const int i1 = surfaceTriangles[3 * static_cast<size_t>(t) + 1];
                const int i2 = surfaceTriangles[3 * static_cast<size_t>(t) + 2];
                if (i0 < 0 || i1 < 0 || i2 < 0 || i0 >= nNodes || i1 >= nNodes || i2 >= nNodes)
                    continue;
                if (!needsFill[static_cast<size_t>(i0)] &&
                    !needsFill[static_cast<size_t>(i1)] &&
                    !needsFill[static_cast<size_t>(i2)])
                {
                    continue;
                }

                const Eigen::Vector3d p0(restNodesMm[i0].x(), restNodesMm[i0].y(), restNodesMm[i0].z());
                const Eigen::Vector3d p1(restNodesMm[i1].x(), restNodesMm[i1].y(), restNodesMm[i1].z());
                const Eigen::Vector3d p2(restNodesMm[i2].x(), restNodesMm[i2].y(), restNodesMm[i2].z());

                const Eigen::Vector3d e1Raw = p1 - p0;
                const double L01 = e1Raw.norm();
                if (L01 <= 1e-9)
                    continue;
                const Eigen::Vector3d e1 = e1Raw / L01;
                const Eigen::Vector3d nRaw = e1Raw.cross(p2 - p0);
                const double doubleArea = nRaw.norm();
                if (doubleArea <= 1e-10)
                    continue;
                const Eigen::Vector3d nVec = nRaw / doubleArea;
                const Eigen::Vector3d e2 = nVec.cross(e1).normalized();

                const double x1 = L01;
                const double x2 = (p2 - p0).dot(e1);
                const double y2 = (p2 - p0).dot(e2);
                if (std::abs(y2) <= 1e-9)
                    continue;

                // 2D CST 形函数偏导: N0 = 1 - x/x1 - y*(1 - x2/x1)/y2, N1 = x/x1 - x2*y/(x1*y2), N2 = y/y2
                const double gx1 = 1.0 / x1;
                const double gy1 = -x2 / (x1 * y2);
                const double gx2 = 0.0;
                const double gy2 = 1.0 / y2;
                const double gx0 = -gx1;
                const double gy0 = -(gy1 + gy2);

                Eigen::Matrix3d Q;
                Q.col(0) = e1;
                Q.col(1) = e2;
                Q.col(2) = nVec;

                const int verts[3] = {i0, i1, i2};
                const double gx[3] = {gx0, gx1, gx2};
                const double gy[3] = {gy0, gy1, gy2};

                for (int m = 0; m < nModes; ++m)
                {
                    const Eigen::Vector3d u0 = modeShapes3NxK.block<3, 1>(3 * i0, m);
                    const Eigen::Vector3d u1 = modeShapes3NxK.block<3, 1>(3 * i1, m);
                    const Eigen::Vector3d u2 = modeShapes3NxK.block<3, 1>(3 * i2, m);
                    const Eigen::Vector3d uMean = (u0 + u1 + u2) / 3.0;
                    const Eigen::Vector3d uRel[3] = {u0 - uMean, u1 - uMean, u2 - uMean};

                    double eps11 = 0.0, eps22 = 0.0, gam12 = 0.0;
                    for (int a = 0; a < 3; ++a)
                    {
                        const double ua = uRel[a].dot(e1);
                        const double va = uRel[a].dot(e2);
                        eps11 += gx[a] * ua;
                        eps22 += gy[a] * va;
                        gam12 += gy[a] * ua + gx[a] * va;
                    }
                    const double eps33 = poissonFactor * (eps11 + eps22);

                    Eigen::Matrix3d Eloc = Eigen::Matrix3d::Zero();
                    Eloc(0, 0) = eps11;
                    Eloc(1, 1) = eps22;
                    Eloc(2, 2) = eps33;
                    Eloc(0, 1) = Eloc(1, 0) = 0.5 * gam12;

                    const Eigen::Matrix3d Eglob = Q * Eloc * Q.transpose();
                    elemEps(0, m) = Eglob(0, 0);
                    elemEps(1, m) = Eglob(1, 1);
                    elemEps(2, m) = Eglob(2, 2);
                    elemEps(3, m) = 2.0 * Eglob(0, 1);
                    elemEps(4, m) = 2.0 * Eglob(1, 2);
                    elemEps(5, m) = 2.0 * Eglob(0, 2);
                }

                const Eigen::MatrixXd elemSig = D * elemEps;
                const double charThick = std::sqrt(0.5 * doubleArea);
                const double w = (smoothing == FlexSmoothingScheme::ValenceWeighted)
                    ? 1.0
                    : std::max(1e-9, 0.5 * doubleArea * charThick / 3.0);

                for (int a = 0; a < 3; ++a)
                {
                    const int nid = verts[a];
                    if (!needsFill[static_cast<size_t>(nid)])
                        continue;
                    strainAccum6NxM.middleRows<6>(6 * nid).noalias() += w * elemEps;
                    stressAccum6NxM.middleRows<6>(6 * nid).noalias() += w * elemSig;
                    nodalWeights[static_cast<size_t>(nid)] += w;
                    nodalValence[static_cast<size_t>(nid)] += 1;
                }
            }
        }

        struct BasisCacheKey
        {
            const void* resultPtr = nullptr;
            int bodyId = -1;
            int nNodes = 0;
            int nModes = 0;
            const double* nodePtr = nullptr;
            const double* psiPtr = nullptr;

            bool operator<(const BasisCacheKey& o) const
            {
                return std::tie(resultPtr, bodyId, nNodes, nModes, nodePtr, psiPtr) <
                       std::tie(o.resultPtr, o.bodyId, o.nNodes, o.nModes, o.nodePtr, o.psiPtr);
            }
        };

        QMutex g_basisCacheMutex;
        std::map<BasisCacheKey, std::shared_ptr<const ModalStressBasis>> g_basisCache;
    } // namespace

    bool isStressOrStrainQuantity(FlexDynamicQuantity q)
    {
        return static_cast<int>(q) >= 10 && static_cast<int>(q) <= 26;
    }

    bool isStressQuantity(FlexDynamicQuantity q)
    {
        const int code = static_cast<int>(q);
        return code >= 10 && code < 20;
    }

    bool isStrainQuantity(FlexDynamicQuantity q)
    {
        return static_cast<int>(q) >= 20 && static_cast<int>(q) <= 26;
    }

    bool isSignedFlexQuantity(FlexDynamicQuantity q)
    {
        switch (q)
        {
        case FlexDynamicQuantity::DisplacementElastic:
        case FlexDynamicQuantity::DisplacementLocal:
        case FlexDynamicQuantity::DisplacementTotal:
        case FlexDynamicQuantity::VonMisesStress:
        case FlexDynamicQuantity::MaxShearStress:
        case FlexDynamicQuantity::EquivalentStrain:
        case FlexDynamicQuantity::CableBendUse:
        case FlexDynamicQuantity::CableCurvature:
        case FlexDynamicQuantity::CableBending:
        case FlexDynamicQuantity::CableNormalStrain:
        case FlexDynamicQuantity::CableNormalStress:
        case FlexDynamicQuantity::CableTorsion:
            return false;
        default:
            return true;
        }
    }

    QString flexQuantityUnit(FlexDynamicQuantity q)
    {
        if (q==FlexDynamicQuantity::CableBendUse) return QStringLiteral("%");
        if (q==FlexDynamicQuantity::CableCurvature) return QStringLiteral("1/mm");
        if (q==FlexDynamicQuantity::CableBending) return QStringLiteral("N·mm");
        if (q==FlexDynamicQuantity::CableNormalStrain) return QStringLiteral("%");
        if (q==FlexDynamicQuantity::CableNormalStress) return QStringLiteral("MPa");
        if (q==FlexDynamicQuantity::CableTorsion) return QStringLiteral("N·mm");
        const int code = static_cast<int>(q);
        if (code < 10)
            return QStringLiteral("mm");
        if (code < 20)
            return QStringLiteral("MPa");
        return QStringLiteral("-");
    }

    QString flexQuantityKey(FlexDynamicQuantity q)
    {
        switch (q)
        {
        case FlexDynamicQuantity::DisplacementElastic: return QStringLiteral("DisplacementElastic");
        case FlexDynamicQuantity::DisplacementLocal:   return QStringLiteral("DisplacementLocal");
        case FlexDynamicQuantity::DisplacementTotal:   return QStringLiteral("DisplacementTotal");
        case FlexDynamicQuantity::VonMisesStress:      return QStringLiteral("VonMisesStress");
        case FlexDynamicQuantity::MaxShearStress:      return QStringLiteral("MaxShearStress");
        case FlexDynamicQuantity::MaxPrincipalStress:  return QStringLiteral("MaxPrincipalStress");
        case FlexDynamicQuantity::MinPrincipalStress:  return QStringLiteral("MinPrincipalStress");
        case FlexDynamicQuantity::StressXX:            return QStringLiteral("StressXX");
        case FlexDynamicQuantity::StressYY:            return QStringLiteral("StressYY");
        case FlexDynamicQuantity::StressZZ:            return QStringLiteral("StressZZ");
        case FlexDynamicQuantity::StressXY:            return QStringLiteral("StressXY");
        case FlexDynamicQuantity::StressYZ:            return QStringLiteral("StressYZ");
        case FlexDynamicQuantity::StressXZ:            return QStringLiteral("StressXZ");
        case FlexDynamicQuantity::EquivalentStrain:    return QStringLiteral("EquivalentStrain");
        case FlexDynamicQuantity::StrainXX:            return QStringLiteral("StrainXX");
        case FlexDynamicQuantity::StrainYY:            return QStringLiteral("StrainYY");
        case FlexDynamicQuantity::StrainZZ:            return QStringLiteral("StrainZZ");
        case FlexDynamicQuantity::StrainXY:            return QStringLiteral("StrainXY");
        case FlexDynamicQuantity::StrainYZ:            return QStringLiteral("StrainYZ");
        case FlexDynamicQuantity::StrainXZ:            return QStringLiteral("StrainXZ");
        case FlexDynamicQuantity::CableBendUse: return QStringLiteral("CableBendUse");
        case FlexDynamicQuantity::CableCurvature: return QStringLiteral("CableCurvature");
        case FlexDynamicQuantity::CableBending: return QStringLiteral("CableBending");
        case FlexDynamicQuantity::CableNormalStrain: return QStringLiteral("CableNormalStrain");
        case FlexDynamicQuantity::CableNormalStress: return QStringLiteral("CableNormalStress");
        case FlexDynamicQuantity::CableTorsion: return QStringLiteral("CableTorsion");
        }
        return QStringLiteral("VonMisesStress");
    }

    FlexDynamicQuantity flexQuantityFromKey(const QString& key, bool* ok)
    {
        static const std::pair<const char*, FlexDynamicQuantity> kTable[] = {
            {"DisplacementElastic", FlexDynamicQuantity::DisplacementElastic},
            {"DisplacementLocal",   FlexDynamicQuantity::DisplacementLocal},
            {"DisplacementTotal",   FlexDynamicQuantity::DisplacementTotal},
            {"VonMisesStress",      FlexDynamicQuantity::VonMisesStress},
            {"MaxShearStress",      FlexDynamicQuantity::MaxShearStress},
            {"TrescaStress",        FlexDynamicQuantity::MaxShearStress},
            {"MaxPrincipalStress",  FlexDynamicQuantity::MaxPrincipalStress},
            {"MinPrincipalStress",  FlexDynamicQuantity::MinPrincipalStress},
            {"StressXX",            FlexDynamicQuantity::StressXX},
            {"StressYY",            FlexDynamicQuantity::StressYY},
            {"StressZZ",            FlexDynamicQuantity::StressZZ},
            {"StressXY",            FlexDynamicQuantity::StressXY},
            {"StressYZ",            FlexDynamicQuantity::StressYZ},
            {"StressXZ",            FlexDynamicQuantity::StressXZ},
            {"EquivalentStrain",    FlexDynamicQuantity::EquivalentStrain},
            {"StrainXX",            FlexDynamicQuantity::StrainXX},
            {"StrainYY",            FlexDynamicQuantity::StrainYY},
            {"StrainZZ",            FlexDynamicQuantity::StrainZZ},
            {"StrainXY",            FlexDynamicQuantity::StrainXY},
            {"StrainYZ",            FlexDynamicQuantity::StrainYZ},
            {"StrainXZ",            FlexDynamicQuantity::StrainXZ},
            {"CableBendUse", FlexDynamicQuantity::CableBendUse},
            {"CableCurvature", FlexDynamicQuantity::CableCurvature},
            {"CableBending", FlexDynamicQuantity::CableBending},
            {"CableNormalStrain", FlexDynamicQuantity::CableNormalStrain},
            {"CableNormalStress", FlexDynamicQuantity::CableNormalStress},
            {"CableTorsion", FlexDynamicQuantity::CableTorsion}
        };
        const QString trimmed = key.trimmed();
        for (const auto& item : kTable)
        {
            if (trimmed.compare(QLatin1String(item.first), Qt::CaseInsensitive) == 0)
            {
                if (ok)
                    *ok = true;
                return item.second;
            }
        }
        if (ok)
            *ok = false;
        return FlexDynamicQuantity::VonMisesStress;
    }

    QString flexQuantityDisplayName(FlexDynamicQuantity q)
    {
        switch (q)
        {
        case FlexDynamicQuantity::DisplacementElastic: return QStringLiteral("弹性变形");
        case FlexDynamicQuantity::DisplacementLocal:   return QStringLiteral("柔体局部变形");
        case FlexDynamicQuantity::DisplacementTotal:   return QStringLiteral("整体位移");
        case FlexDynamicQuantity::VonMisesStress:      return QStringLiteral("Von Mises 应力");
        case FlexDynamicQuantity::MaxShearStress:      return QStringLiteral("最大切应力 Tresca");
        case FlexDynamicQuantity::MaxPrincipalStress:  return QStringLiteral("最大主应力 σ1");
        case FlexDynamicQuantity::MinPrincipalStress:  return QStringLiteral("最小主应力 σ3");
        case FlexDynamicQuantity::StressXX:            return QStringLiteral("正应力 σxx");
        case FlexDynamicQuantity::StressYY:            return QStringLiteral("正应力 σyy");
        case FlexDynamicQuantity::StressZZ:            return QStringLiteral("正应力 σzz");
        case FlexDynamicQuantity::StressXY:            return QStringLiteral("切应力 τxy");
        case FlexDynamicQuantity::StressYZ:            return QStringLiteral("切应力 τyz");
        case FlexDynamicQuantity::StressXZ:            return QStringLiteral("切应力 τxz");
        case FlexDynamicQuantity::EquivalentStrain:    return QStringLiteral("等效合应变");
        case FlexDynamicQuantity::StrainXX:            return QStringLiteral("正应变 εxx");
        case FlexDynamicQuantity::StrainYY:            return QStringLiteral("正应变 εyy");
        case FlexDynamicQuantity::StrainZZ:            return QStringLiteral("正应变 εzz");
        case FlexDynamicQuantity::StrainXY:            return QStringLiteral("切应变 γxy");
        case FlexDynamicQuantity::StrainYZ:            return QStringLiteral("切应变 γyz");
        case FlexDynamicQuantity::StrainXZ:            return QStringLiteral("切应变 γxz");
        case FlexDynamicQuantity::CableBendUse: return QStringLiteral("弯曲利用率");
        case FlexDynamicQuantity::CableCurvature: return QStringLiteral("曲率");
        case FlexDynamicQuantity::CableBending: return QStringLiteral("弯矩");
        case FlexDynamicQuantity::CableNormalStrain: return QStringLiteral("|正应变|");
        case FlexDynamicQuantity::CableNormalStress: return QStringLiteral("|正应力|");
        case FlexDynamicQuantity::CableTorsion: return QStringLiteral("扭矩");
        }
        return QStringLiteral("Von Mises 应力");
    }

    QString flexQuantityComboLabel(FlexDynamicQuantity q)
    {
        switch (q)
        {
        case FlexDynamicQuantity::DisplacementElastic: return QStringLiteral("变形参照: 弹性变形 (mm)");
        case FlexDynamicQuantity::DisplacementLocal:   return QStringLiteral("变形参照: 柔体局部变形 (mm)");
        case FlexDynamicQuantity::DisplacementTotal:   return QStringLiteral("变形参照: 整体位移 (mm)");
        default:
            break;
        }
        const QString u = flexQuantityUnit(q);
        if (u == QLatin1String("-"))
            return QStringLiteral("%1 (-)").arg(flexQuantityDisplayName(q));
        return QStringLiteral("%1 (%2)").arg(flexQuantityDisplayName(q), u);
    }

    QString flexQuantityLegendHeader(FlexDynamicQuantity q, bool normalizedPct)
    {
        if (normalizedPct)
            return QStringLiteral("%1 %").arg(flexQuantityDisplayName(q));
        const QString u = flexQuantityUnit(q);
        if (u == QLatin1String("-"))
            return flexQuantityDisplayName(q);
        return QStringLiteral("%1 %2").arg(flexQuantityDisplayName(q), u);
    }

    const std::vector<FlexDynamicQuantity>& allStressAndStrainQuantities()
    {
        static const std::vector<FlexDynamicQuantity> kList = {
            FlexDynamicQuantity::VonMisesStress,
            FlexDynamicQuantity::MaxShearStress,
            FlexDynamicQuantity::MaxPrincipalStress,
            FlexDynamicQuantity::MinPrincipalStress,
            FlexDynamicQuantity::StressXX,
            FlexDynamicQuantity::StressYY,
            FlexDynamicQuantity::StressZZ,
            FlexDynamicQuantity::StressXY,
            FlexDynamicQuantity::StressYZ,
            FlexDynamicQuantity::StressXZ,
            FlexDynamicQuantity::EquivalentStrain,
            FlexDynamicQuantity::StrainXX,
            FlexDynamicQuantity::StrainYY,
            FlexDynamicQuantity::StrainZZ,
            FlexDynamicQuantity::StrainXY,
            FlexDynamicQuantity::StrainYZ,
            FlexDynamicQuantity::StrainXZ
        };
        return kList;
    }

    std::vector<std::array<int, 4>> reconstructTetrahedraForMnf(
        const QVector<QVector3D>& restNodesMm,
        const std::vector<int>& surfaceTriangles,
        const std::vector<bool>& excludedMasterMask)
    {
        std::vector<std::array<int, 4>> result;
        const int nNodes = restNodesMm.size();
        if (nNodes < 4)
            return result;

        // 统计外表面边长分布，用于抑制跨耳片缺口与跨销孔的长弦假四面体
        double maxSurfEdge = 0.0;
        double sumSurfEdge = 0.0;
        int cntSurfEdge = 0;
        std::vector<bool> onSurface(static_cast<size_t>(nNodes), false);
        const int nTris = static_cast<int>(surfaceTriangles.size() / 3);
        for (int t = 0; t < nTris; ++t)
        {
            const int v[3] = {
                surfaceTriangles[3 * static_cast<size_t>(t)],
                surfaceTriangles[3 * static_cast<size_t>(t) + 1],
                surfaceTriangles[3 * static_cast<size_t>(t) + 2]
            };
            if (v[0] < 0 || v[1] < 0 || v[2] < 0 || v[0] >= nNodes || v[1] >= nNodes || v[2] >= nNodes)
                continue;
            onSurface[static_cast<size_t>(v[0])] = true;
            onSurface[static_cast<size_t>(v[1])] = true;
            onSurface[static_cast<size_t>(v[2])] = true;
            for (int e = 0; e < 3; ++e)
            {
                const double d = (restNodesMm[v[e]] - restNodesMm[v[(e + 1) % 3]]).length();
                if (std::isfinite(d) && d > 1e-9)
                {
                    maxSurfEdge = std::max(maxSurfEdge, d);
                    sumSurfEdge += d;
                    ++cntSurfEdge;
                }
            }
        }
        const double avgSurfEdge = (cntSurfEdge > 0) ? (sumSurfEdge / cntSurfEdge) : 0.0;

        // 收集有效实体网格节点（排除 RBE2 蜘蛛中心主节点与重复点）
        Eigen::Vector3d bMin(1e300, 1e300, 1e300), bMax(-1e300, -1e300, -1e300);
        std::vector<int> validOriginalIdx;
        validOriginalIdx.reserve(static_cast<size_t>(nNodes));
        for (int i = 0; i < nNodes; ++i)
        {
            if (i < static_cast<int>(excludedMasterMask.size()) && excludedMasterMask[static_cast<size_t>(i)] && !onSurface[static_cast<size_t>(i)])
                continue;
            const Eigen::Vector3d p(restNodesMm[i].x(), restNodesMm[i].y(), restNodesMm[i].z());
            if (!p.allFinite())
                continue;
            bMin = bMin.cwiseMin(p);
            bMax = bMax.cwiseMax(p);
            validOriginalIdx.push_back(i);
        }
        if (validOriginalIdx.size() < 4)
            return result;

        const Eigen::Vector3d center = 0.5 * (bMin + bMax);
        const Eigen::Vector3d span = bMax - bMin;
        const double scale = std::max(1e-6, 0.5 * span.maxCoeff());

        // 若节点规模超大（>3800），采用高速局部近邻非共面四面体构造以免 O(N^2) 开销
        if (validOriginalIdx.size() > 3800)
        {
            const int nValid = static_cast<int>(validOriginalIdx.size());
            result.reserve(static_cast<size_t>(nValid) * 2);
            for (int ii = 0; ii < nValid; ++ii)
            {
                const int i0 = validOriginalIdx[static_cast<size_t>(ii)];
                const Eigen::Vector3d p0(restNodesMm[i0].x(), restNodesMm[i0].y(), restNodesMm[i0].z());
                std::array<std::pair<double, int>, 8> nearest;
                nearest.fill({std::numeric_limits<double>::infinity(), -1});
                for (int jj = 0; jj < nValid; ++jj)
                {
                    if (ii == jj)
                        continue;
                    const int j0 = validOriginalIdx[static_cast<size_t>(jj)];
                    const Eigen::Vector3d pj(restNodesMm[j0].x(), restNodesMm[j0].y(), restNodesMm[j0].z());
                    const double d2 = (pj - p0).squaredNorm();
                    if (d2 < nearest.back().first)
                    {
                        nearest.back() = {d2, j0};
                        std::sort(nearest.begin(), nearest.end());
                    }
                }
                for (int a = 0; a < 6 && nearest[a].second >= 0; ++a)
                {
                    const int i1 = nearest[a].second;
                    const Eigen::Vector3d e1(restNodesMm[i1].x() - p0.x(), restNodesMm[i1].y() - p0.y(), restNodesMm[i1].z() - p0.z());
                    for (int b = a + 1; b < 7 && nearest[b].second >= 0; ++b)
                    {
                        const int i2 = nearest[b].second;
                        const Eigen::Vector3d e2(restNodesMm[i2].x() - p0.x(), restNodesMm[i2].y() - p0.y(), restNodesMm[i2].z() - p0.z());
                        for (int c = b + 1; c < 8 && nearest[c].second >= 0; ++c)
                        {
                            const int i3 = nearest[c].second;
                            const Eigen::Vector3d e3(restNodesMm[i3].x() - p0.x(), restNodesMm[i3].y() - p0.y(), restNodesMm[i3].z() - p0.z());
                            const double vol6 = e1.dot(e2.cross(e3));
                            const double lMax = std::max({e1.norm(), e2.norm(), e3.norm()});
                            if (std::abs(vol6) > 1e-2 * lMax * lMax * lMax)
                            {
                                if (vol6 > 0.0)
                                    result.push_back({i0, i1, i2, i3});
                                else
                                    result.push_back({i0, i2, i1, i3});
                                break;
                            }
                        }
                        if (!result.empty() && result.back()[0] == i0)
                            break;
                    }
                    if (!result.empty() && result.back()[0] == i0)
                        break;
                }
            }
            return result;
        }

        // Bowyer-Watson 三维 Delaunay 剖分 + 广义立体角绕数实体内外部过滤
        std::vector<Eigen::Vector3d> pts;
        std::vector<int> ptToOrig;
        pts.reserve(validOriginalIdx.size() + 4);
        ptToOrig.reserve(validOriginalIdx.size());

        std::set<std::tuple<long long, long long, long long>> uniqGrid;
        for (int orig : validOriginalIdx)
        {
            const Eigen::Vector3d pNorm = (Eigen::Vector3d(restNodesMm[orig].x(), restNodesMm[orig].y(), restNodesMm[orig].z()) - center) / scale;
            const auto gk = std::make_tuple(
                std::llround(pNorm.x() * 1e7),
                std::llround(pNorm.y() * 1e7),
                std::llround(pNorm.z() * 1e7));
            if (!uniqGrid.insert(gk).second)
                continue;
            // 微量确定性坐标扰动消除严格共球退化，不影响返回后的真实节点坐标求导
            const double eps = 1e-10 * static_cast<double>((orig * 73856093u) & 1023u) / 1024.0;
            pts.push_back(pNorm + Eigen::Vector3d(eps, -0.7 * eps, 0.3 * eps));
            ptToOrig.push_back(orig);
        }

        const int nReal = static_cast<int>(pts.size());
        if (nReal < 4)
            return result;

        // 空间排序提升增量插入局部性
        std::vector<int> insertOrder(static_cast<size_t>(nReal));
        std::iota(insertOrder.begin(), insertOrder.end(), 0);
        std::sort(insertOrder.begin(), insertOrder.end(), [&](int a, int b) {
            if (std::abs(pts[a].x() - pts[b].x()) > 1e-6) return pts[a].x() < pts[b].x();
            if (std::abs(pts[a].y() - pts[b].y()) > 1e-6) return pts[a].y() < pts[b].y();
            return pts[a].z() < pts[b].z();
        });

        // 超级四面体顶点 [nReal .. nReal+3]
        pts.push_back(Eigen::Vector3d(-10.0, -10.0, -10.0));
        pts.push_back(Eigen::Vector3d( 18.0, -10.0, -10.0));
        pts.push_back(Eigen::Vector3d(-10.0,  18.0, -10.0));
        pts.push_back(Eigen::Vector3d(-10.0, -10.0,  18.0));

        struct DelaunayTet
        {
            std::array<int, 4> v;
            Eigen::Vector3d circumCenter;
            double circumRadiusSq = 0.0;
            bool alive = true;
        };

        auto makeDelaunayTet = [&](int a, int b, int c, int d, DelaunayTet& out) -> bool {
            const Eigen::Vector3d& pa = pts[static_cast<size_t>(a)];
            Eigen::Vector3d u = pts[static_cast<size_t>(b)] - pa;
            Eigen::Vector3d v = pts[static_cast<size_t>(c)] - pa;
            Eigen::Vector3d w = pts[static_cast<size_t>(d)] - pa;
            double det = u.dot(v.cross(w));
            if (det < 0.0)
            {
                std::swap(b, c);
                std::swap(u, v);
                det = -det;
            }
            if (det <= 1e-16)
                return false;

            Eigen::Matrix3d M;
            M.row(0) = u.transpose();
            M.row(1) = v.transpose();
            M.row(2) = w.transpose();
            const Eigen::Vector3d rhs(0.5 * u.squaredNorm(), 0.5 * v.squaredNorm(), 0.5 * w.squaredNorm());
            const Eigen::Vector3d delta = M.lu().solve(rhs);
            if (!delta.allFinite())
                return false;

            out.v = {a, b, c, d};
            out.circumCenter = pa + delta;
            out.circumRadiusSq = delta.squaredNorm();
            out.alive = true;
            return true;
        };

        std::vector<DelaunayTet> tets;
        tets.reserve(static_cast<size_t>(nReal) * 7);
        {
            DelaunayTet superTet;
            if (!makeDelaunayTet(nReal, nReal + 1, nReal + 2, nReal + 3, superTet))
                return result;
            tets.push_back(superTet);
        }

        struct DirectedFace
        {
            std::array<int, 3> sortedKey;
            std::array<int, 3> oriented;
            int ownerBadIdx = -1;
        };

        for (int pid : insertOrder)
        {
            const Eigen::Vector3d& p = pts[static_cast<size_t>(pid)];
            std::vector<int> badIndices;
            for (int ti = 0; ti < static_cast<int>(tets.size()); ++ti)
            {
                const auto& tet = tets[static_cast<size_t>(ti)];
                if (!tet.alive)
                    continue;
                const double d2 = (p - tet.circumCenter).squaredNorm();
                if (d2 < tet.circumRadiusSq * (1.0 - 1e-11))
                    badIndices.push_back(ti);
            }
            if (badIndices.empty())
                continue;

            auto extractBoundaryFaces = [&](const std::vector<int>& badSet) {
                std::vector<DirectedFace> allFaces;
                allFaces.reserve(badSet.size() * 4);
                static constexpr int kFaceVerts[4][3] = {
                    {0, 2, 1}, {0, 1, 3}, {1, 2, 3}, {2, 0, 3}
                }; // 外法向绕序（使得 (oriented, pid) 指向腔体中心具有正体积）
                for (int bi = 0; bi < static_cast<int>(badSet.size()); ++bi)
                {
                    const auto& tv = tets[static_cast<size_t>(badSet[static_cast<size_t>(bi)])].v;
                    for (int f = 0; f < 4; ++f)
                    {
                        std::array<int, 3> ori = {tv[kFaceVerts[f][0]], tv[kFaceVerts[f][1]], tv[kFaceVerts[f][2]]};
                        std::array<int, 3> key = ori;
                        std::sort(key.begin(), key.end());
                        allFaces.push_back({key, ori, bi});
                    }
                }
                std::sort(allFaces.begin(), allFaces.end(), [](const DirectedFace& x, const DirectedFace& y) {
                    return x.sortedKey < y.sortedKey;
                });

                std::vector<DirectedFace> bnd;
                bnd.reserve(allFaces.size() / 2 + 4);
                for (size_t i = 0; i < allFaces.size(); )
                {
                    size_t j = i + 1;
                    while (j < allFaces.size() && allFaces[j].sortedKey == allFaces[i].sortedKey)
                        ++j;
                    if (j - i == 1)
                        bnd.push_back(allFaces[i]);
                    i = j;
                }
                return bnd;
            };

            // 星形空腔守卫：确保每个边界面与新顶点均形成严格正体积四面体
            std::vector<DirectedFace> boundary = extractBoundaryFaces(badIndices);
            for (int iter = 0; iter < 8 && badIndices.size() > 1; ++iter)
            {
                int offendingBadIdx = -1;
                for (const auto& bf : boundary)
                {
                    const Eigen::Vector3d& fa = pts[static_cast<size_t>(bf.oriented[0])];
                    const Eigen::Vector3d& fb = pts[static_cast<size_t>(bf.oriented[1])];
                    const Eigen::Vector3d& fc = pts[static_cast<size_t>(bf.oriented[2])];
                    const double det = (fb - fa).dot((fc - fa).cross(p - fa));
                    if (det <= 1e-15)
                    {
                        offendingBadIdx = bf.ownerBadIdx;
                        break;
                    }
                }
                if (offendingBadIdx < 0)
                    break;
                badIndices.erase(badIndices.begin() + offendingBadIdx);
                boundary = extractBoundaryFaces(badIndices);
            }

            std::vector<DelaunayTet> replacements;
            replacements.reserve(boundary.size());
            bool allValid = !boundary.empty();
            for (const auto& bf : boundary)
            {
                DelaunayTet nt;
                if (!makeDelaunayTet(bf.oriented[0], bf.oriented[1], bf.oriented[2], pid, nt))
                {
                    allValid = false;
                    break;
                }
                replacements.push_back(nt);
            }
            if (!allValid)
                continue;

            for (int ti : badIndices)
                tets[static_cast<size_t>(ti)].alive = false;

            size_t reuseCursor = 0;
            for (const auto& rep : replacements)
            {
                if (reuseCursor < badIndices.size())
                    tets[static_cast<size_t>(badIndices[reuseCursor++])] = rep;
                else
                    tets.push_back(rep);
            }
        }

        const double maxAllowedEdge = (maxSurfEdge > 0.0)
            ? std::max(3.8 * maxSurfEdge, 6.5 * avgSurfEdge)
            : std::numeric_limits<double>::infinity();
        const bool hasClosedSurface = (nTris >= 4);

        for (const auto& tet : tets)
        {
            if (!tet.alive)
                continue;
            if (tet.v[0] >= nReal || tet.v[1] >= nReal || tet.v[2] >= nReal || tet.v[3] >= nReal)
                continue;

            const int o0 = ptToOrig[static_cast<size_t>(tet.v[0])];
            const int o1 = ptToOrig[static_cast<size_t>(tet.v[1])];
            const int o2 = ptToOrig[static_cast<size_t>(tet.v[2])];
            const int o3 = ptToOrig[static_cast<size_t>(tet.v[3])];

            const Eigen::Vector3d p0(restNodesMm[o0].x(), restNodesMm[o0].y(), restNodesMm[o0].z());
            const Eigen::Vector3d p1(restNodesMm[o1].x(), restNodesMm[o1].y(), restNodesMm[o1].z());
            const Eigen::Vector3d p2(restNodesMm[o2].x(), restNodesMm[o2].y(), restNodesMm[o2].z());
            const Eigen::Vector3d p3(restNodesMm[o3].x(), restNodesMm[o3].y(), restNodesMm[o3].z());

            const double e01 = (p1 - p0).norm(), e02 = (p2 - p0).norm(), e03 = (p3 - p0).norm();
            const double e12 = (p2 - p1).norm(), e13 = (p3 - p1).norm(), e23 = (p3 - p2).norm();
            const double longestEdge = std::max({e01, e02, e03, e12, e13, e23});
            if (longestEdge <= 1e-9 || longestEdge > maxAllowedEdge)
                continue;

            const double vol = std::abs((p1 - p0).dot((p2 - p0).cross(p3 - p0))) / 6.0;
            // 过滤零体积压扁薄片单元
            if (vol <= 2e-4 * longestEdge * longestEdge * longestEdge)
                continue;

            if (hasClosedSurface)
            {
                const Eigen::Vector3d centroid = 0.25 * (p0 + p1 + p2 + p3);
                const double wNum = std::abs(generalizedWindingNumber(centroid, restNodesMm, surfaceTriangles));
                if (wNum < 0.38)
                    continue;
            }

            result.push_back({o0, o1, o2, o3});
        }

        return result;
    }

    ResolvedFlexSolidInput resolveFlexSolidInput(
        const MechMotionData::mMotionFlexBodyData& flexBody,
        ModelData::mModelData* modelData,
        const MotionModelRecord* record,
        int scenarioId)
    {
        ResolvedFlexSolidInput resolved;
        const int nNodes = flexBody.m_nodeX0.size() / 3;
        if (nNodes <= 0)
            return resolved;

        QVector<QVector3D> restNodes(nNodes);
        for (int i = 0; i < nNodes; ++i)
        {
            restNodes[i] = QVector3D(
                static_cast<float>(flexBody.m_nodeX0[3 * i]),
                static_cast<float>(flexBody.m_nodeX0[3 * i + 1]),
                static_cast<float>(flexBody.m_nodeX0[3 * i + 2]));
        }

        resolved.surfaceTriangles.assign(flexBody.m_surfaceTris.cbegin(), flexBody.m_surfaceTris.cend());

        const MotionModelRecord* rec = record;
        if (!rec && modelData)
            rec = MotionModelStore::instance().findRecord(modelData->getModelDataID());

        // 1) 从 solvedResults 获取外部节点号与模态频率（若可用）
        if (rec)
        {
            auto checkSolvedResult = [&](const MotionOcc::RigidResult& rr) {
                for (const auto& rf : rr.flexBodies)
                {
                    if (rf.bodyId == flexBody.m_bodyId &&
                        static_cast<int>(rf.referenceNodes.size()) == flexBody.m_nodeX0.size())
                    {
                        resolved.sourceNodeIds = rf.sourceNodeIds;
                        resolved.frequenciesHz = rf.modalBasis.frequenciesHz;
                        if (rf.densityKgMm3 > 0.0 && std::isfinite(rf.densityKgMm3))
                            resolved.densityKgMm3 = rf.densityKgMm3;
                        return true;
                    }
                }
                return false;
            };

            if (scenarioId >= 0)
            {
                const auto it = rec->solvedResults.find(scenarioId);
                if (it != rec->solvedResults.end() && it->second)
                    checkSolvedResult(*it->second);
            }
            if (resolved.frequenciesHz.empty())
            {
                for (const auto& kv : rec->solvedResults)
                {
                    if (kv.second && checkSolvedResult(*kv.second))
                        break;
                }
            }
        }

        // 识别 MNF 附加绑定主节点（位于孔心且不属于外表面三角网的 RBE2 主节点）
        resolved.excludedMasterMask.assign(static_cast<size_t>(nNodes), false);
        if (flexBody.m_nInterfaces == 0 && flexBody.m_interfacePose0.size() >= 14)
        {
            std::vector<bool> onSurf(static_cast<size_t>(nNodes), false);
            for (int v : resolved.surfaceTriangles)
                if (v >= 0 && v < nNodes)
                    onSurf[static_cast<size_t>(v)] = true;

            const int boundCount = (flexBody.m_interfacePose0.size() / 7) - 1;
            for (int k = 1; k <= boundCount; ++k)
            {
                const QVector3D pinPos(
                    static_cast<float>(flexBody.m_interfacePose0[7 * k]),
                    static_cast<float>(flexBody.m_interfacePose0[7 * k + 1]),
                    static_cast<float>(flexBody.m_interfacePose0[7 * k + 2]));
                int bestIdx = -1;
                float bestD2 = 1e-2f; // <= 0.1 mm
                for (int i = 0; i < nNodes; ++i)
                {
                    if (onSurf[static_cast<size_t>(i)])
                        continue;
                    const float d2 = (restNodes[i] - pinPos).lengthSquared();
                    if (d2 < bestD2)
                    {
                        bestD2 = d2;
                        bestIdx = i;
                    }
                }
                if (bestIdx >= 0)
                    resolved.excludedMasterMask[static_cast<size_t>(bestIdx)] = true;
            }
        }

        // 2) 解析材料参数 (E [MPa], nu, rho)
        bool foundMaterial = false;
        auto applyJsonMaterial = [&](const QJsonObject& matObj) {
            if (matObj.isEmpty())
                return false;
            const double E = matObj.value(QStringLiteral("youngModulus")).toDouble(NAN);
            const double nu = matObj.value(QStringLiteral("poissonRatio")).toDouble(NAN);
            const double rho = matObj.value(QStringLiteral("density")).toDouble(resolved.densityKgMm3);
            if (std::isfinite(E) && E > 0.0 && std::isfinite(nu) && nu > -0.99 && nu < 0.499)
            {
                resolved.youngsModulusMPa = E;
                resolved.poissonRatio = nu;
                if (std::isfinite(rho) && rho > 0.0)
                    resolved.densityKgMm3 = rho;
                return true;
            }
            return false;
        };

        // 2a) 先查 solvedInputs[scenarioId]->geometry->flexBodies（其中 youngModulus 单位为 kPa = MPa*1000）
        if (rec)
        {
            auto checkSolvedInput = [&](const MotionOcc::NativeMotionInput& in) {
                if (!in.geometry)
                    return false;
                for (const auto& gf : in.geometry->flexBodies)
                {
                    if (gf.bodyId != flexBody.m_bodyId)
                        continue;
                    const double eMPa = gf.youngModulus / 1000.0;
                    if (std::isfinite(eMPa) && eMPa > 0.0 && std::isfinite(gf.poissonRatio)
                        && gf.poissonRatio > -0.99 && gf.poissonRatio < 0.499)
                    {
                        resolved.youngsModulusMPa = eMPa;
                        resolved.poissonRatio = gf.poissonRatio;
                        if (gf.density > 0.0 && std::isfinite(gf.density))
                            resolved.densityKgMm3 = gf.density;
                        foundMaterial = true;
                    }
                    if (resolved.tetrahedra.empty() && !gf.nodes.empty() && !gf.tetrahedra.empty())
                        remapTetrahedraByCoordinates(gf.nodes, gf.tetrahedra, restNodes, resolved.tetrahedra);
                    return true;
                }
                return false;
            };

            if (scenarioId >= 0)
            {
                const auto it = rec->solvedInputs.find(scenarioId);
                if (it != rec->solvedInputs.end() && it->second)
                    checkSolvedInput(*it->second);
            }
            if (!foundMaterial || resolved.tetrahedra.empty())
            {
                for (const auto& kv : rec->solvedInputs)
                {
                    if (kv.second && checkSolvedInput(*kv.second))
                        break;
                }
            }
        }

        // 2b) 查 extDoc 中 autoFlexBodies / importedMnfBodies / materials 及模型材料管理器
        if (rec && (!foundMaterial || resolved.tetrahedra.empty()))
        {
            for (const char* col : {"autoFlexBodies", "importedMnfBodies"})
            {
                for (const auto& v : rec->extDoc.collection(QLatin1String(col)))
                {
                    const QJsonObject def = v.toObject();
                    if (!def.value(QStringLiteral("enabled")).toBool(true) ||
                        def.value(QStringLiteral("targetBodyId")).toInt(-1) != flexBody.m_bodyId)
                    {
                        continue;
                    }
                    if (!foundMaterial)
                    {
                        if (applyJsonMaterial(def.value(QStringLiteral("material")).toObject()))
                            foundMaterial = true;
                        else
                        {
                            const int matId = def.value(QStringLiteral("materialId")).toInt(-1);
                            if (matId >= 0 && applyJsonMaterial(rec->extDoc.entity(QStringLiteral("materials"), matId)))
                                foundMaterial = true;
                            else if (matId >= 0 && modelData)
                            {
                                if (auto mat = modelData->getManager<MaterialData::mMaterialManager>(MxFunctions::Physical_Material).getMaterialData(matId))
                                {
                                    if (applyJsonMaterial(writeBaseMaterial(*mat)))
                                        foundMaterial = true;
                                }
                            }
                        }
                    }

                    if (resolved.tetrahedra.empty())
                    {
                        const QJsonObject meshObj = def.value(QStringLiteral("mesh")).toObject();
                        const QJsonArray nodesArr = meshObj.value(QStringLiteral("nodes")).toArray();
                        const QJsonArray tetsArr = meshObj.value(QStringLiteral("tetrahedra")).toArray();
                        if (!nodesArr.isEmpty() && !tetsArr.isEmpty())
                        {
                            std::vector<double> srcNodes;
                            srcNodes.reserve(static_cast<size_t>(nodesArr.size()) * 3);
                            for (const auto& nv : nodesArr)
                            {
                                const QJsonArray a = nv.toArray();
                                if (a.size() == 3)
                                {
                                    srcNodes.push_back(a[0].toDouble());
                                    srcNodes.push_back(a[1].toDouble());
                                    srcNodes.push_back(a[2].toDouble());
                                }
                            }
                            std::vector<int> srcTets;
                            srcTets.reserve(static_cast<size_t>(tetsArr.size()) * 4);
                            for (const auto& tv : tetsArr)
                            {
                                const QJsonArray a = tv.toArray();
                                if (a.size() == 4)
                                {
                                    for (int k = 0; k < 4; ++k)
                                        srcTets.push_back(a[k].toInt(-1));
                                }
                            }
                            remapTetrahedraByCoordinates(srcNodes, srcTets, restNodes, resolved.tetrahedra);
                        }
                    }
                }
            }
        }

        // 3) 解析四面体拓扑优先级：
        //    (A) flexBody.m_tetIds 直接提供 ->
        //    (B) solvedInputs / extDoc 内置体网格坐标配准（已在上方尝试） ->
        //    (C) 模型 mMeshData 已剖分体网格配准 ->
        //    (D) 外部 MNF 无体网格时基于三维节点与表面三角网重建 D3T4
        if (!flexBody.m_tetIds.isEmpty() && flexBody.m_tetIds.size() % 4 == 0)
        {
            resolved.tetrahedra.clear();
            const int nT = flexBody.m_tetIds.size() / 4;
            resolved.tetrahedra.reserve(static_cast<size_t>(nT));
            for (int t = 0; t < nT; ++t)
            {
                const int a = flexBody.m_tetIds[4 * t];
                const int b = flexBody.m_tetIds[4 * t + 1];
                const int c = flexBody.m_tetIds[4 * t + 2];
                const int d = flexBody.m_tetIds[4 * t + 3];
                if (a >= 0 && b >= 0 && c >= 0 && d >= 0 && a < nNodes && b < nNodes && c < nNodes && d < nNodes)
                    resolved.tetrahedra.push_back({a, b, c, d});
            }
        }

        if (resolved.tetrahedra.empty() && modelData && rec)
        {
            std::set<int> partIds;
            const auto bindVec = rec->extDoc.bodyPartBindings.value(flexBody.m_bodyId);
            for (int pid : bindVec)
                partIds.insert(pid);
            if (!partIds.empty())
            {
                std::vector<double> coords;
                std::vector<int> tets;
                std::map<int, int> globalToLocal;
                if (mMotionFlexBridge::collectExistingPartTetraMesh(modelData, partIds, coords, tets, globalToLocal))
                    remapTetrahedraByCoordinates(coords, tets, restNodes, resolved.tetrahedra);
            }
        }

        if (resolved.tetrahedra.empty())
        {
            resolved.tetrahedra = reconstructTetrahedraForMnf(
                restNodes, resolved.surfaceTriangles, resolved.excludedMasterMask);
            resolved.synthesizedTetrahedra = true;
        }

        return resolved;
    }

    bool ModalStressBasis::buildFromTetraMesh(
        const QVector<QVector3D>& restNodesMm,
        const std::vector<std::array<int, 4>>& tets,
        double youngsModulusMPa,
        double poissonRatio,
        const Eigen::MatrixXd& modeShapes3NxK,
        FlexSmoothingScheme smoothing,
        const std::vector<int>& surfaceTriangles,
        const std::vector<double>& frequenciesHz,
        const std::vector<bool>& excludedMasterMask)
    {
        m_ready = false;
        const int nNodes = restNodesMm.size();
        const int nModes = static_cast<int>(modeShapes3NxK.cols());
        if (nNodes < 3 || nModes <= 0 || modeShapes3NxK.rows() != 3 * nNodes)
            return false;
        if (tets.empty() && surfaceTriangles.size() < 3)
            return false;
        if (!std::isfinite(youngsModulusMPa) || !(youngsModulusMPa > 0.0) ||
            !std::isfinite(poissonRatio) || poissonRatio <= -0.99 || poissonRatio >= 0.499)
        {
            return false;
        }

        m_numNodes = nNodes;
        m_numModes = nModes;
        m_numElements = 0;
        m_youngsModulusMPa = youngsModulusMPa;
        m_poissonRatio = poissonRatio;
        m_smoothing = smoothing;
        m_restNodesMm = restNodesMm;
        m_frequenciesHz = frequenciesHz;
        m_excludedMasterMask = excludedMasterMask;
        if (static_cast<int>(m_excludedMasterMask.size()) < nNodes)
            m_excludedMasterMask.resize(static_cast<size_t>(nNodes), false);

        const Eigen::Matrix<double, 6, 6> D = buildIsotropicConstitutiveD(youngsModulusMPa, poissonRatio);

        m_strainBasis6NxM = Eigen::MatrixXd::Zero(6 * nNodes, nModes);
        m_stressBasis6NxM = Eigen::MatrixXd::Zero(6 * nNodes, nModes);
        m_nodalVolumes.assign(static_cast<size_t>(nNodes), 0.0);
        m_nodalValence.assign(static_cast<size_t>(nNodes), 0);
        std::vector<double> nodalWeights(static_cast<size_t>(nNodes), 0.0);

        Eigen::Matrix<double, 12, Eigen::Dynamic> phiElem(12, nModes);
        for (const auto& tet : tets)
        {
            if (tet[0] < 0 || tet[1] < 0 || tet[2] < 0 || tet[3] < 0 ||
                tet[0] >= nNodes || tet[1] >= nNodes || tet[2] >= nNodes || tet[3] >= nNodes)
            {
                continue;
            }

            const Eigen::Vector3d p0(restNodesMm[tet[0]].x(), restNodesMm[tet[0]].y(), restNodesMm[tet[0]].z());
            const Eigen::Vector3d p1(restNodesMm[tet[1]].x(), restNodesMm[tet[1]].y(), restNodesMm[tet[1]].z());
            const Eigen::Vector3d p2(restNodesMm[tet[2]].x(), restNodesMm[tet[2]].y(), restNodesMm[tet[2]].z());
            const Eigen::Vector3d p3(restNodesMm[tet[3]].x(), restNodesMm[tet[3]].y(), restNodesMm[tet[3]].z());

            Eigen::Matrix3d J;
            J.col(0) = p1 - p0;
            J.col(1) = p2 - p0;
            J.col(2) = p3 - p0;
            const double detJ = J.determinant();
            const double vol = std::abs(detJ) / 6.0;
            if (!std::isfinite(vol) || vol <= 1e-12)
                continue;

            const Eigen::Matrix3d invJT = J.inverse().transpose();
            if (!invJT.allFinite())
                continue;

            Eigen::Vector3d gradN[4];
            gradN[1] = invJT.col(0);
            gradN[2] = invJT.col(1);
            gradN[3] = invJT.col(2);
            gradN[0] = -(gradN[1] + gradN[2] + gradN[3]);

            Eigen::Matrix<double, 6, 12> B = Eigen::Matrix<double, 6, 12>::Zero();
            for (int a = 0; a < 4; ++a)
            {
                const int col = 3 * a;
                const double gx = gradN[a].x();
                const double gy = gradN[a].y();
                const double gz = gradN[a].z();
                B(0, col + 0) = gx;
                B(1, col + 1) = gy;
                B(2, col + 2) = gz;
                B(3, col + 0) = gy; B(3, col + 1) = gx;
                B(4, col + 1) = gz; B(4, col + 2) = gy;
                B(5, col + 0) = gz; B(5, col + 2) = gx;
            }

            // 单元中心刚体平移扣除：由于 sum(gradN) = 0 代数恒等，扣除单元平均模态位移可消除大坐标截断误差
            for (int m = 0; m < nModes; ++m)
            {
                const Eigen::Vector3d u0 = modeShapes3NxK.block<3, 1>(3 * tet[0], m);
                const Eigen::Vector3d u1 = modeShapes3NxK.block<3, 1>(3 * tet[1], m);
                const Eigen::Vector3d u2 = modeShapes3NxK.block<3, 1>(3 * tet[2], m);
                const Eigen::Vector3d u3 = modeShapes3NxK.block<3, 1>(3 * tet[3], m);
                const Eigen::Vector3d uMean = 0.25 * (u0 + u1 + u2 + u3);
                phiElem.block<3, 1>(0, m) = u0 - uMean;
                phiElem.block<3, 1>(3, m) = u1 - uMean;
                phiElem.block<3, 1>(6, m) = u2 - uMean;
                phiElem.block<3, 1>(9, m) = u3 - uMean;
            }

            const Eigen::MatrixXd elemEps = B * phiElem; // 6 x M
            const Eigen::MatrixXd elemSig = D * elemEps; // 6 x M
            const double w = (smoothing == FlexSmoothingScheme::ValenceWeighted) ? 1.0 : vol;

            for (int a = 0; a < 4; ++a)
            {
                const int nid = tet[a];
                m_strainBasis6NxM.middleRows<6>(6 * nid).noalias() += w * elemEps;
                m_stressBasis6NxM.middleRows<6>(6 * nid).noalias() += w * elemSig;
                nodalWeights[static_cast<size_t>(nid)] += w;
                m_nodalVolumes[static_cast<size_t>(nid)] += vol * 0.25;
                m_nodalValence[static_cast<size_t>(nid)] += 1;
            }
            ++m_numElements;
        }

        // 外表面完整性保障：对任何未被四面体覆盖的外表面节点用三维平面应力 CST 补齐
        if (!surfaceTriangles.empty())
        {
            accumulateUncoveredSurfaceCst(
                restNodesMm,
                surfaceTriangles,
                poissonRatio,
                D,
                modeShapes3NxK,
                smoothing,
                m_strainBasis6NxM,
                m_stressBasis6NxM,
                nodalWeights,
                m_nodalValence);
        }

        int validNodes = 0;
        for (int i = 0; i < nNodes; ++i)
        {
            const double w = nodalWeights[static_cast<size_t>(i)];
            if (w > 1e-12)
            {
                m_strainBasis6NxM.middleRows<6>(6 * i) /= w;
                m_stressBasis6NxM.middleRows<6>(6 * i) /= w;
                if (m_nodalVolumes[static_cast<size_t>(i)] <= 0.0)
                    m_nodalVolumes[static_cast<size_t>(i)] = w;
                ++validNodes;
            }
            else
            {
                m_excludedMasterMask[static_cast<size_t>(i)] = true;
            }
        }

        if (validNodes <= 0)
            return false;

        // 若正交弹性模态基中残留近零频刚体模态（频率 < 1e-3 Hz 且远低于最高阶频率），清零其数值噪声应力列
        if (static_cast<int>(m_frequenciesHz.size()) == nModes)
        {
            double maxFreq = 0.0;
            for (double f : m_frequenciesHz)
                if (std::isfinite(f))
                    maxFreq = std::max(maxFreq, f);
            if (maxFreq > 1.0)
            {
                for (int m = 0; m < nModes; ++m)
                {
                    if (m_frequenciesHz[static_cast<size_t>(m)] >= 0.0 &&
                        m_frequenciesHz[static_cast<size_t>(m)] < 1e-3)
                    {
                        m_strainBasis6NxM.col(m).setZero();
                        m_stressBasis6NxM.col(m).setZero();
                    }
                }
            }
        }

        // 统计各节点单位 Frobenius 范数与单阶模态峰值应力 / 应变能范数
        m_unitNodeVmNorm.assign(static_cast<size_t>(nNodes), 0.0);
        m_modeUnitPeakVm.assign(static_cast<size_t>(nModes), 0.0);
        m_modeUnitEnergy.assign(static_cast<size_t>(nModes), 0.0);

        for (int i = 0; i < nNodes; ++i)
        {
            if (!isPhysicalMeshNode(i))
                continue;
            const auto sigBlock = m_stressBasis6NxM.middleRows<6>(6 * i);
            const auto epsBlock = m_strainBasis6NxM.middleRows<6>(6 * i);
            m_unitNodeVmNorm[static_cast<size_t>(i)] = std::sqrt(3.0) * sigBlock.norm();
            const double vNode = std::max(1e-9, m_nodalVolumes[static_cast<size_t>(i)]);
            for (int m = 0; m < nModes; ++m)
            {
                const Eigen::Matrix<double, 6, 1> sigCol = sigBlock.col(m);
                const Eigen::Matrix<double, 6, 1> epsCol = epsBlock.col(m);
                const double vm = computeStressScalar(sigCol, FlexDynamicQuantity::VonMisesStress);
                m_modeUnitPeakVm[static_cast<size_t>(m)] = std::max(m_modeUnitPeakVm[static_cast<size_t>(m)], vm);
                m_modeUnitEnergy[static_cast<size_t>(m)] += 0.5 * vNode * std::max(0.0, epsCol.dot(sigCol));
            }
        }

        m_ready = true;
        return true;
    }

    bool ModalStressBasis::buildFromFlexBodyData(
        const MechMotionData::mMotionFlexBodyData& flexBody,
        ModelData::mModelData* modelData,
        const MotionModelRecord* record,
        int scenarioId,
        FlexSmoothingScheme smoothing)
    {
        m_ready = false;
        const int nNodes = flexBody.m_nodeX0.size() / 3;
        const int nModes = flexBody.m_nModes;
        if (nNodes < 3 || nModes <= 0 || flexBody.m_nodeX0.size() != 3 * nNodes)
            return false;

        Eigen::MatrixXd modeShapes3NxM;
        if (!extractElasticModeShapes(
                nNodes,
                flexBody.m_nInterfaces,
                nModes,
                flexBody.m_psi.constData(),
                static_cast<size_t>(flexBody.m_psi.size()),
                {},
                modeShapes3NxM))
        {
            return false;
        }

        QVector<QVector3D> restNodes(nNodes);
        for (int i = 0; i < nNodes; ++i)
        {
            restNodes[i] = QVector3D(
                static_cast<float>(flexBody.m_nodeX0[3 * i]),
                static_cast<float>(flexBody.m_nodeX0[3 * i + 1]),
                static_cast<float>(flexBody.m_nodeX0[3 * i + 2]));
        }

        const ResolvedFlexSolidInput solid = resolveFlexSolidInput(flexBody, modelData, record, scenarioId);
        m_sourceNodeIds = solid.sourceNodeIds;
        m_synthesizedTets = solid.synthesizedTetrahedra;

        return buildFromTetraMesh(
            restNodes,
            solid.tetrahedra,
            solid.youngsModulusMPa,
            solid.poissonRatio,
            modeShapes3NxM,
            smoothing,
            solid.surfaceTriangles,
            solid.frequenciesHz,
            solid.excludedMasterMask);
    }

    bool ModalStressBasis::buildFromRigidFlexResult(
        const MotionOcc::RigidFlexResult& flexResult,
        double youngsModulusMPa,
        double poissonRatio,
        FlexSmoothingScheme smoothing)
    {
        m_ready = false;
        const int nNodes = static_cast<int>(flexResult.referenceNodes.size() / 3);
        const int nModes = flexResult.modeCount > 0
            ? flexResult.modeCount
            : static_cast<int>(flexResult.modalBasis.frequenciesHz.size());
        if (nNodes < 3 || nModes <= 0 || flexResult.referenceNodes.size() != static_cast<size_t>(3 * nNodes))
            return false;

        Eigen::MatrixXd modeShapes3NxM;
        if (!extractElasticModeShapes(
                nNodes,
                flexResult.interfaceCount,
                nModes,
                flexResult.psiInternal.empty() ? nullptr : flexResult.psiInternal.data(),
                flexResult.psiInternal.size(),
                flexResult.modalBasis.shapes,
                modeShapes3NxM))
        {
            return false;
        }

        QVector<QVector3D> restNodes(nNodes);
        for (int i = 0; i < nNodes; ++i)
        {
            restNodes[i] = QVector3D(
                static_cast<float>(flexResult.referenceNodes[3 * static_cast<size_t>(i)]),
                static_cast<float>(flexResult.referenceNodes[3 * static_cast<size_t>(i) + 1]),
                static_cast<float>(flexResult.referenceNodes[3 * static_cast<size_t>(i) + 2]));
        }

        std::vector<bool> excludedMasterMask(static_cast<size_t>(nNodes), false);
        if (flexResult.interfaceCount == 0 && flexResult.initialInterfacePoses.size() >= 14)
        {
            std::vector<bool> onSurf(static_cast<size_t>(nNodes), false);
            for (int v : flexResult.surfaceTriangles)
                if (v >= 0 && v < nNodes)
                    onSurf[static_cast<size_t>(v)] = true;
            const int boundCount = static_cast<int>(flexResult.initialInterfacePoses.size() / 7) - 1;
            for (int k = 1; k <= boundCount; ++k)
            {
                const QVector3D pinPos(
                    static_cast<float>(flexResult.initialInterfacePoses[7 * static_cast<size_t>(k)]),
                    static_cast<float>(flexResult.initialInterfacePoses[7 * static_cast<size_t>(k) + 1]),
                    static_cast<float>(flexResult.initialInterfacePoses[7 * static_cast<size_t>(k) + 2]));
                int bestIdx = -1;
                float bestD2 = 1e-2f;
                for (int i = 0; i < nNodes; ++i)
                {
                    if (onSurf[static_cast<size_t>(i)])
                        continue;
                    const float d2 = (restNodes[i] - pinPos).lengthSquared();
                    if (d2 < bestD2)
                    {
                        bestD2 = d2;
                        bestIdx = i;
                    }
                }
                if (bestIdx >= 0)
                    excludedMasterMask[static_cast<size_t>(bestIdx)] = true;
            }
        }

        std::vector<std::array<int, 4>> tets;
        if (!flexResult.tetrahedra.empty() && flexResult.tetrahedra.size() % 4 == 0)
        {
            const size_t nT = flexResult.tetrahedra.size() / 4;
            tets.reserve(nT);
            for (size_t t = 0; t < nT; ++t)
            {
                tets.push_back({
                    flexResult.tetrahedra[4 * t],
                    flexResult.tetrahedra[4 * t + 1],
                    flexResult.tetrahedra[4 * t + 2],
                    flexResult.tetrahedra[4 * t + 3]
                });
            }
            m_synthesizedTets = false;
        }
        else
        {
            tets = reconstructTetrahedraForMnf(restNodes, flexResult.surfaceTriangles, excludedMasterMask);
            m_synthesizedTets = true;
        }

        m_sourceNodeIds = flexResult.sourceNodeIds;
        return buildFromTetraMesh(
            restNodes,
            tets,
            youngsModulusMPa,
            poissonRatio,
            modeShapes3NxM,
            smoothing,
            flexResult.surfaceTriangles,
            flexResult.modalBasis.frequenciesHz,
            excludedMasterMask);
    }

    bool ModalStressBasis::isPhysicalMeshNode(int nodeIdx) const
    {
        if (nodeIdx < 0 || nodeIdx >= m_numNodes)
            return false;
        if (nodeIdx < static_cast<int>(m_excludedMasterMask.size()) && m_excludedMasterMask[static_cast<size_t>(nodeIdx)])
            return false;
        return nodeIdx < static_cast<int>(m_nodalValence.size()) && m_nodalValence[static_cast<size_t>(nodeIdx)] > 0;
    }

    int ModalStressBasis::externalNodeIdFor(int nodeIdx) const
    {
        if (nodeIdx < 0 || nodeIdx >= m_numNodes)
            return -1;
        if (nodeIdx < static_cast<int>(m_sourceNodeIds.size()) && m_sourceNodeIds[static_cast<size_t>(nodeIdx)] > 0)
            return m_sourceNodeIds[static_cast<size_t>(nodeIdx)];
        return nodeIdx + 1;
    }

    int ModalStressBasis::findNearestNode(const QVector3D& pointMm, bool physicalOnly) const
    {
        if (!m_ready || m_restNodesMm.isEmpty())
            return -1;
        int bestIdx = -1;
        double bestD2 = std::numeric_limits<double>::infinity();
        for (int i = 0; i < m_numNodes; ++i)
        {
            if (physicalOnly && !isPhysicalMeshNode(i))
                continue;
            const double dx = static_cast<double>(m_restNodesMm[i].x()) - pointMm.x();
            const double dy = static_cast<double>(m_restNodesMm[i].y()) - pointMm.y();
            const double dz = static_cast<double>(m_restNodesMm[i].z()) - pointMm.z();
            const double d2 = dx * dx + dy * dy + dz * dz;
            if (d2 < bestD2)
            {
                bestD2 = d2;
                bestIdx = i;
            }
        }
        if (bestIdx < 0 && physicalOnly)
            return findNearestNode(pointMm, false);
        return bestIdx;
    }

    void ModalStressBasis::principalStresses(
        const Eigen::Matrix<double, 6, 1>& s,
        double& s1,
        double& s2,
        double& s3)
    {
        // 柯西应力不变量闭式三角求根（s1 >= s2 >= s3，零除零奇异）
        const double p = (s(0) + s(1) + s(2)) / 3.0;
        const double d0 = s(0) - p;
        const double d1 = s(1) - p;
        const double d2 = s(2) - p;
        const double tauSq = s(3) * s(3) + s(4) * s(4) + s(5) * s(5);
        const double j2 = 0.5 * (d0 * d0 + d1 * d1 + d2 * d2) + tauSq;
        if (!(j2 > 1e-30 * p * p + 1e-60))
        {
            s1 = s2 = s3 = p;
            return;
        }
        const double q = std::sqrt(j2 / 3.0);
        const double invQ = 1.0 / q;
        const double a00 = d0 * invQ, a11 = d1 * invQ, a22 = d2 * invQ;
        const double a01 = s(3) * invQ, a12 = s(4) * invQ, a02 = s(5) * invQ;
        const double detScaled = a00 * (a11 * a22 - a12 * a12)
                               - a01 * (a01 * a22 - a12 * a02)
                               + a02 * (a01 * a12 - a11 * a02);
        const double cos3Theta = std::clamp(0.5 * detScaled, -1.0, 1.0);
        const double theta = std::acos(cos3Theta) / 3.0;
        s1 = p + 2.0 * q * std::cos(theta);
        s2 = p + 2.0 * q * std::cos(theta - 2.0 * kPi / 3.0);
        s3 = p + 2.0 * q * std::cos(theta + 2.0 * kPi / 3.0);
        if (s1 < s2) std::swap(s1, s2);
        if (s2 < s3) std::swap(s2, s3);
        if (s1 < s2) std::swap(s1, s2);
    }

    double ModalStressBasis::computeStressScalar(const Eigen::Matrix<double, 6, 1>& sig, FlexDynamicQuantity qty)
    {
        switch (qty)
        {
        case FlexDynamicQuantity::VonMisesStress:
        {
            const double dxy = sig(0) - sig(1);
            const double dyz = sig(1) - sig(2);
            const double dzx = sig(2) - sig(0);
            const double tauSq = sig(3) * sig(3) + sig(4) * sig(4) + sig(5) * sig(5);
            return std::sqrt(std::max(0.0, 0.5 * (dxy * dxy + dyz * dyz + dzx * dzx) + 3.0 * tauSq));
        }
        case FlexDynamicQuantity::MaxShearStress:
        {
            double s1 = 0.0, s2 = 0.0, s3 = 0.0;
            principalStresses(sig, s1, s2, s3);
            return 0.5 * std::max(0.0, s1 - s3);
        }
        case FlexDynamicQuantity::MaxPrincipalStress:
        {
            double s1 = 0.0, s2 = 0.0, s3 = 0.0;
            principalStresses(sig, s1, s2, s3);
            return s1;
        }
        case FlexDynamicQuantity::MinPrincipalStress:
        {
            double s1 = 0.0, s2 = 0.0, s3 = 0.0;
            principalStresses(sig, s1, s2, s3);
            return s3;
        }
        case FlexDynamicQuantity::StressXX: return sig(0);
        case FlexDynamicQuantity::StressYY: return sig(1);
        case FlexDynamicQuantity::StressZZ: return sig(2);
        case FlexDynamicQuantity::StressXY: return sig(3);
        case FlexDynamicQuantity::StressYZ: return sig(4);
        case FlexDynamicQuantity::StressXZ: return sig(5);
        default: break;
        }
        return 0.0;
    }

    double ModalStressBasis::computeStrainScalar(const Eigen::Matrix<double, 6, 1>& eps, FlexDynamicQuantity qty)
    {
        switch (qty)
        {
        case FlexDynamicQuantity::EquivalentStrain:
        {
            const double dxy = eps(0) - eps(1);
            const double dyz = eps(1) - eps(2);
            const double dzx = eps(2) - eps(0);
            const double gSq = eps(3) * eps(3) + eps(4) * eps(4) + eps(5) * eps(5);
            return std::sqrt(std::max(0.0, 2.0 * (dxy * dxy + dyz * dyz + dzx * dzx) / 9.0 + gSq / 3.0));
        }
        case FlexDynamicQuantity::StrainXX: return eps(0);
        case FlexDynamicQuantity::StrainYY: return eps(1);
        case FlexDynamicQuantity::StrainZZ: return eps(2);
        case FlexDynamicQuantity::StrainXY: return eps(3);
        case FlexDynamicQuantity::StrainYZ: return eps(4);
        case FlexDynamicQuantity::StrainXZ: return eps(5);
        default: break;
        }
        return 0.0;
    }

    void ModalStressBasis::evaluateNodeTensors(
        int nodeIdx,
        const Eigen::VectorXd& qModal,
        Eigen::Matrix<double, 6, 1>& outStressMPa,
        Eigen::Matrix<double, 6, 1>& outStrain) const
    {
        outStressMPa.setZero();
        outStrain.setZero();
        if (!m_ready || nodeIdx < 0 || nodeIdx >= m_numNodes)
            return;
        const int kUse = std::min(m_numModes, static_cast<int>(qModal.size()));
        if (kUse <= 0)
            return;
        const auto qHead = qModal.head(kUse);
        outStrain.noalias() = m_strainBasis6NxM.block(6 * nodeIdx, 0, 6, kUse) * qHead;
        outStressMPa.noalias() = m_stressBasis6NxM.block(6 * nodeIdx, 0, 6, kUse) * qHead;
    }

    double ModalStressBasis::evaluateSingleNode(
        int nodeIdx,
        const Eigen::VectorXd& qModal,
        FlexDynamicQuantity qty) const
    {
        if (!m_ready || nodeIdx < 0 || nodeIdx >= m_numNodes)
            return 0.0;
        const int kUse = std::min(m_numModes, static_cast<int>(qModal.size()));
        if (kUse <= 0)
            return 0.0;
        const auto qHead = qModal.head(kUse);
        if (isStressQuantity(qty))
        {
            const Eigen::Matrix<double, 6, 1> sig = m_stressBasis6NxM.block(6 * nodeIdx, 0, 6, kUse) * qHead;
            return computeStressScalar(sig, qty);
        }
        if (isStrainQuantity(qty))
        {
            const Eigen::Matrix<double, 6, 1> eps = m_strainBasis6NxM.block(6 * nodeIdx, 0, 6, kUse) * qHead;
            return computeStrainScalar(eps, qty);
        }
        return 0.0;
    }

    void ModalStressBasis::evaluateField(
        const Eigen::VectorXd& qModal,
        FlexDynamicQuantity qty,
        QVector<double>& outValues) const
    {
        outValues.fill(0.0, m_numNodes);
        if (!m_ready || m_numNodes <= 0)
            return;
        const int kUse = std::min(m_numModes, static_cast<int>(qModal.size()));
        if (kUse <= 0)
            return;

        if (isStressQuantity(qty))
        {
            const Eigen::VectorXd sigAll = m_stressBasis6NxM.leftCols(kUse) * qModal.head(kUse);
            for (int i = 0; i < m_numNodes; ++i)
            {
                const Eigen::Matrix<double, 6, 1> sig = sigAll.segment<6>(6 * i);
                outValues[i] = computeStressScalar(sig, qty);
            }
        }
        else if (isStrainQuantity(qty))
        {
            const Eigen::VectorXd epsAll = m_strainBasis6NxM.leftCols(kUse) * qModal.head(kUse);
            for (int i = 0; i < m_numNodes; ++i)
            {
                const Eigen::Matrix<double, 6, 1> eps = epsAll.segment<6>(6 * i);
                outValues[i] = computeStrainScalar(eps, qty);
            }
        }
    }

    void ModalStressBasis::evaluateFieldStd(
        const std::vector<double>& qModal,
        FlexDynamicQuantity qty,
        std::vector<double>& outValues) const
    {
        Eigen::VectorXd qVec(static_cast<Eigen::Index>(qModal.size()));
        for (size_t i = 0; i < qModal.size(); ++i)
            qVec(static_cast<Eigen::Index>(i)) = qModal[i];
        QVector<double> tmp;
        evaluateField(qVec, qty, tmp);
        outValues.assign(tmp.cbegin(), tmp.cend());
    }

    ModalParticipationReport ModalStressBasis::computeModalParticipation(
        const std::vector<Eigen::VectorXd>& qHistory) const
    {
        ModalParticipationReport report;
        if (!m_ready || m_numModes <= 0)
            return report;

        report.modes.resize(static_cast<size_t>(m_numModes));
        std::vector<double> sumSq(static_cast<size_t>(m_numModes), 0.0);
        int validFrames = 0;

        for (const auto& q : qHistory)
        {
            if (q.size() == 0)
                continue;
            ++validFrames;
            const int kUse = std::min(m_numModes, static_cast<int>(q.size()));
            for (int m = 0; m < kUse; ++m)
            {
                const double val = q(m);
                if (!std::isfinite(val))
                    continue;
                report.modes[static_cast<size_t>(m)].maxAbsModalCoord =
                    std::max(report.modes[static_cast<size_t>(m)].maxAbsModalCoord, std::abs(val));
                sumSq[static_cast<size_t>(m)] += val * val;
            }
        }

        double totalStressContrib = 0.0;
        double totalEnergyContrib = 0.0;
        std::vector<double> rawEnergy(static_cast<size_t>(m_numModes), 0.0);

        for (int m = 0; m < m_numModes; ++m)
        {
            auto& st = report.modes[static_cast<size_t>(m)];
            st.modeIndex = m;
            st.modeNumber = m + 1;
            st.frequencyHz = (m < static_cast<int>(m_frequenciesHz.size())) ? m_frequenciesHz[static_cast<size_t>(m)] : 0.0;
            st.unitPeakVonMisesMPa = m_modeUnitPeakVm[static_cast<size_t>(m)];
            st.unitStrainEnergy = m_modeUnitEnergy[static_cast<size_t>(m)];
            st.rmsModalCoord = (validFrames > 0)
                ? std::sqrt(sumSq[static_cast<size_t>(m)] / static_cast<double>(validFrames))
                : 0.0;
            st.peakStressContributionMPa = st.unitPeakVonMisesMPa * st.maxAbsModalCoord;
            rawEnergy[static_cast<size_t>(m)] = st.unitStrainEnergy * st.rmsModalCoord * st.rmsModalCoord;
            totalStressContrib += st.peakStressContributionMPa;
            totalEnergyContrib += rawEnergy[static_cast<size_t>(m)];
        }

        double bestStressContrib = -1.0;
        for (int m = 0; m < m_numModes; ++m)
        {
            auto& st = report.modes[static_cast<size_t>(m)];
            st.stressParticipationPct = (totalStressContrib > 1e-18)
                ? (100.0 * st.peakStressContributionMPa / totalStressContrib)
                : 0.0;
            st.energyParticipationPct = (totalEnergyContrib > 1e-18)
                ? (100.0 * rawEnergy[static_cast<size_t>(m)] / totalEnergyContrib)
                : 0.0;
            if (st.peakStressContributionMPa > bestStressContrib)
            {
                bestStressContrib = st.peakStressContributionMPa;
                report.dominantModeIndex = m;
                report.dominantModeNumber = m + 1;
                report.dominantFrequencyHz = st.frequencyHz;
                report.dominantStressPct = st.stressParticipationPct;
                report.dominantEnergyPct = st.energyParticipationPct;
            }
        }
        return report;
    }

    ModalParticipationReport ModalStressBasis::computeModalParticipation(
        const MechMotionData::mMotionFlexBodyData& flexBody) const
    {
        std::vector<Eigen::VectorXd> qHistory;
        qHistory.reserve(static_cast<size_t>(flexBody.m_frames.size()));
        for (const auto& f : flexBody.m_frames)
        {
            Eigen::VectorXd q(f.m_modalQ.size());
            for (int i = 0; i < f.m_modalQ.size(); ++i)
                q(i) = f.m_modalQ[i];
            qHistory.push_back(std::move(q));
        }
        return computeModalParticipation(qHistory);
    }

    bool ModalStressBasis::evaluateVirtualGaugeHistory(
        int nodeIdxOrAutoPeak,
        const std::vector<double>& times,
        const std::vector<Eigen::VectorXd>& qHistory,
        FlexDynamicQuantity qty,
        QVector<double>& outValues,
        FlexVirtualGaugeSummary* outSummary,
        const QVector<bool>& candidateNodeMask) const
    {
        outValues.clear();
        if (outSummary)
            *outSummary = FlexVirtualGaugeSummary{};
        if (!m_ready || times.empty() || times.size() != qHistory.size() || !isStressOrStrainQuantity(qty))
            return false;

        const int nFrames = static_cast<int>(times.size());
        int resolvedNode = nodeIdxOrAutoPeak;

        if (resolvedNode < 0)
        {
            // 自动搜寻全时程危险峰值节点（按帧模长降序裁剪，保证毫秒级精确全局最优）
            std::vector<std::pair<double, int>> frameOrder;
            frameOrder.reserve(static_cast<size_t>(nFrames));
            for (int fi = 0; fi < nFrames; ++fi)
            {
                const int kUse = std::min(m_numModes, static_cast<int>(qHistory[static_cast<size_t>(fi)].size()));
                const double qNorm = (kUse > 0) ? qHistory[static_cast<size_t>(fi)].head(kUse).norm() : 0.0;
                frameOrder.push_back({qNorm, fi});
            }
            std::sort(frameOrder.begin(), frameOrder.end(),
                      [](const auto& a, const auto& b) { return a.first > b.first; });

            double maxUnitNorm = 0.0;
            for (int i = 0; i < m_numNodes; ++i)
            {
                if (!isPhysicalMeshNode(i))
                    continue;
                if (!candidateNodeMask.isEmpty() && i < candidateNodeMask.size() && !candidateNodeMask[i])
                    continue;
                maxUnitNorm = std::max(maxUnitNorm, m_unitNodeVmNorm[static_cast<size_t>(i)]);
            }

            double bestAbs = -1.0;
            int bestNode = 0;
            for (int i = 0; i < m_numNodes; ++i)
            {
                if (isPhysicalMeshNode(i))
                {
                    bestNode = i;
                    break;
                }
            }

            QVector<double> scratch;
            const bool isStress = isStressQuantity(qty);
            for (const auto& item : frameOrder)
            {
                if (isStress && maxUnitNorm > 0.0 && bestAbs >= 1.05 * maxUnitNorm * item.first)
                    break;
                evaluateField(qHistory[static_cast<size_t>(item.second)], qty, scratch);
                for (int i = 0; i < m_numNodes; ++i)
                {
                    if (!isPhysicalMeshNode(i))
                        continue;
                    if (!candidateNodeMask.isEmpty() && i < candidateNodeMask.size() && !candidateNodeMask[i])
                        continue;
                    const double a = std::abs(scratch[i]);
                    if (a > bestAbs)
                    {
                        bestAbs = a;
                        bestNode = i;
                    }
                }
            }
            resolvedNode = bestNode;
        }

        if (resolvedNode < 0 || resolvedNode >= m_numNodes)
            return false;

        outValues.resize(nFrames);
        double minVal = std::numeric_limits<double>::infinity();
        double maxVal = -std::numeric_limits<double>::infinity();
        double sumVal = 0.0;
        double bestAbs = -1.0;
        double peakVal = 0.0;
        int peakFrame = 0;

        for (int fi = 0; fi < nFrames; ++fi)
        {
            const double v = evaluateSingleNode(resolvedNode, qHistory[static_cast<size_t>(fi)], qty);
            if (!std::isfinite(v) || !std::isfinite(times[static_cast<size_t>(fi)]))
                return false;
            outValues[fi] = v;
            minVal = std::min(minVal, v);
            maxVal = std::max(maxVal, v);
            sumVal += v;
            if (std::abs(v) > bestAbs)
            {
                bestAbs = std::abs(v);
                peakVal = v;
                peakFrame = fi;
            }
        }

        if (outSummary)
        {
            outSummary->valid = true;
            outSummary->requestedNodeIndex = nodeIdxOrAutoPeak;
            outSummary->resolvedNodeIndex = resolvedNode;
            outSummary->externalNodeId = externalNodeIdFor(resolvedNode);
            outSummary->restPositionMm = m_restNodesMm[resolvedNode];
            outSummary->quantity = qty;
            outSummary->unit = flexQuantityUnit(qty);
            outSummary->peakValue = peakVal;
            outSummary->maxValue = maxVal;
            outSummary->minValue = minVal;
            outSummary->meanValue = sumVal / static_cast<double>(nFrames);
            outSummary->alternatingAmplitude = 0.5 * (maxVal - minVal);
            outSummary->peakFrameIndex = peakFrame;
            outSummary->peakTime = times[static_cast<size_t>(peakFrame)];

            const ModalParticipationReport part = computeModalParticipation(qHistory);
            outSummary->dominantModeNumber = part.dominantModeNumber;
            outSummary->dominantModePct = part.dominantStressPct;
        }
        return true;
    }

    bool ModalStressBasis::evaluateVirtualGaugeHistory(
        const MechMotionData::mMotionFlexBodyData& flexBody,
        int nodeIdxOrAutoPeak,
        FlexDynamicQuantity qty,
        QVector<double>& outTimes,
        QVector<double>& outValues,
        FlexVirtualGaugeSummary* outSummary) const
    {
        outTimes.clear();
        outValues.clear();
        if (!m_ready || flexBody.m_frames.isEmpty())
            return false;

        std::vector<double> times;
        std::vector<Eigen::VectorXd> qHistory;
        times.reserve(static_cast<size_t>(flexBody.m_frames.size()));
        qHistory.reserve(static_cast<size_t>(flexBody.m_frames.size()));

        for (const auto& frame : flexBody.m_frames)
        {
            times.push_back(frame.m_time);
            Eigen::VectorXd q(frame.m_modalQ.size());
            for (int i = 0; i < frame.m_modalQ.size(); ++i)
                q(i) = frame.m_modalQ[i];
            qHistory.push_back(std::move(q));
        }

        QVector<bool> surfMask;
        if (!flexBody.m_surfaceTris.isEmpty())
        {
            surfMask.fill(false, m_numNodes);
            bool anySurf = false;
            for (int v : flexBody.m_surfaceTris)
            {
                if (v >= 0 && v < m_numNodes && isPhysicalMeshNode(v))
                {
                    surfMask[v] = true;
                    anySurf = true;
                }
            }
            if (!anySurf)
                surfMask.clear();
        }

        if (!evaluateVirtualGaugeHistory(nodeIdxOrAutoPeak, times, qHistory, qty, outValues, outSummary, surfMask))
            return false;

        outTimes.reserve(static_cast<int>(times.size()));
        for (double t : times)
            outTimes.push_back(t);

        if (outSummary)
        {
            outSummary->bodyId = flexBody.m_bodyId;
            outSummary->bodyName = flexBody.m_name;
        }
        return true;
    }

    void ModalStressBasis::computeTrajectoryExtremes(
        const MechMotionData::mMotionFlexBodyData& flexBody,
        FlexDynamicQuantity qty,
        double& outMinVal,
        double& outMaxVal,
        int* outPeakFrameIdx,
        int* outHotspotNodeIdx) const
    {
        outMinVal = 0.0;
        outMaxVal = 0.0;
        if (outPeakFrameIdx) *outPeakFrameIdx = 0;
        if (outHotspotNodeIdx) *outHotspotNodeIdx = 0;
        if (!m_ready || flexBody.m_frames.isEmpty() || !isStressOrStrainQuantity(qty))
            return;

        QVector<bool> surfMask;
        if (!flexBody.m_surfaceTris.isEmpty())
        {
            surfMask.fill(false, m_numNodes);
            bool anySurf = false;
            for (int v : flexBody.m_surfaceTris)
            {
                if (v >= 0 && v < m_numNodes && isPhysicalMeshNode(v))
                {
                    surfMask[v] = true;
                    anySurf = true;
                }
            }
            if (!anySurf)
                surfMask.clear();
        }

        const int nFrames = flexBody.m_frames.size();
        std::vector<std::pair<double, int>> frameOrder;
        frameOrder.reserve(static_cast<size_t>(nFrames));
        for (int fi = 0; fi < nFrames; ++fi)
        {
            const auto& mq = flexBody.m_frames[fi].m_modalQ;
            const int kUse = std::min(m_numModes, mq.size());
            double q2 = 0.0;
            for (int c = 0; c < kUse; ++c)
                q2 += mq[c] * mq[c];
            frameOrder.push_back({std::sqrt(q2), fi});
        }
        std::sort(frameOrder.begin(), frameOrder.end(),
                  [](const auto& a, const auto& b) { return a.first > b.first; });

        double maxUnitNorm = 0.0;
        for (int i = 0; i < m_numNodes; ++i)
        {
            if (!isPhysicalMeshNode(i))
                continue;
            if (!surfMask.isEmpty() && !surfMask[i])
                continue;
            maxUnitNorm = std::max(maxUnitNorm, m_unitNodeVmNorm[static_cast<size_t>(i)]);
        }

        const bool signedQty = isSignedFlexQuantity(qty);
        const bool isStress = isStressQuantity(qty);
        double globalMin = signedQty ? std::numeric_limits<double>::infinity() : 0.0;
        double globalMax = signedQty ? -std::numeric_limits<double>::infinity() : 0.0;
        double bestAbs = -1.0;
        int bestFrame = 0;
        int bestNode = 0;

        QVector<double> vals;
        for (const auto& item : frameOrder)
        {
            if (!signedQty && isStress && maxUnitNorm > 0.0 && globalMax >= 1.05 * maxUnitNorm * item.first)
                break;

            const auto& mq = flexBody.m_frames[item.second].m_modalQ;
            Eigen::VectorXd qVec(mq.size());
            for (int c = 0; c < mq.size(); ++c)
                qVec(c) = mq[c];
            evaluateField(qVec, qty, vals);

            for (int i = 0; i < m_numNodes; ++i)
            {
                if (!isPhysicalMeshNode(i))
                    continue;
                if (!surfMask.isEmpty() && !surfMask[i])
                    continue;
                const double v = vals[i];
                globalMin = std::min(globalMin, v);
                globalMax = std::max(globalMax, v);
                if (std::abs(v) > bestAbs)
                {
                    bestAbs = std::abs(v);
                    bestFrame = item.second;
                    bestNode = i;
                }
            }
        }

        if (!std::isfinite(globalMin)) globalMin = 0.0;
        if (!std::isfinite(globalMax)) globalMax = 0.0;
        outMinVal = signedQty ? globalMin : std::max(0.0, globalMin);
        outMaxVal = std::max(outMinVal, globalMax);
        if (outPeakFrameIdx) *outPeakFrameIdx = bestFrame;
        if (outHotspotNodeIdx) *outHotspotNodeIdx = bestNode;
    }

    std::shared_ptr<const ModalStressBasis> getOrBuildModalStressBasis(
        const MechMotionData::mMotionResultData* result,
        const MechMotionData::mMotionFlexBodyData& flexBody,
        ModelData::mModelData* modelData,
        int scenarioId)
    {
        const BasisCacheKey key{
            result,
            flexBody.m_bodyId,
            flexBody.m_nodeX0.size() / 3,
            flexBody.m_nModes,
            flexBody.m_nodeX0.constData(),
            flexBody.m_psi.constData()
        };

        {
            QMutexLocker lock(&g_basisCacheMutex);
            const auto it = g_basisCache.find(key);
            if (it != g_basisCache.end() && it->second && it->second->isReady())
                return it->second;
        }

        const MotionModelRecord* rec = modelData
            ? MotionModelStore::instance().findRecord(modelData->getModelDataID())
            : nullptr;

        auto built = std::make_shared<ModalStressBasis>();
        if (!built->buildFromFlexBodyData(flexBody, modelData, rec, scenarioId))
            return nullptr;

        {
            QMutexLocker lock(&g_basisCacheMutex);
            if (g_basisCache.size() > 64)
                g_basisCache.clear();
            g_basisCache[key] = built;
        }
        return built;
    }

    void clearModalStressBasisCache()
    {
        QMutexLocker lock(&g_basisCacheMutex);
        g_basisCache.clear();
    }

} // namespace MxMotionExt
