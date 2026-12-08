#pragma execution_character_set("utf-8")

#include "MotionClearanceInspector.h"
#include "MotionModelStore.h"
#include "NativeMotionGeometry.h"
#include "NativeMotionSolver.h"
#include "mMotionBody.h"
#include "mMotionRefMap.h"
#include "mMotionResultData.h"
#include "mMotionResultQueryService.h"

#include "mGeoEngineData.h"
#include "mGeoManager.h"
#include "mGeoNPDPart.h"
#include "mGeoNeutralDataManager.h"
#include "mGeoPartManager.h"
#include "mMeshData.h"
#include "mModelData.h"

#include <Eigen/Eigenvalues>

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QQuaternion>
#include <QSet>
#include <QTextStream>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <map>
#include <mutex>
#include <numeric>
#include <set>
#include <thread>
#include <tuple>
#include <unordered_map>
#include <unordered_set>

namespace MxMotionExt
{
    namespace
    {
        constexpr double kEps = 1e-12;
        constexpr int kSyntheticPartSolidBase = 100000000;

        inline bool isRealOccSolidId(int sid) noexcept
        {
            return sid > 0 && sid < kSyntheticPartSolidBase;
        }

        struct QuantizedVertKey
        {
            long long x = 0;
            long long y = 0;
            long long z = 0;
            bool operator==(const QuantizedVertKey& o) const noexcept
            {
                return x == o.x && y == o.y && z == o.z;
            }
        };

        struct QuantizedVertKeyHash
        {
            std::size_t operator()(const QuantizedVertKey& k) const noexcept
            {
                std::uint64_t h = static_cast<std::uint64_t>(k.x) * 0x9E3779B185EBCA87ULL;
                h ^= static_cast<std::uint64_t>(k.y) * 0xC2B2AE3D27D4EB4FULL + 0x9E3779B97F4A7C15ULL + (h << 6) + (h >> 2);
                h ^= static_cast<std::uint64_t>(k.z) * 0x165667B19E3779F9ULL + 0x9E3779B97F4A7C15ULL + (h << 6) + (h >> 2);
                return static_cast<std::size_t>(h);
            }
        };

        inline std::uint64_t packUndirectedEdgeKey(int u, int v) noexcept
        {
            const std::uint32_t lo = static_cast<std::uint32_t>(std::min(u, v));
            const std::uint32_t hi = static_cast<std::uint32_t>(std::max(u, v));
            return (static_cast<std::uint64_t>(lo) << 32) | static_cast<std::uint64_t>(hi);
        }

        // 刚体表面网格与双层 BVH 进程内缓存（按模型指针+部件离散网格签名校验，修改几何或重载工程自动失效）
        struct CachedRigidBodyMeshEntry
        {
            const ModelData::mModelData* modelPtr = nullptr;
            int modelId = -1;
            int bodyId = -1;
            std::vector<int> partIds;
            std::uint64_t discreteSignature = 0;
            NeutralSurfaceMesh mesh;
        };

        std::mutex g_rigidMeshCacheMutex;
        std::vector<CachedRigidBodyMeshEntry> g_rigidMeshCache;

        std::uint64_t computePartDiscreteSignature(ModelData::mModelData* model, const std::vector<int>& partIds)
        {
            if (!model || !model->getGeoManager() || !model->getGeoManager()->getGeoPartMgr() || partIds.empty())
                return 0;
            auto* partMgr = model->getGeoManager()->getGeoPartMgr();
            std::uint64_t sig = 0xCBF29CE484222325ULL;
            auto mix = [&](std::uint64_t v) {
                sig ^= v;
                sig *= 0x100000001B3ULL;
            };
            for (int pid : partIds)
            {
                mix(static_cast<std::uint64_t>(pid));
                if (GeoNeutralData::GN_Part* gp = partMgr->getPartPtrById(pid))
                {
                    const auto& d = gp->getGeoDiscreteData();
                    mix(static_cast<std::uint64_t>(gp->getShape()));
                    mix(static_cast<std::uint64_t>(d.globalPoints.size()));
                    mix(static_cast<std::uint64_t>(d.facePoints.size()));
                    mix(static_cast<std::uint64_t>(d.isolatedFaces.size()));
                    if (!d.globalPoints.empty())
                    {
                        const auto& pFirst = d.globalPoints.begin()->second;
                        const auto& pLast = d.globalPoints.rbegin()->second;
                        mix(static_cast<std::uint64_t>(std::llround(pFirst.x() * 1000.0)));
                        mix(static_cast<std::uint64_t>(std::llround(pLast.z() * 1000.0)));
                    }
                }
                else
                {
                    return 0;
                }
            }
            return sig;
        }

        inline GeoNeutralData::GN_Point toGnPoint(const Eigen::Vector3d& p)
        {
            return GeoNeutralData::GN_Point(p.x(), p.y(), p.z());
        }

        inline Eigen::Vector3d toEigenVec(const GeoNeutralData::GN_Point& p)
        {
            return Eigen::Vector3d(p.x(), p.y(), p.z());
        }

        inline QVector3D toQVec3(const Eigen::Vector3d& p)
        {
            return QVector3D(static_cast<float>(p.x()),
                             static_cast<float>(p.y()),
                             static_cast<float>(p.z()));
        }

        Eigen::Isometry3d qMatrixToIsometry(const QMatrix4x4& mat)
        {
            Eigen::Isometry3d iso = Eigen::Isometry3d::Identity();
            Eigen::Matrix3d lin;
            for (int r = 0; r < 3; ++r)
            {
                for (int c = 0; c < 3; ++c)
                    lin(r, c) = static_cast<double>(mat(r, c));
                iso.translation()[r] = static_cast<double>(mat(r, 3));
            }
            iso.linear() = lin;
            return iso;
        }

        bool isNearIdentityPose(const Eigen::Isometry3d& pose, double posTolMm = 1e-3, double rotTol = 1e-4)
        {
            if (pose.translation().norm() > posTolMm)
                return false;
            return (pose.linear() - Eigen::Matrix3d::Identity()).norm() <= rotTol;
        }

        double aabbGapSq(const Eigen::Vector3d& lo1,
                         const Eigen::Vector3d& hi1,
                         const Eigen::Vector3d& lo2,
                         const Eigen::Vector3d& hi2)
        {
            double d2 = 0.0;
            for (int k = 0; k < 3; ++k)
            {
                if (hi1[k] < lo2[k])
                {
                    const double d = lo2[k] - hi1[k];
                    d2 += d * d;
                }
                else if (hi2[k] < lo1[k])
                {
                    const double d = lo1[k] - hi2[k];
                    d2 += d * d;
                }
            }
            return d2;
        }

        inline void transformAabbToTargetFrame(
            const Eigen::Vector3d& srcMin,
            const Eigen::Vector3d& srcMax,
            const Eigen::Matrix3d& rotTargetFromSrc,
            const Eigen::Matrix3d& absRotTargetFromSrc,
            const Eigen::Vector3d& transTargetFromSrc,
            Eigen::Vector3d& outMin,
            Eigen::Vector3d& outMax)
        {
            const Eigen::Vector3d center = 0.5 * (srcMin + srcMax);
            const Eigen::Vector3d half = 0.5 * (srcMax - srcMin);
            const Eigen::Vector3d newCenter = rotTargetFromSrc * center + transTargetFromSrc;
            const Eigen::Vector3d newHalf = absRotTargetFromSrc * half;
            outMin = newCenter - newHalf;
            outMax = newCenter + newHalf;
        }

        bool rayHitsAabb(const Eigen::Vector3d& orig,
                         const Eigen::Vector3d& invDir,
                         const Eigen::Vector3d& bmin,
                         const Eigen::Vector3d& bmax,
                         double tMax = std::numeric_limits<double>::infinity())
        {
            double tmin = 0.0;
            double tmax = tMax;
            for (int a = 0; a < 3; ++a)
            {
                const double t1 = (bmin[a] - orig[a]) * invDir[a];
                const double t2 = (bmax[a] - orig[a]) * invDir[a];
                tmin = std::max(tmin, std::min(t1, t2));
                tmax = std::min(tmax, std::max(t1, t2));
                if (tmax < tmin)
                    return false;
            }
            return tmax >= 0.0;
        }

        bool rayIntersectsTriangle(const Eigen::Vector3d& orig,
                                   const Eigen::Vector3d& dir,
                                   const Eigen::Vector3d& v0,
                                   const Eigen::Vector3d& v1,
                                   const Eigen::Vector3d& v2,
                                   double& outT)
        {
            const Eigen::Vector3d e1 = v1 - v0;
            const Eigen::Vector3d e2 = v2 - v0;
            const Eigen::Vector3d h = dir.cross(e2);
            const double det = e1.dot(h);
            if (std::abs(det) < 1e-12)
                return false;
            const double invDet = 1.0 / det;
            const Eigen::Vector3d s = orig - v0;
            const double u = invDet * s.dot(h);
            if (u < -1e-9 || u > 1.0 + 1e-9)
                return false;
            const Eigen::Vector3d q = s.cross(e1);
            const double v = invDet * dir.dot(q);
            if (v < -1e-9 || u + v > 1.0 + 1e-9)
                return false;
            const double t = invDet * e2.dot(q);
            if (t <= 1e-7)
                return false;
            outT = t;
            return true;
        }

        int normalizedSolidId(const NeutralSurfaceMesh& mesh, int triIdx)
        {
            if (triIdx >= 0 && static_cast<std::size_t>(triIdx) < mesh.triangleSolidIds.size())
            {
                const int sid = mesh.triangleSolidIds[static_cast<std::size_t>(triIdx)];
                return sid > 0 ? sid : 0;
            }
            return 0;
        }

        int countRayMeshHitsBvh(const NeutralSurfaceMesh& mesh,
                                const Eigen::Vector3d& orig,
                                const Eigen::Vector3d& dir,
                                int filterSolidId = -1,
                                int rootNodeIdx = 0)
        {
            if (mesh.bvhNodes.empty() || mesh.triangles.empty()
                || rootNodeIdx < 0 || static_cast<std::size_t>(rootNodeIdx) >= mesh.bvhNodes.size())
            {
                return 0;
            }

            Eigen::Vector3d invDir;
            for (int k = 0; k < 3; ++k)
                invDir[k] = (std::abs(dir[k]) > 1e-15) ? (1.0 / dir[k]) : 1e15;

            double hitTsInline[64];
            int hitCount = 0;
            std::vector<double> hitTsOverflow;

            int stackInline[128];
            int stackSize = 0;
            std::vector<int> stackOverflow;
            auto pushNode = [&](int idx) {
                if (stackOverflow.empty())
                {
                    if (stackSize < 128)
                    {
                        stackInline[stackSize++] = idx;
                        return;
                    }
                    stackOverflow.assign(stackInline, stackInline + stackSize);
                }
                stackOverflow.push_back(idx);
            };
            auto popNode = [&]() -> int {
                if (!stackOverflow.empty())
                {
                    const int v = stackOverflow.back();
                    stackOverflow.pop_back();
                    return v;
                }
                return stackInline[--stackSize];
            };
            auto hasNodes = [&]() -> bool {
                return !stackOverflow.empty() || stackSize > 0;
            };

            pushNode(rootNodeIdx);

            while (hasNodes())
            {
                const int nodeIdx = popNode();
                const ClearanceBvhNode& node = mesh.bvhNodes[static_cast<std::size_t>(nodeIdx)];
                if (!rayHitsAabb(orig, invDir, node.aabbMin, node.aabbMax))
                    continue;

                if (node.primCount > 0)
                {
                    for (int i = 0; i < node.primCount; ++i)
                    {
                        const int triIdx = mesh.primIndices[static_cast<std::size_t>(node.startPrim + i)];
                        if (filterSolidId >= 0 && normalizedSolidId(mesh, triIdx) != filterSolidId)
                            continue;
                        const auto& tri = mesh.triangles[static_cast<std::size_t>(triIdx)];
                        double t = 0.0;
                        if (rayIntersectsTriangle(orig, dir,
                                                  mesh.vertices[static_cast<std::size_t>(tri[0])],
                                                  mesh.vertices[static_cast<std::size_t>(tri[1])],
                                                  mesh.vertices[static_cast<std::size_t>(tri[2])],
                                                  t))
                        {
                            if (hitTsOverflow.empty())
                            {
                                if (hitCount < 64)
                                    hitTsInline[hitCount++] = t;
                                else
                                {
                                    hitTsOverflow.assign(hitTsInline, hitTsInline + hitCount);
                                    hitTsOverflow.push_back(t);
                                }
                            }
                            else
                            {
                                hitTsOverflow.push_back(t);
                            }
                        }
                    }
                }
                else
                {
                    if (node.leftChild >= 0) pushNode(node.leftChild);
                    if (node.rightChild >= 0) pushNode(node.rightChild);
                }
            }

            double* tsPtr = hitTsOverflow.empty() ? hitTsInline : hitTsOverflow.data();
            const std::size_t nHits = hitTsOverflow.empty() ? static_cast<std::size_t>(hitCount) : hitTsOverflow.size();
            if (nHits == 0)
                return 0;
            if (nHits == 1)
                return 1;
            std::sort(tsPtr, tsPtr + nHits);
            int uniqueHits = 1;
            for (std::size_t i = 1; i < nHits; ++i)
            {
                if (tsPtr[i] - tsPtr[i - 1] > 1e-4)
                    ++uniqueHits;
            }
            return uniqueHits;
        }

        // 严格针对单个闭合子实体（SolidLocalBound）执行紧致包围盒裁剪与专属子 BVH 奇偶射线内点判定，杜绝跨部件遍历与开放蒙皮误判
        bool isPointInsideClosedSolid(const NeutralSurfaceMesh& mesh,
                                      const SolidLocalBound& sb,
                                      const Eigen::Vector3d& localPt)
        {
            if (!sb.isClosedManifold)
                return false;
            for (int k = 0; k < 3; ++k)
            {
                if (localPt[k] < sb.aabbMin[k] - 1e-5 || localPt[k] > sb.aabbMax[k] + 1e-5)
                    return false;
            }

            static const Eigen::Vector3d kDirs[3] = {
                Eigen::Vector3d(0.81649658, 0.43301270, 0.38188131).normalized(),
                Eigen::Vector3d(-0.39118456, 0.84215192, 0.37115374).normalized(),
                Eigen::Vector3d(0.29814240, -0.48154341, 0.82403703).normalized()
            };

            const int rootIdx = (sb.bvhRoot >= 0) ? sb.bvhRoot : 0;
            const int filterId = (sb.bvhRoot >= 0) ? -1 : sb.solidId;

            const int h0 = countRayMeshHitsBvh(mesh, localPt, kDirs[0], filterId, rootIdx) & 1;
            const int h1 = countRayMeshHitsBvh(mesh, localPt, kDirs[1], filterId, rootIdx) & 1;
            if (h0 == h1)
                return h0 == 1;
            const int h2 = countRayMeshHitsBvh(mesh, localPt, kDirs[2], filterId, rootIdx) & 1;
            return (h0 + h1 + h2) >= 2;
        }

        bool isPointInsideSelectedSolids(const NeutralSurfaceMesh& mesh,
                                         const std::vector<int>& solidBoundIndices,
                                         const Eigen::Vector3d& localPt)
        {
            if (mesh.empty() || solidBoundIndices.empty())
                return false;
            for (int sbIdx : solidBoundIndices)
            {
                if (sbIdx >= 0 && static_cast<std::size_t>(sbIdx) < mesh.solidBounds.size())
                {
                    if (isPointInsideClosedSolid(mesh, mesh.solidBounds[static_cast<std::size_t>(sbIdx)], localPt))
                        return true;
                }
            }
            return false;
        }

        // 仅当点落入某一个闭合流形子实体内部时才判定为浸入内部点
        bool isPointInsideLocalMesh(const NeutralSurfaceMesh& mesh, const Eigen::Vector3d& localPt)
        {
            if (mesh.empty() || mesh.solidBounds.empty())
                return false;
            for (int k = 0; k < 3; ++k)
            {
                if (localPt[k] < mesh.localAabbMin[k] - 1e-5 || localPt[k] > mesh.localAabbMax[k] + 1e-5)
                    return false;
            }
            for (const auto& sb : mesh.solidBounds)
            {
                if (isPointInsideClosedSolid(mesh, sb, localPt))
                    return true;
            }
            return false;
        }

        // 仅针对确认发生边界相交或完全包含的闭合子实体对积分相交体积（消除大机匣多部件外包盒冗余体素射线）
        double computeSelectedSolidPairsOverlapVolumeMm3(
            const NeutralSurfaceMesh& meshA,
            const NeutralSurfaceMesh& meshB,
            const std::vector<std::pair<int, int>>& activeClosedPairs,
            const Eigen::Matrix3d& rotBA,
            const Eigen::Matrix3d& absRotBA,
            const Eigen::Vector3d& transBAClip,
            const Eigen::Matrix3d& rotAB,
            const Eigen::Vector3d& transABClip,
            int gridRes)
        {
            if (activeClosedPairs.empty() || gridRes < 2)
                return 0.0;

            double totalVolMm3 = 0.0;
            for (const auto& pr : activeClosedPairs)
            {
                const auto& sbA = meshA.solidBounds[static_cast<std::size_t>(pr.first)];
                const auto& sbB = meshB.solidBounds[static_cast<std::size_t>(pr.second)];
                if (!sbA.isClosedManifold || !sbB.isClosedManifold)
                    continue;

                Eigen::Vector3d aMinInB, aMaxInB;
                transformAabbToTargetFrame(sbA.aabbMin, sbA.aabbMax, rotBA, absRotBA, transBAClip, aMinInB, aMaxInB);

                const Eigen::Vector3d pMinB = aMinInB.cwiseMax(sbB.aabbMin);
                const Eigen::Vector3d pMaxB = aMaxInB.cwiseMin(sbB.aabbMax);
                const Eigen::Vector3d span = pMaxB - pMinB;
                if ((span.array() <= 1e-5).any())
                    continue;

                const double pairBoxVol = span.x() * span.y() * span.z();
                if (pairBoxVol <= 1e-6)
                    continue;

                const bool testAFirst = (sbA.triCount > 0 && sbB.triCount > 0) ? (sbA.triCount <= sbB.triCount) : true;
                int inBothCnt = 0;
                for (int ix = 0; ix < gridRes; ++ix)
                {
                    const double px = pMinB.x() + (ix + 0.5) / gridRes * span.x();
                    for (int iy = 0; iy < gridRes; ++iy)
                    {
                        const double py = pMinB.y() + (iy + 0.5) / gridRes * span.y();
                        for (int iz = 0; iz < gridRes; ++iz)
                        {
                            const Eigen::Vector3d pB(px, py, pMinB.z() + (iz + 0.5) / gridRes * span.z());
                            const Eigen::Vector3d pA = rotAB * pB + transABClip;
                            // 先以双方紧致局部 AABB 零射线开销剔除旋转角点外部体素，再优先查询面片数更少的子实体
                            if ((pA.array() < sbA.aabbMin.array() - 1e-5).any()
                                || (pA.array() > sbA.aabbMax.array() + 1e-5).any())
                            {
                                continue;
                            }
                            if (testAFirst)
                            {
                                if (isPointInsideClosedSolid(meshA, sbA, pA)
                                    && isPointInsideClosedSolid(meshB, sbB, pB))
                                {
                                    ++inBothCnt;
                                }
                            }
                            else
                            {
                                if (isPointInsideClosedSolid(meshB, sbB, pB)
                                    && isPointInsideClosedSolid(meshA, sbA, pA))
                                {
                                    ++inBothCnt;
                                }
                            }
                        }
                    }
                }
                if (inBothCnt > 0)
                {
                    totalVolMm3 += pairBoxVol * (static_cast<double>(inBothCnt)
                                 / static_cast<double>(gridRes * gridRes * gridRes));
                }
            }
            return totalVolMm3;
        }

        // 在指定子 BVH 根节点下查询局部点到网格的最短表面距离及最近点（零堆内存分配）
        void closestPointOnSubtreeBvh(const NeutralSurfaceMesh& mesh,
                                      int rootNodeIdx,
                                      const Eigen::Vector3d& localPt,
                                      double& ioBestDistSq,
                                      Eigen::Vector3d& ioBestQ,
                                      int& ioBestTri)
        {
            if (mesh.bvhNodes.empty() || mesh.triangles.empty()
                || rootNodeIdx < 0 || static_cast<std::size_t>(rootNodeIdx) >= mesh.bvhNodes.size())
            {
                return;
            }

            auto pointBoxDistSq = [](const Eigen::Vector3d& p, const Eigen::Vector3d& lo, const Eigen::Vector3d& hi) {
                double d2 = 0.0;
                for (int k = 0; k < 3; ++k)
                {
                    if (p[k] < lo[k]) { const double d = lo[k] - p[k]; d2 += d * d; }
                    else if (p[k] > hi[k]) { const double d = p[k] - hi[k]; d2 += d * d; }
                }
                return d2;
            };

            int stackInline[128];
            int stackSize = 0;
            std::vector<int> stackOverflow;
            auto pushNode = [&](int idx) {
                if (stackOverflow.empty())
                {
                    if (stackSize < 128) { stackInline[stackSize++] = idx; return; }
                    stackOverflow.assign(stackInline, stackInline + stackSize);
                }
                stackOverflow.push_back(idx);
            };
            auto popNode = [&]() -> int {
                if (!stackOverflow.empty()) { const int v = stackOverflow.back(); stackOverflow.pop_back(); return v; }
                return stackInline[--stackSize];
            };
            auto hasNodes = [&]() -> bool { return !stackOverflow.empty() || stackSize > 0; };

            pushNode(rootNodeIdx);
            while (hasNodes())
            {
                const int idx = popNode();
                const ClearanceBvhNode& node = mesh.bvhNodes[static_cast<std::size_t>(idx)];
                if (pointBoxDistSq(localPt, node.aabbMin, node.aabbMax) > ioBestDistSq)
                    continue;

                if (node.primCount > 0)
                {
                    for (int i = 0; i < node.primCount; ++i)
                    {
                        const int tIdx = mesh.primIndices[static_cast<std::size_t>(node.startPrim + i)];
                        const auto& t = mesh.triangles[static_cast<std::size_t>(tIdx)];
                        const Eigen::Vector3d q = MotionClearanceInspector::closestPointOnTriangle(
                            localPt,
                            mesh.vertices[static_cast<std::size_t>(t[0])],
                            mesh.vertices[static_cast<std::size_t>(t[1])],
                            mesh.vertices[static_cast<std::size_t>(t[2])]);
                        const double d2 = (localPt - q).squaredNorm();
                        if (d2 < ioBestDistSq)
                        {
                            ioBestDistSq = d2;
                            ioBestQ = q;
                            ioBestTri = tIdx;
                        }
                    }
                }
                else
                {
                    const int lc = node.leftChild;
                    const int rc = node.rightChild;
                    if (lc >= 0 && rc >= 0)
                    {
                        const double dl = pointBoxDistSq(localPt,
                            mesh.bvhNodes[static_cast<std::size_t>(lc)].aabbMin,
                            mesh.bvhNodes[static_cast<std::size_t>(lc)].aabbMax);
                        const double dr = pointBoxDistSq(localPt,
                            mesh.bvhNodes[static_cast<std::size_t>(rc)].aabbMin,
                            mesh.bvhNodes[static_cast<std::size_t>(rc)].aabbMax);
                        if (dl < dr)
                        {
                            if (dr <= ioBestDistSq) pushNode(rc);
                            if (dl <= ioBestDistSq) pushNode(lc);
                        }
                        else
                        {
                            if (dl <= ioBestDistSq) pushNode(lc);
                            if (dr <= ioBestDistSq) pushNode(rc);
                        }
                    }
                    else if (lc >= 0) pushNode(lc);
                    else if (rc >= 0) pushNode(rc);
                }
            }
        }

        double closestPointOnSelectedSolidsBvh(const NeutralSurfaceMesh& mesh,
                                               const std::vector<int>& solidBoundIndices,
                                               const Eigen::Vector3d& localPt,
                                               Eigen::Vector3d& outClosest,
                                               int* outTriIdx = nullptr)
        {
            if (mesh.bvhNodes.empty() || mesh.triangles.empty())
            {
                outClosest = localPt;
                if (outTriIdx) *outTriIdx = -1;
                return std::numeric_limits<double>::infinity();
            }

            double bestDistSq = std::numeric_limits<double>::infinity();
            Eigen::Vector3d bestQ = mesh.vertices.front();
            int bestTri = -1;

            bool usedSubtrees = false;
            for (int sbIdx : solidBoundIndices)
            {
                if (sbIdx >= 0 && static_cast<std::size_t>(sbIdx) < mesh.solidBounds.size())
                {
                    const int root = mesh.solidBounds[static_cast<std::size_t>(sbIdx)].bvhRoot;
                    if (root >= 0)
                    {
                        closestPointOnSubtreeBvh(mesh, root, localPt, bestDistSq, bestQ, bestTri);
                        usedSubtrees = true;
                    }
                }
            }
            if (!usedSubtrees)
                closestPointOnSubtreeBvh(mesh, 0, localPt, bestDistSq, bestQ, bestTri);

            outClosest = bestQ;
            if (outTriIdx) *outTriIdx = bestTri;
            return std::sqrt(bestDistSq);
        }

        // 查询局部点到网格 BVH 的精确最短表面距离及最近点
        double closestPointOnLocalMeshBvh(const NeutralSurfaceMesh& mesh,
                                          const Eigen::Vector3d& localPt,
                                          Eigen::Vector3d& outClosest,
                                          int* outTriIdx = nullptr)
        {
            if (mesh.bvhNodes.empty() || mesh.triangles.empty())
            {
                outClosest = localPt;
                if (outTriIdx) *outTriIdx = -1;
                return std::numeric_limits<double>::infinity();
            }
            double bestDistSq = std::numeric_limits<double>::infinity();
            Eigen::Vector3d bestQ = mesh.vertices.front();
            int bestTri = -1;
            closestPointOnSubtreeBvh(mesh, 0, localPt, bestDistSq, bestQ, bestTri);
            outClosest = bestQ;
            if (outTriIdx) *outTriIdx = bestTri;
            return std::sqrt(bestDistSq);
        }

        // 结合几何引擎修剪域判定（classifyUVInFace + 可选修剪边最近点）在曲面上求精确最近点
        bool projectPointOntoTrimmedFace(GeoServer::mGeoEngineHandle* engine,
                                         int faceId,
                                         const Eigen::Vector3d& queryPt,
                                         Eigen::Vector3d& outNearest,
                                         double& outDist,
                                         bool allowEdgeFallback = true)
        {
            if (!engine || faceId <= 0)
                return false;
            try
            {
                const EventDispatcher::mGeoObjectRef faceRef(GeoNeutralData::GN_ShapeType::Face, faceId);
                const GeoNeutralData::GN_Point gnPt = toGnPoint(queryPt);
                const auto proj = engine->projectPointOnSurface(faceRef, gnPt);
                if (proj.ok && proj.distance >= 0.0)
                {
                    const auto uvCls = engine->classifyUVInFace(faceRef, proj.u, proj.v);
                    if (uvCls == EventDispatcher::mGeoClassification::In
                        || uvCls == EventDispatcher::mGeoClassification::On)
                    {
                        outNearest = toEigenVec(proj.nearest);
                        outDist = (queryPt - outNearest).norm();
                        return std::isfinite(outDist);
                    }
                }

                if (!allowEdgeFallback)
                    return false;

                // 投影落在修剪边界之外且边数紧凑时，沿该面的修剪边界边搜索最近点
                const auto edges = engine->subShapes(faceRef, GeoNeutralData::GN_ShapeType::Edge);
                if (edges.size() > 12)
                    return false;
                double bestD2 = std::numeric_limits<double>::infinity();
                Eigen::Vector3d bestPt = queryPt;
                for (const auto& edgeRef : edges)
                {
                    if (!edgeRef.isValid())
                        continue;
                    const GeoNeutralData::GN_Point ep = engine->nearestPointOnEdge(edgeRef, gnPt);
                    const Eigen::Vector3d cand = toEigenVec(ep);
                    if (!cand.allFinite())
                        continue;
                    const double d2 = (queryPt - cand).squaredNorm();
                    if (d2 < bestD2)
                    {
                        bestD2 = d2;
                        bestPt = cand;
                    }
                }
                if (std::isfinite(bestD2))
                {
                    outNearest = bestPt;
                    outDist = std::sqrt(bestD2);
                    return true;
                }
            }
            catch (...)
            {
            }
            return false;
        }

        bool pointInSolidLocalBound(const NeutralSurfaceMesh& mesh, int solidId, const Eigen::Vector3d& pt, double pad = 1e-3)
        {
            for (const auto& sb : mesh.solidBounds)
            {
                if (sb.solidId == solidId)
                {
                    return (pt.array() >= sb.aabbMin.array() - pad).all()
                        && (pt.array() <= sb.aabbMax.array() + pad).all();
                }
            }
            return true;
        }

        // 结合子实体 AABB 裁剪与几何引擎 classifyPointInSolid 核验局部点是否严格在实体内部
        bool classifyPointInBodySolids(GeoServer::mGeoEngineHandle* engine,
                                       const NeutralSurfaceMesh& mesh,
                                       const Eigen::Vector3d& localPt,
                                       int preferredSolidId = -1)
        {
            for (int k = 0; k < 3; ++k)
            {
                if (localPt[k] < mesh.localAabbMin[k] - 1e-4 || localPt[k] > mesh.localAabbMax[k] + 1e-4)
                    return false;
            }

            // 先用常驻局部 BVH 射线投票快速排除外部点（微秒级），避免对复杂多实体每帧调用重型 B-Rep 内外分类
            if (!isPointInsideLocalMesh(mesh, localPt))
                return false;

            if (engine && !mesh.geoSolidIds.empty() && mesh.triangles.size() <= 400)
            {
                try
                {
                    const GeoNeutralData::GN_Point gnPt = toGnPoint(localPt);
                    if (isRealOccSolidId(preferredSolidId))
                    {
                        if (!pointInSolidLocalBound(mesh, preferredSolidId, localPt))
                            return false;
                        const EventDispatcher::mGeoObjectRef sRef(GeoNeutralData::GN_ShapeType::Solid, preferredSolidId);
                        const auto cls = engine->classifyPointInSolid(sRef, gnPt, 1e-5);
                        return cls == EventDispatcher::mGeoClassification::In;
                    }
                    if (mesh.geoSolidIds.size() <= 4)
                    {
                        for (int sid : mesh.geoSolidIds)
                        {
                            if (!isRealOccSolidId(sid) || !pointInSolidLocalBound(mesh, sid, localPt))
                                continue;
                            const EventDispatcher::mGeoObjectRef sRef(GeoNeutralData::GN_ShapeType::Solid, sid);
                            const auto cls = engine->classifyPointInSolid(sRef, gnPt, 1e-5);
                            if (cls == EventDispatcher::mGeoClassification::In)
                                return true;
                        }
                        return false;
                    }
                }
                catch (...)
                {
                }
            }
            return true;
        }

        // 在指定子 BVH 根节点下收集与给定局部包围盒重叠的三角形索引
        void collectTrianglesInAabbSubtree(const NeutralSurfaceMesh& mesh,
                                           int rootNodeIdx,
                                           const Eigen::Vector3d& boxMin,
                                           const Eigen::Vector3d& boxMax,
                                           std::vector<int>& ioTriIndices)
        {
            if (mesh.bvhNodes.empty() || rootNodeIdx < 0
                || static_cast<std::size_t>(rootNodeIdx) >= mesh.bvhNodes.size())
            {
                return;
            }

            int stackInline[128];
            int stackSize = 0;
            std::vector<int> stackOverflow;
            auto pushNode = [&](int idx) {
                if (stackOverflow.empty())
                {
                    if (stackSize < 128) { stackInline[stackSize++] = idx; return; }
                    stackOverflow.assign(stackInline, stackInline + stackSize);
                }
                stackOverflow.push_back(idx);
            };
            auto popNode = [&]() -> int {
                if (!stackOverflow.empty()) { const int v = stackOverflow.back(); stackOverflow.pop_back(); return v; }
                return stackInline[--stackSize];
            };
            auto hasNodes = [&]() -> bool { return !stackOverflow.empty() || stackSize > 0; };

            pushNode(rootNodeIdx);
            while (hasNodes())
            {
                const int nIdx = popNode();
                const ClearanceBvhNode& node = mesh.bvhNodes[static_cast<std::size_t>(nIdx)];
                if (aabbGapSq(node.aabbMin, node.aabbMax, boxMin, boxMax) > 0.0)
                    continue;
                if (node.primCount > 0)
                {
                    for (int i = 0; i < node.primCount; ++i)
                    {
                        const int tIdx = mesh.primIndices[static_cast<std::size_t>(node.startPrim + i)];
                        const auto& t = mesh.triangles[static_cast<std::size_t>(tIdx)];
                        const Eigen::Vector3d& v0 = mesh.vertices[static_cast<std::size_t>(t[0])];
                        const Eigen::Vector3d& v1 = mesh.vertices[static_cast<std::size_t>(t[1])];
                        const Eigen::Vector3d& v2 = mesh.vertices[static_cast<std::size_t>(t[2])];
                        const Eigen::Vector3d tmin = v0.cwiseMin(v1).cwiseMin(v2);
                        const Eigen::Vector3d tmax = v0.cwiseMax(v1).cwiseMax(v2);
                        if (aabbGapSq(tmin, tmax, boxMin, boxMax) <= 0.0)
                            ioTriIndices.push_back(tIdx);
                    }
                }
                else
                {
                    if (node.leftChild >= 0) pushNode(node.leftChild);
                    if (node.rightChild >= 0) pushNode(node.rightChild);
                }
            }
        }

        // 收集网格中与给定局部包围盒重叠的三角形索引
        void collectTrianglesInAabb(const NeutralSurfaceMesh& mesh,
                                    const Eigen::Vector3d& boxMin,
                                    const Eigen::Vector3d& boxMax,
                                    std::vector<int>& outTriIndices)
        {
            outTriIndices.clear();
            collectTrianglesInAabbSubtree(mesh, 0, boxMin, boxMax, outTriIndices);
        }

        void collectTrianglesInAabbForSolids(const NeutralSurfaceMesh& mesh,
                                             const std::vector<int>& solidBoundIndices,
                                             const Eigen::Vector3d& boxMin,
                                             const Eigen::Vector3d& boxMax,
                                             std::vector<int>& outTriIndices)
        {
            outTriIndices.clear();
            bool usedSubtree = false;
            for (int sbIdx : solidBoundIndices)
            {
                if (sbIdx >= 0 && static_cast<std::size_t>(sbIdx) < mesh.solidBounds.size())
                {
                    const auto& sb = mesh.solidBounds[static_cast<std::size_t>(sbIdx)];
                    if (sb.bvhRoot >= 0)
                    {
                        if (aabbGapSq(sb.aabbMin, sb.aabbMax, boxMin, boxMax) <= 0.0)
                            collectTrianglesInAabbSubtree(mesh, sb.bvhRoot, boxMin, boxMax, outTriIndices);
                        usedSubtree = true;
                    }
                }
            }
            if (!usedSubtree)
                collectTrianglesInAabbSubtree(mesh, 0, boxMin, boxMax, outTriIndices);
        }

        // 求线段 p->q 与网格首次相交点（用于精确裁剪穿过相交边界的三角片）
        Eigen::Vector3d findSegmentMeshCrossing(const NeutralSurfaceMesh& oppMesh,
                                                const Eigen::Vector3d& pIn,
                                                const Eigen::Vector3d& pOut)
        {
            const Eigen::Vector3d dir = pOut - pIn;
            const double segLen = dir.norm();
            if (segLen <= 1e-9 || oppMesh.bvhNodes.empty())
                return 0.5 * (pIn + pOut);

            const Eigen::Vector3d unitDir = dir / segLen;
            Eigen::Vector3d invDir;
            for (int k = 0; k < 3; ++k)
                invDir[k] = (std::abs(unitDir[k]) > 1e-15) ? (1.0 / unitDir[k]) : 1e15;

            double bestT = segLen * 0.5;
            bool foundHit = false;

            std::vector<int> stack;
            stack.reserve(48);
            stack.push_back(0);
            while (!stack.empty())
            {
                const int nIdx = stack.back();
                stack.pop_back();
                const ClearanceBvhNode& node = oppMesh.bvhNodes[static_cast<std::size_t>(nIdx)];
                if (!rayHitsAabb(pIn, invDir, node.aabbMin, node.aabbMax, segLen))
                    continue;
                if (node.primCount > 0)
                {
                    for (int i = 0; i < node.primCount; ++i)
                    {
                        const int tIdx = oppMesh.primIndices[static_cast<std::size_t>(node.startPrim + i)];
                        const auto& t = oppMesh.triangles[static_cast<std::size_t>(tIdx)];
                        double hitT = 0.0;
                        if (rayIntersectsTriangle(pIn, unitDir,
                                                  oppMesh.vertices[static_cast<std::size_t>(t[0])],
                                                  oppMesh.vertices[static_cast<std::size_t>(t[1])],
                                                  oppMesh.vertices[static_cast<std::size_t>(t[2])],
                                                  hitT))
                        {
                            if (hitT >= 0.0 && hitT <= segLen && (!foundHit || hitT < bestT))
                            {
                                bestT = hitT;
                                foundHit = true;
                            }
                        }
                    }
                }
                else
                {
                    if (node.leftChild >= 0) stack.push_back(node.leftChild);
                    if (node.rightChild >= 0) stack.push_back(node.rightChild);
                }
            }
            return pIn + unitDir * std::clamp(bestT, 0.0, segLen);
        }

        // 将单个在对方局部系下的三角形按对方实体内部区域自适应裁剪，追加位于内部的三角片
        void clipTriangleAgainstLocalMesh(
            const Eigen::Vector3d& v0,
            const Eigen::Vector3d& v1,
            const Eigen::Vector3d& v2,
            bool straddlesSurface,
            const Eigen::Vector3d& overlapMin,
            const Eigen::Vector3d& overlapMax,
            const NeutralSurfaceMesh& oppMesh,
            std::vector<std::array<Eigen::Vector3d, 3>>& outKeptTrisInOppFrame,
            std::vector<Eigen::Vector3d>& outSubmergedPointsInOppFrame,
            int maxSubdivDepth = 2)
        {
            auto clipRec = [&](auto& self,
                               const Eigen::Vector3d& a,
                               const Eigen::Vector3d& b,
                               const Eigen::Vector3d& c,
                               bool mayStraddle,
                               int depth) -> void {
                const Eigen::Vector3d tmin = a.cwiseMin(b).cwiseMin(c);
                const Eigen::Vector3d tmax = a.cwiseMax(b).cwiseMax(c);
                if ((tmax.array() < overlapMin.array() - 1e-3).any()
                    || (tmin.array() > overlapMax.array() + 1e-3).any())
                {
                    return;
                }

                const bool inA = isPointInsideLocalMesh(oppMesh, a);
                const bool inB = isPointInsideLocalMesh(oppMesh, b);
                const bool inC = isPointInsideLocalMesh(oppMesh, c);
                const Eigen::Vector3d mid = (a + b + c) / 3.0;
                const bool inMid = isPointInsideLocalMesh(oppMesh, mid);

                if (inA) outSubmergedPointsInOppFrame.push_back(a);
                if (inB) outSubmergedPointsInOppFrame.push_back(b);
                if (inC) outSubmergedPointsInOppFrame.push_back(c);
                if (inMid) outSubmergedPointsInOppFrame.push_back(mid);

                const int inCount = (inA ? 1 : 0) + (inB ? 1 : 0) + (inC ? 1 : 0);
                if (!mayStraddle)
                {
                    if (inCount == 3 && inMid)
                    {
                        outKeptTrisInOppFrame.push_back({a, b, c});
                        return;
                    }
                    if (inCount == 0 && !inMid)
                    {
                        return;
                    }
                }

                if (depth < maxSubdivDepth)
                {
                    const Eigen::Vector3d m01 = 0.5 * (a + b);
                    const Eigen::Vector3d m12 = 0.5 * (b + c);
                    const Eigen::Vector3d m20 = 0.5 * (c + a);
                    self(self, a, m01, m20, mayStraddle, depth + 1);
                    self(self, m01, b, m12, mayStraddle, depth + 1);
                    self(self, m20, m12, c, mayStraddle, depth + 1);
                    self(self, m01, m12, m20, mayStraddle, depth + 1);
                    return;
                }

                if (inCount == 3)
                {
                    outKeptTrisInOppFrame.push_back({a, b, c});
                    return;
                }
                if (inCount == 0)
                {
                    if (inMid)
                        outKeptTrisInOppFrame.push_back({a, b, c});
                    return;
                }

                const Eigen::Vector3d pts[3] = {a, b, c};
                const bool ins[3] = {inA, inB, inC};
                if (inCount == 1)
                {
                    const int idxIn = ins[0] ? 0 : (ins[1] ? 1 : 2);
                    const int idx1 = (idxIn + 1) % 3;
                    const int idx2 = (idxIn + 2) % 3;
                    const Eigen::Vector3d c1 = findSegmentMeshCrossing(oppMesh, pts[idxIn], pts[idx1]);
                    const Eigen::Vector3d c2 = findSegmentMeshCrossing(oppMesh, pts[idxIn], pts[idx2]);
                    outKeptTrisInOppFrame.push_back({pts[idxIn], c1, c2});
                }
                else // inCount == 2
                {
                    const int idxOut = !ins[0] ? 0 : (!ins[1] ? 1 : 2);
                    const int idx1 = (idxOut + 1) % 3;
                    const int idx2 = (idxOut + 2) % 3;
                    const Eigen::Vector3d c1 = findSegmentMeshCrossing(oppMesh, pts[idx1], pts[idxOut]);
                    const Eigen::Vector3d c2 = findSegmentMeshCrossing(oppMesh, pts[idx2], pts[idxOut]);
                    outKeptTrisInOppFrame.push_back({pts[idx1], pts[idx2], c2});
                    outKeptTrisInOppFrame.push_back({pts[idx1], c2, c1});
                }
            };

            clipRec(clipRec, v0, v1, v2, straddlesSurface, 0);
        }

        double computeOrientedClosedVolumeMm3(const QVector<QVector3D>& worldTriVerts)
        {
            if (worldTriVerts.size() < 12)
                return 0.0;
            Eigen::Vector3d refPt = Eigen::Vector3d::Zero();
            for (const QVector3D& v : worldTriVerts)
                refPt += Eigen::Vector3d(v.x(), v.y(), v.z());
            refPt /= static_cast<double>(worldTriVerts.size());

            double vol6 = 0.0;
            for (int i = 0; i + 2 < worldTriVerts.size(); i += 3)
            {
                const Eigen::Vector3d a(worldTriVerts[i].x() - refPt.x(),
                                        worldTriVerts[i].y() - refPt.y(),
                                        worldTriVerts[i].z() - refPt.z());
                const Eigen::Vector3d b(worldTriVerts[i + 1].x() - refPt.x(),
                                        worldTriVerts[i + 1].y() - refPt.y(),
                                        worldTriVerts[i + 1].z() - refPt.z());
                const Eigen::Vector3d c(worldTriVerts[i + 2].x() - refPt.x(),
                                        worldTriVerts[i + 2].y() - refPt.y(),
                                        worldTriVerts[i + 2].z() - refPt.z());
                vol6 += a.dot(b.cross(c));
            }
            return std::abs(vol6) / 6.0;
        }
    } // namespace

    void NeutralSurfaceMesh::updateBounds()
    {
        solidBounds.clear();
        if (vertices.empty())
        {
            localAabbMin.setZero();
            localAabbMax.setZero();
            obb = OrientedBoxBound{};
            return;
        }
        localAabbMin = vertices.front();
        localAabbMax = vertices.front();
        for (const auto& v : vertices)
        {
            localAabbMin = localAabbMin.cwiseMin(v);
            localAabbMax = localAabbMax.cwiseMax(v);
        }

        // 统计各中性实体（或单实体默认组 0）的局部紧致包围盒与拓扑闭合性，阻断开放蒙皮伪内点
        if (!triangles.empty())
        {
            struct SolidBuildAcc
            {
                Eigen::Vector3d bmin = Eigen::Vector3d::Constant(1e300);
                Eigen::Vector3d bmax = Eigen::Vector3d::Constant(-1e300);
                int triCount = 0;
                int sampleVertIdx = -1;
                std::unordered_map<std::uint64_t, int> edgeUseCount;
            };

            // 使用 0.02 mm 容差哈希量化顶点键用于闭合边共享统计（O(N) 无红黑树分配），兼容 STEP 面缝微公差
            std::vector<int> coarseVertId(vertices.size(), 0);
            {
                std::unordered_map<QuantizedVertKey, int, QuantizedVertKeyHash> cMap;
                cMap.reserve(vertices.size());
                for (std::size_t vi = 0; vi < vertices.size(); ++vi)
                {
                    const auto& v = vertices[vi];
                    const QuantizedVertKey key{
                        std::llround(v.x() * 50.0),
                        std::llround(v.y() * 50.0),
                        std::llround(v.z() * 50.0)
                    };
                    const auto ins = cMap.emplace(key, static_cast<int>(cMap.size()));
                    coarseVertId[vi] = ins.first->second;
                }
            }

            std::map<int, SolidBuildAcc> sbMap;
            for (std::size_t ti = 0; ti < triangles.size(); ++ti)
            {
                const int sid = (ti < triangleSolidIds.size() && triangleSolidIds[ti] > 0)
                    ? triangleSolidIds[ti] : 0;
                const auto& tri = triangles[ti];
                const Eigen::Vector3d& p0 = vertices[static_cast<std::size_t>(tri[0])];
                const Eigen::Vector3d& p1 = vertices[static_cast<std::size_t>(tri[1])];
                const Eigen::Vector3d& p2 = vertices[static_cast<std::size_t>(tri[2])];

                auto& acc = sbMap[sid];
                if (acc.triCount == 0)
                {
                    acc.sampleVertIdx = tri[0];
                    acc.edgeUseCount.reserve(64);
                }
                acc.bmin = acc.bmin.cwiseMin(p0.cwiseMin(p1).cwiseMin(p2));
                acc.bmax = acc.bmax.cwiseMax(p0.cwiseMax(p1).cwiseMax(p2));
                ++acc.triCount;

                const int c0 = coarseVertId[static_cast<std::size_t>(tri[0])];
                const int c1 = coarseVertId[static_cast<std::size_t>(tri[1])];
                const int c2 = coarseVertId[static_cast<std::size_t>(tri[2])];
                if (c0 != c1 && c1 != c2 && c2 != c0)
                {
                    ++acc.edgeUseCount[packUndirectedEdgeKey(c0, c1)];
                    ++acc.edgeUseCount[packUndirectedEdgeKey(c1, c2)];
                    ++acc.edgeUseCount[packUndirectedEdgeKey(c2, c0)];
                }
            }

            solidBounds.reserve(sbMap.size());
            const int defaultRoot = (!bvhNodes.empty() && sbMap.size() == 1) ? 0 : -1;
            for (const auto& kv : sbMap)
            {
                const auto& acc = kv.second;
                int boundaryEdges = 0;
                for (const auto& ekv : acc.edgeUseCount)
                {
                    if (ekv.second == 1)
                        ++boundaryEdges;
                }
                const double diag = (acc.bmax - acc.bmin).norm();
                // 严格闭合流形（boundaryEdges==0），或紧凑 CAD 实体（对角线<=3.5m 且面缝边界边<=4%）视为闭合实体
                const bool closed = (acc.triCount >= 4 && !acc.edgeUseCount.empty())
                                 && (boundaryEdges == 0
                                     || (diag <= 3500.0 && boundaryEdges * 25 <= static_cast<int>(acc.edgeUseCount.size())));
                solidBounds.push_back({kv.first, closed, acc.bmin, acc.bmax, defaultRoot, acc.triCount, acc.sampleVertIdx});
            }
        }

        // 计算主成分有向包围盒（OBB）
        Eigen::Vector3d mean = Eigen::Vector3d::Zero();
        for (const auto& v : vertices)
            mean += v;
        mean /= static_cast<double>(vertices.size());

        Eigen::Matrix3d cov = Eigen::Matrix3d::Zero();
        for (const auto& v : vertices)
        {
            const Eigen::Vector3d d = v - mean;
            cov += d * d.transpose();
        }
        cov /= static_cast<double>(std::max<std::size_t>(1, vertices.size()));

        Eigen::SelfAdjointEigenSolver<Eigen::Matrix3d> eig(cov);
        Eigen::Matrix3d axes = (eig.info() == Eigen::Success) ? eig.eigenvectors() : Eigen::Matrix3d::Identity();
        if (axes.determinant() < 0.0)
            axes.col(2) = -axes.col(2);

        Eigen::Vector3d projMin(1e300, 1e300, 1e300);
        Eigen::Vector3d projMax(-1e300, -1e300, -1e300);
        for (const auto& v : vertices)
        {
            const Eigen::Vector3d p = axes.transpose() * v;
            projMin = projMin.cwiseMin(p);
            projMax = projMax.cwiseMax(p);
        }
        const Eigen::Vector3d localMid = 0.5 * (projMin + projMax);
        obb.axes = axes;
        obb.center = axes * localMid;
        obb.halfExtents = 0.5 * (projMax - projMin);
        obb.valid = true;
    }

    void NeutralSurfaceMesh::buildSpatialAcceleration()
    {
        bvhNodes.clear();
        primIndices.clear();
        updateBounds();
        if (triangles.empty() || vertices.empty())
            return;

        const int nTris = static_cast<int>(triangles.size());
        primIndices.resize(static_cast<std::size_t>(nTris));

        std::vector<Eigen::Vector3d> centroids(static_cast<std::size_t>(nTris));
        std::vector<Eigen::Vector3d> triMin(static_cast<std::size_t>(nTris));
        std::vector<Eigen::Vector3d> triMax(static_cast<std::size_t>(nTris));
        for (int i = 0; i < nTris; ++i)
        {
            const auto& t = triangles[static_cast<std::size_t>(i)];
            const Eigen::Vector3d& v0 = vertices[static_cast<std::size_t>(t[0])];
            const Eigen::Vector3d& v1 = vertices[static_cast<std::size_t>(t[1])];
            const Eigen::Vector3d& v2 = vertices[static_cast<std::size_t>(t[2])];
            centroids[static_cast<std::size_t>(i)] = (v0 + v1 + v2) / 3.0;
            triMin[static_cast<std::size_t>(i)] = v0.cwiseMin(v1).cwiseMin(v2);
            triMax[static_cast<std::size_t>(i)] = v0.cwiseMax(v1).cwiseMax(v2);
        }

        bvhNodes.reserve(static_cast<std::size_t>(2 * nTris + solidBounds.size() * 2 + 4));
        constexpr int kMaxLeafPrims = 6;

        auto buildTriRecursive = [&](auto& self, int begin, int end, int ownerSlot) -> int {
            const int nodeIdx = static_cast<int>(bvhNodes.size());
            bvhNodes.push_back(ClearanceBvhNode{});
            bvhNodes[static_cast<std::size_t>(nodeIdx)].ownerSolidSlot = ownerSlot;

            Eigen::Vector3d bmin(1e300, 1e300, 1e300);
            Eigen::Vector3d bmax(-1e300, -1e300, -1e300);
            Eigen::Vector3d cmin(1e300, 1e300, 1e300);
            Eigen::Vector3d cmax(-1e300, -1e300, -1e300);
            for (int i = begin; i < end; ++i)
            {
                const std::size_t pid = static_cast<std::size_t>(primIndices[static_cast<std::size_t>(i)]);
                bmin = bmin.cwiseMin(triMin[pid]);
                bmax = bmax.cwiseMax(triMax[pid]);
                cmin = cmin.cwiseMin(centroids[pid]);
                cmax = cmax.cwiseMax(centroids[pid]);
            }

            bvhNodes[static_cast<std::size_t>(nodeIdx)].aabbMin = bmin;
            bvhNodes[static_cast<std::size_t>(nodeIdx)].aabbMax = bmax;

            const int count = end - begin;
            if (count <= kMaxLeafPrims)
            {
                bvhNodes[static_cast<std::size_t>(nodeIdx)].startPrim = begin;
                bvhNodes[static_cast<std::size_t>(nodeIdx)].primCount = count;
                return nodeIdx;
            }

            int splitAxis = 0;
            (cmax - cmin).maxCoeff(&splitAxis);
            const int mid = begin + count / 2;
            if (cmax[splitAxis] - cmin[splitAxis] > 1e-12)
            {
                std::nth_element(
                    primIndices.begin() + begin,
                    primIndices.begin() + mid,
                    primIndices.begin() + end,
                    [&](int lhs, int rhs) {
                        return centroids[static_cast<std::size_t>(lhs)][splitAxis]
                             < centroids[static_cast<std::size_t>(rhs)][splitAxis];
                    });
            }

            const int left = self(self, begin, mid, ownerSlot);
            const int right = self(self, mid, end, ownerSlot);
            bvhNodes[static_cast<std::size_t>(nodeIdx)].leftChild = left;
            bvhNodes[static_cast<std::size_t>(nodeIdx)].rightChild = right;
            return nodeIdx;
        };

        // 单子实体直接构建单层三角网 BVH；多子实体总成按“顶层子实体层次树 + 底层独立子实体三角网树”构建双层 BVH，
        // 既保持 bvhNodes[0] 为全总成根节点且父下标恒小于子下标（兼容 O(N) 变形重拟合），又令各子实体拥有专属子 BVH 根节点
        if (solidBounds.size() <= 1)
        {
            std::iota(primIndices.begin(), primIndices.end(), 0);
            const int ownerSlot = solidBounds.empty() ? -1 : 0;
            const int root = buildTriRecursive(buildTriRecursive, 0, nTris, ownerSlot);
            if (!solidBounds.empty())
                solidBounds[0].bvhRoot = root;
            return;
        }

        const int nSolids = static_cast<int>(solidBounds.size());
        std::unordered_map<int, int> sidToSlot;
        sidToSlot.reserve(static_cast<std::size_t>(nSolids * 2));
        for (int s = 0; s < nSolids; ++s)
            sidToSlot[solidBounds[static_cast<std::size_t>(s)].solidId] = s;

        std::vector<int> solidCounts(static_cast<std::size_t>(nSolids), 0);
        std::vector<int> triSlot(static_cast<std::size_t>(nTris), 0);
        for (int ti = 0; ti < nTris; ++ti)
        {
            const int sid = (static_cast<std::size_t>(ti) < triangleSolidIds.size()
                          && triangleSolidIds[static_cast<std::size_t>(ti)] > 0)
                ? triangleSolidIds[static_cast<std::size_t>(ti)] : 0;
            const auto it = sidToSlot.find(sid);
            const int slot = (it != sidToSlot.end()) ? it->second : 0;
            triSlot[static_cast<std::size_t>(ti)] = slot;
            ++solidCounts[static_cast<std::size_t>(slot)];
        }

        std::vector<int> solidBegin(static_cast<std::size_t>(nSolids), 0);
        std::vector<int> solidEnd(static_cast<std::size_t>(nSolids), 0);
        int running = 0;
        for (int s = 0; s < nSolids; ++s)
        {
            solidBegin[static_cast<std::size_t>(s)] = running;
            running += solidCounts[static_cast<std::size_t>(s)];
            solidEnd[static_cast<std::size_t>(s)] = running;
        }
        std::vector<int> writeCursor = solidBegin;
        for (int ti = 0; ti < nTris; ++ti)
        {
            const int slot = triSlot[static_cast<std::size_t>(ti)];
            primIndices[static_cast<std::size_t>(writeCursor[static_cast<std::size_t>(slot)]++)] = ti;
        }

        std::vector<int> activeSolidOrder;
        activeSolidOrder.reserve(static_cast<std::size_t>(nSolids));
        for (int s = 0; s < nSolids; ++s)
        {
            if (solidEnd[static_cast<std::size_t>(s)] > solidBegin[static_cast<std::size_t>(s)])
                activeSolidOrder.push_back(s);
        }

        if (activeSolidOrder.empty())
        {
            std::iota(primIndices.begin(), primIndices.end(), 0);
            buildTriRecursive(buildTriRecursive, 0, nTris, -1);
            return;
        }

        auto buildSolidHierarchy = [&](auto& self, int sLo, int sHi) -> int {
            const int sCount = sHi - sLo;
            if (sCount == 1)
            {
                const int s = activeSolidOrder[static_cast<std::size_t>(sLo)];
                const int subRoot = buildTriRecursive(
                    buildTriRecursive,
                    solidBegin[static_cast<std::size_t>(s)],
                    solidEnd[static_cast<std::size_t>(s)],
                    s);
                solidBounds[static_cast<std::size_t>(s)].bvhRoot = subRoot;
                return subRoot;
            }

            const int nodeIdx = static_cast<int>(bvhNodes.size());
            bvhNodes.push_back(ClearanceBvhNode{});

            Eigen::Vector3d bmin(1e300, 1e300, 1e300);
            Eigen::Vector3d bmax(-1e300, -1e300, -1e300);
            Eigen::Vector3d cmin(1e300, 1e300, 1e300);
            Eigen::Vector3d cmax(-1e300, -1e300, -1e300);
            for (int k = sLo; k < sHi; ++k)
            {
                const auto& sb = solidBounds[static_cast<std::size_t>(activeSolidOrder[static_cast<std::size_t>(k)])];
                bmin = bmin.cwiseMin(sb.aabbMin);
                bmax = bmax.cwiseMax(sb.aabbMax);
                const Eigen::Vector3d sc = 0.5 * (sb.aabbMin + sb.aabbMax);
                cmin = cmin.cwiseMin(sc);
                cmax = cmax.cwiseMax(sc);
            }

            int splitAxis = 0;
            (cmax - cmin).maxCoeff(&splitAxis);
            const int sMid = sLo + sCount / 2;
            if (cmax[splitAxis] - cmin[splitAxis] > 1e-12)
            {
                std::nth_element(
                    activeSolidOrder.begin() + sLo,
                    activeSolidOrder.begin() + sMid,
                    activeSolidOrder.begin() + sHi,
                    [&](int lhs, int rhs) {
                        const auto& sl = solidBounds[static_cast<std::size_t>(lhs)];
                        const auto& sr = solidBounds[static_cast<std::size_t>(rhs)];
                        return (sl.aabbMin[splitAxis] + sl.aabbMax[splitAxis])
                             < (sr.aabbMin[splitAxis] + sr.aabbMax[splitAxis]);
                    });
            }

            const int left = self(self, sLo, sMid);
            const int right = self(self, sMid, sHi);
            bvhNodes[static_cast<std::size_t>(nodeIdx)].aabbMin = bmin;
            bvhNodes[static_cast<std::size_t>(nodeIdx)].aabbMax = bmax;
            bvhNodes[static_cast<std::size_t>(nodeIdx)].leftChild = left;
            bvhNodes[static_cast<std::size_t>(nodeIdx)].rightChild = right;
            return nodeIdx;
        };

        buildSolidHierarchy(buildSolidHierarchy, 0, static_cast<int>(activeSolidOrder.size()));
    }

    bool NeutralSurfaceMesh::refitDeformedVertices(const QVector<double>& worldNodeCoords)
    {
        if (vertices.empty() || static_cast<std::size_t>(worldNodeCoords.size()) != vertices.size() * 3)
            return false;

        const std::size_t nVerts = vertices.size();
        Eigen::Vector3d bmin(1e300, 1e300, 1e300);
        Eigen::Vector3d bmax(-1e300, -1e300, -1e300);
        Eigen::Vector3d mean = Eigen::Vector3d::Zero();

        for (std::size_t vi = 0; vi < nVerts; ++vi)
        {
            const Eigen::Vector3d p(
                worldNodeCoords[static_cast<int>(3 * vi)],
                worldNodeCoords[static_cast<int>(3 * vi + 1)],
                worldNodeCoords[static_cast<int>(3 * vi + 2)]);
            if (!p.allFinite())
                return false;
            vertices[vi] = p;
            bmin = bmin.cwiseMin(p);
            bmax = bmax.cwiseMax(p);
            mean += p;
        }
        localAabbMin = bmin;
        localAabbMax = bmax;
        mean /= static_cast<double>(nVerts);

        // 更新子实体局部包围盒（单子实体直接 O(1) 同步全局包围盒，多子实体复用已构建的子 BVH 根节点零遍历更新）
        if (solidBounds.size() == 1)
        {
            solidBounds[0].aabbMin = localAabbMin;
            solidBounds[0].aabbMax = localAabbMax;
        }

        // 快速重拟合紧致 OBB
        Eigen::Matrix3d cov = Eigen::Matrix3d::Zero();
        for (const auto& v : vertices)
        {
            const Eigen::Vector3d d = v - mean;
            cov += d * d.transpose();
        }
        cov /= static_cast<double>(nVerts);
        Eigen::SelfAdjointEigenSolver<Eigen::Matrix3d> eig(cov);
        Eigen::Matrix3d axes = (eig.info() == Eigen::Success) ? eig.eigenvectors() : Eigen::Matrix3d::Identity();
        if (axes.determinant() < 0.0)
            axes.col(2) = -axes.col(2);

        Eigen::Vector3d projMin(1e300, 1e300, 1e300);
        Eigen::Vector3d projMax(-1e300, -1e300, -1e300);
        for (const auto& v : vertices)
        {
            const Eigen::Vector3d p = axes.transpose() * v;
            projMin = projMin.cwiseMin(p);
            projMax = projMax.cwiseMax(p);
        }
        obb.axes = axes;
        obb.center = axes * (0.5 * (projMin + projMax));
        obb.halfExtents = 0.5 * (projMax - projMin);
        obb.valid = true;

        // 自底向上 O(N) 原地重拟合常驻 BVH 节点包围盒（父节点下标恒小于子节点下标）
        for (int ni = static_cast<int>(bvhNodes.size()) - 1; ni >= 0; --ni)
        {
            auto& node = bvhNodes[static_cast<std::size_t>(ni)];
            if (node.primCount > 0)
            {
                Eigen::Vector3d nMin(1e300, 1e300, 1e300);
                Eigen::Vector3d nMax(-1e300, -1e300, -1e300);
                for (int k = 0; k < node.primCount; ++k)
                {
                    const int tIdx = primIndices[static_cast<std::size_t>(node.startPrim + k)];
                    const auto& t = triangles[static_cast<std::size_t>(tIdx)];
                    const Eigen::Vector3d& v0 = vertices[static_cast<std::size_t>(t[0])];
                    const Eigen::Vector3d& v1 = vertices[static_cast<std::size_t>(t[1])];
                    const Eigen::Vector3d& v2 = vertices[static_cast<std::size_t>(t[2])];
                    nMin = nMin.cwiseMin(v0.cwiseMin(v1).cwiseMin(v2));
                    nMax = nMax.cwiseMax(v0.cwiseMax(v1).cwiseMax(v2));
                }
                node.aabbMin = nMin;
                node.aabbMax = nMax;
            }
            else
            {
                Eigen::Vector3d nMin(1e300, 1e300, 1e300);
                Eigen::Vector3d nMax(-1e300, -1e300, -1e300);
                if (node.leftChild >= 0 && static_cast<std::size_t>(node.leftChild) < bvhNodes.size())
                {
                    nMin = nMin.cwiseMin(bvhNodes[static_cast<std::size_t>(node.leftChild)].aabbMin);
                    nMax = nMax.cwiseMax(bvhNodes[static_cast<std::size_t>(node.leftChild)].aabbMax);
                }
                if (node.rightChild >= 0 && static_cast<std::size_t>(node.rightChild) < bvhNodes.size())
                {
                    nMin = nMin.cwiseMin(bvhNodes[static_cast<std::size_t>(node.rightChild)].aabbMin);
                    nMax = nMax.cwiseMax(bvhNodes[static_cast<std::size_t>(node.rightChild)].aabbMax);
                }
                node.aabbMin = nMin;
                node.aabbMax = nMax;
            }
        }
        if (solidBounds.size() > 1)
        {
            for (auto& sb : solidBounds)
            {
                if (sb.bvhRoot >= 0 && static_cast<std::size_t>(sb.bvhRoot) < bvhNodes.size())
                {
                    sb.aabbMin = bvhNodes[static_cast<std::size_t>(sb.bvhRoot)].aabbMin;
                    sb.aabbMax = bvhNodes[static_cast<std::size_t>(sb.bvhRoot)].aabbMax;
                }
            }
        }
        return true;
    }

    Eigen::Vector3d MotionClearanceInspector::closestPointOnTriangle(
        const Eigen::Vector3d& p,
        const Eigen::Vector3d& a,
        const Eigen::Vector3d& b,
        const Eigen::Vector3d& c)
    {
        const Eigen::Vector3d ab = b - a;
        const Eigen::Vector3d ac = c - a;
        const Eigen::Vector3d ap = p - a;
        const double d1 = ab.dot(ap);
        const double d2 = ac.dot(ap);
        if (d1 <= 0.0 && d2 <= 0.0)
            return a;

        const Eigen::Vector3d bp = p - b;
        const double d3 = ab.dot(bp);
        const double d4 = ac.dot(bp);
        if (d3 >= 0.0 && d4 <= d3)
            return b;

        const double vc = d1 * d4 - d3 * d2;
        if (vc <= 0.0 && d1 >= 0.0 && d3 <= 0.0)
            return a + (d1 / (d1 - d3)) * ab;

        const Eigen::Vector3d cp = p - c;
        const double d5 = ab.dot(cp);
        const double d6 = ac.dot(cp);
        if (d6 >= 0.0 && d5 <= d6)
            return c;

        const double vb = d5 * d2 - d1 * d6;
        if (vb <= 0.0 && d2 >= 0.0 && d6 <= 0.0)
            return a + (d2 / (d2 - d6)) * ac;

        const double va = d3 * d6 - d5 * d4;
        if (va <= 0.0 && (d4 - d3) >= 0.0 && (d5 - d6) >= 0.0)
            return b + ((d4 - d3) / ((d4 - d3) + (d5 - d6))) * (c - b);

        const double denomSum = va + vb + vc;
        if (std::abs(denomSum) <= kEps)
            return a;
        const double denom = 1.0 / denomSum;
        const double v = vb * denom;
        const double w = vc * denom;
        return a + ab * v + ac * w;
    }

    double MotionClearanceInspector::closestPointsSegmentSegment(
        const Eigen::Vector3d& p1,
        const Eigen::Vector3d& q1,
        const Eigen::Vector3d& p2,
        const Eigen::Vector3d& q2,
        Eigen::Vector3d& outC1,
        Eigen::Vector3d& outC2)
    {
        const Eigen::Vector3d d1 = q1 - p1;
        const Eigen::Vector3d d2 = q2 - p2;
        const Eigen::Vector3d r = p1 - p2;
        const double a = d1.squaredNorm();
        const double e = d2.squaredNorm();
        const double f = d2.dot(r);

        double s = 0.0;
        double t = 0.0;
        if (a <= kEps && e <= kEps)
        {
            outC1 = p1;
            outC2 = p2;
            return (outC1 - outC2).squaredNorm();
        }
        if (a <= kEps)
        {
            s = 0.0;
            t = std::clamp(f / e, 0.0, 1.0);
        }
        else
        {
            const double c = d1.dot(r);
            if (e <= kEps)
            {
                t = 0.0;
                s = std::clamp(-c / a, 0.0, 1.0);
            }
            else
            {
                const double b = d1.dot(d2);
                const double denom = a * e - b * b;
                if (denom != 0.0)
                    s = std::clamp((b * f - c * e) / denom, 0.0, 1.0);
                else
                    s = 0.0;

                t = (b * s + f) / e;
                if (t < 0.0)
                {
                    t = 0.0;
                    s = std::clamp(-c / a, 0.0, 1.0);
                }
                else if (t > 1.0)
                {
                    t = 1.0;
                    s = std::clamp((b - c) / a, 0.0, 1.0);
                }
            }
        }

        outC1 = p1 + d1 * s;
        outC2 = p2 + d2 * t;
        return (outC1 - outC2).squaredNorm();
    }

    double MotionClearanceInspector::closestPointsTriangleTriangle(
        const Eigen::Vector3d& a0,
        const Eigen::Vector3d& a1,
        const Eigen::Vector3d& a2,
        const Eigen::Vector3d& b0,
        const Eigen::Vector3d& b1,
        const Eigen::Vector3d& b2,
        Eigen::Vector3d& outPtA,
        Eigen::Vector3d& outPtB)
    {
        double bestD2 = std::numeric_limits<double>::infinity();
        outPtA = a0;
        outPtB = b0;

        const Eigen::Vector3d* triA[3] = {&a0, &a1, &a2};
        const Eigen::Vector3d* triB[3] = {&b0, &b1, &b2};

        // 1) A 的三个顶点投向三角形 B
        for (int i = 0; i < 3; ++i)
        {
            const Eigen::Vector3d q = closestPointOnTriangle(*triA[i], b0, b1, b2);
            const double d2 = (*triA[i] - q).squaredNorm();
            if (d2 < bestD2)
            {
                bestD2 = d2;
                outPtA = *triA[i];
                outPtB = q;
            }
        }
        // 2) B 的三个顶点投向三角形 A
        for (int j = 0; j < 3; ++j)
        {
            const Eigen::Vector3d q = closestPointOnTriangle(*triB[j], a0, a1, a2);
            const double d2 = (q - *triB[j]).squaredNorm();
            if (d2 < bestD2)
            {
                bestD2 = d2;
                outPtA = q;
                outPtB = *triB[j];
            }
        }
        // 3) 9 对空间边线段精确最近点（防止异面棱边极小间隙漏检）
        for (int i = 0; i < 3; ++i)
        {
            const Eigen::Vector3d& ea0 = *triA[i];
            const Eigen::Vector3d& ea1 = *triA[(i + 1) % 3];
            for (int j = 0; j < 3; ++j)
            {
                Eigen::Vector3d ca, cb;
                const double d2 = closestPointsSegmentSegment(
                    ea0, ea1, *triB[j], *triB[(j + 1) % 3], ca, cb);
                if (d2 < bestD2)
                {
                    bestD2 = d2;
                    outPtA = ca;
                    outPtB = cb;
                }
            }
        }
        return bestD2;
    }

    bool MotionClearanceInspector::trianglesIntersect(
        const Eigen::Vector3d& v0,
        const Eigen::Vector3d& v1,
        const Eigen::Vector3d& v2,
        const Eigen::Vector3d& u0,
        const Eigen::Vector3d& u1,
        const Eigen::Vector3d& u2,
        double& outPenetrationEst)
    {
        const Eigen::Vector3d n1 = (v1 - v0).cross(v2 - v0);
        const double n1Norm = n1.norm();
        if (n1Norm < kEps)
            return false;
        const double du0 = n1.dot(u0 - v0) / n1Norm;
        const double du1 = n1.dot(u1 - v0) / n1Norm;
        const double du2 = n1.dot(u2 - v0) / n1Norm;
        if ((du0 > 1e-6 && du1 > 1e-6 && du2 > 1e-6)
            || (du0 < -1e-6 && du1 < -1e-6 && du2 < -1e-6))
        {
            return false;
        }

        const Eigen::Vector3d n2 = (u1 - u0).cross(u2 - u0);
        const double n2Norm = n2.norm();
        if (n2Norm < kEps)
            return false;
        const double dv0 = n2.dot(v0 - u0) / n2Norm;
        const double dv1 = n2.dot(v1 - u0) / n2Norm;
        const double dv2 = n2.dot(v2 - u0) / n2Norm;
        if ((dv0 > 1e-6 && dv1 > 1e-6 && dv2 > 1e-6)
            || (dv0 < -1e-6 && dv1 < -1e-6 && dv2 < -1e-6))
        {
            return false;
        }

        auto segHitsTri = [](const Eigen::Vector3d& p,
                             const Eigen::Vector3d& q,
                             const Eigen::Vector3d& a,
                             const Eigen::Vector3d& b,
                             const Eigen::Vector3d& c) {
            const Eigen::Vector3d dir = q - p;
            const Eigen::Vector3d e1 = b - a;
            const Eigen::Vector3d e2 = c - a;
            const Eigen::Vector3d h = dir.cross(e2);
            const double det = e1.dot(h);
            if (std::abs(det) < 1e-12)
                return false;
            const double invDet = 1.0 / det;
            const Eigen::Vector3d s = p - a;
            const double u = invDet * s.dot(h);
            if (u < 0.0 || u > 1.0)
                return false;
            const Eigen::Vector3d qv = s.cross(e1);
            const double v = invDet * dir.dot(qv);
            if (v < 0.0 || u + v > 1.0)
                return false;
            const double t = invDet * e2.dot(qv);
            return t >= 0.0 && t <= 1.0;
        };

        const bool hit =
            segHitsTri(v0, v1, u0, u1, u2) || segHitsTri(v1, v2, u0, u1, u2) || segHitsTri(v2, v0, u0, u1, u2) ||
            segHitsTri(u0, u1, v0, v1, v2) || segHitsTri(u1, u2, v0, v1, v2) || segHitsTri(u2, u0, v0, v1, v2);
        if (hit)
        {
            outPenetrationEst = std::min(
                std::max({std::abs(du0), std::abs(du1), std::abs(du2)}),
                std::max({std::abs(dv0), std::abs(dv1), std::abs(dv2)}));
        }
        return hit;
    }

    double MotionClearanceInspector::obbDistanceLowerBound(
        const OrientedBoxBound& obbA,
        const Eigen::Isometry3d& poseA,
        const OrientedBoxBound& obbB,
        const Eigen::Isometry3d& poseB)
    {
        if (!obbA.valid || !obbB.valid)
            return 0.0;

        const Eigen::Matrix3d worldAxesA = poseA.linear() * obbA.axes;
        const Eigen::Matrix3d worldAxesB = poseB.linear() * obbB.axes;
        const Eigen::Vector3d worldCenterA = poseA * obbA.center;
        const Eigen::Vector3d worldCenterB = poseB * obbB.center;
        const Eigen::Vector3d delta = worldCenterB - worldCenterA;

        double maxAxisGap = 0.0;
        auto testAxis = [&](const Eigen::Vector3d& rawAxis) {
            const double norm = rawAxis.norm();
            if (norm <= 1e-10)
                return;
            const Eigen::Vector3d u = rawAxis / norm;
            const double rA = obbA.halfExtents.x() * std::abs(u.dot(worldAxesA.col(0)))
                            + obbA.halfExtents.y() * std::abs(u.dot(worldAxesA.col(1)))
                            + obbA.halfExtents.z() * std::abs(u.dot(worldAxesA.col(2)));
            const double rB = obbB.halfExtents.x() * std::abs(u.dot(worldAxesB.col(0)))
                            + obbB.halfExtents.y() * std::abs(u.dot(worldAxesB.col(1)))
                            + obbB.halfExtents.z() * std::abs(u.dot(worldAxesB.col(2)));
            const double gap = std::abs(delta.dot(u)) - (rA + rB);
            if (gap > maxAxisGap)
                maxAxisGap = gap;
        };

        for (int i = 0; i < 3; ++i) testAxis(worldAxesA.col(i));
        for (int j = 0; j < 3; ++j) testAxis(worldAxesB.col(j));
        for (int i = 0; i < 3; ++i)
            for (int j = 0; j < 3; ++j)
                testAxis(worldAxesA.col(i).cross(worldAxesB.col(j)));

        return std::max(0.0, maxAxisGap);
    }

    bool MotionClearanceInspector::extractBodySurfaceMesh(
        ModelData::mModelData* model,
        const MotionModelRecord& rec,
        int bodyId,
        NeutralSurfaceMesh& outMesh,
        QString* outError)
    {
        outMesh = NeutralSurfaceMesh{};
        outMesh.bodyId = bodyId;

        if (auto* b = rec.bodies.getData(bodyId))
            outMesh.bodyName = b->getName().trimmed();
        if (outMesh.bodyName.isEmpty())
            outMesh.bodyName = rec.extDoc.entity(QStringLiteral("bodies"), bodyId).value(QStringLiteral("name")).toString().trimmed();
        if (outMesh.bodyName.isEmpty())
            outMesh.bodyName = QStringLiteral("运动体_%1").arg(bodyId);

        std::set<int> partSet;
        if (model)
        {
            const auto proxy = mxMotionModel(model);
            const auto mapped = proxy->getMapRelationManager().getMapRelation<std::set<int>>(
                {MxFunctions::Physical_MotionBody, bodyId},
                MxFunctions::Physical_Part,
                MxFunctions::MapRelation_None);
            partSet.insert(mapped.begin(), mapped.end());
        }
        const auto refSet = MechMainWindow::mMotionRefMap::getSet(
            MxFunctions::Physical_MotionBody, bodyId, MxFunctions::Physical_Part);
        partSet.insert(refSet.begin(), refSet.end());
        for (int pid : rec.extDoc.bodyPartBindings.value(bodyId))
        {
            if (pid > 0)
                partSet.insert(pid);
        }
        outMesh.partIds.assign(partSet.begin(), partSet.end());

        // 优先命中进程内刚体网格与双层 BVH 缓存（部件集合与离散网格签名完全一致时 O(1) 零重提秒开）
        const int modelIdForCache = model ? model->getModelDataID() : -1;
        const std::uint64_t partSig = computePartDiscreteSignature(model, outMesh.partIds);
        if (model && partSig != 0 && !outMesh.partIds.empty())
        {
            std::lock_guard<std::mutex> lk(g_rigidMeshCacheMutex);
            for (const auto& entry : g_rigidMeshCache)
            {
                if (entry.modelPtr == model
                    && entry.modelId == modelIdForCache
                    && entry.bodyId == bodyId
                    && entry.discreteSignature == partSig
                    && entry.partIds == outMesh.partIds
                    && !entry.mesh.empty())
                {
                    const QString curName = outMesh.bodyName;
                    outMesh = entry.mesh;
                    if (!curName.isEmpty())
                        outMesh.bodyName = curName;
                    return true;
                }
            }
        }

        std::unordered_map<QuantizedVertKey, int, QuantizedVertKeyHash> welded;
        welded.reserve(4096);
        auto addVertex = [&](double x, double y, double z) -> int {
            const QuantizedVertKey key{
                std::llround(x * 1e5),
                std::llround(y * 1e5),
                std::llround(z * 1e5)
            };
            const auto ins = welded.emplace(key, static_cast<int>(outMesh.vertices.size()));
            if (ins.second)
                outMesh.vertices.emplace_back(x, y, z);
            return ins.first->second;
        };

        auto addWeldedIdxTriangle = [&](int ia, int ib, int ic, int faceId, int solidId) {
            if (ia < 0 || ib < 0 || ic < 0 || ia == ib || ib == ic || ic == ia)
                return;
            const Eigen::Vector3d& a = outMesh.vertices[static_cast<std::size_t>(ia)];
            const Eigen::Vector3d& b = outMesh.vertices[static_cast<std::size_t>(ib)];
            const Eigen::Vector3d& c = outMesh.vertices[static_cast<std::size_t>(ic)];
            if ((b - a).cross(c - a).squaredNorm() <= 1e-22)
                return;
            outMesh.triangles.push_back({ia, ib, ic});
            outMesh.triangleFaceIds.push_back(faceId);
            outMesh.triangleSolidIds.push_back(solidId);
        };

        auto addTriangle = [&](const GeoNeutralData::GN_Point& p0,
                               const GeoNeutralData::GN_Point& p1,
                               const GeoNeutralData::GN_Point& p2,
                               int faceId,
                               int solidId) {
            if (!std::isfinite(p0.x()) || !std::isfinite(p0.y()) || !std::isfinite(p0.z()) ||
                !std::isfinite(p1.x()) || !std::isfinite(p1.y()) || !std::isfinite(p1.z()) ||
                !std::isfinite(p2.x()) || !std::isfinite(p2.y()) || !std::isfinite(p2.z()))
            {
                return;
            }
            const Eigen::Vector3d a(p0.x(), p0.y(), p0.z());
            const Eigen::Vector3d b(p1.x(), p1.y(), p1.z());
            const Eigen::Vector3d c(p2.x(), p2.y(), p2.z());
            if ((b - a).cross(c - a).squaredNorm() <= 1e-22)
                return;

            const int ia = addVertex(a.x(), a.y(), a.z());
            const int ib = addVertex(b.x(), b.y(), b.z());
            const int ic = addVertex(c.x(), c.y(), c.z());
            if (ia == ib || ib == ic || ic == ia)
                return;
            outMesh.triangles.push_back({ia, ib, ic});
            outMesh.triangleFaceIds.push_back(faceId);
            outMesh.triangleSolidIds.push_back(solidId);
        };

        GeoServer::mGeoEngineHandle* geoEngine =
            (model && model->getGeoEngineDataMgr()) ? &model->getGeoEngineDataMgr()->engine() : nullptr;
        auto* modelPartMgr = (model && model->getGeoManager()) ? model->getGeoManager()->getGeoPartMgr() : nullptr;

        std::set<int> uniqueSolids;
        std::set<int> uniqueFaces;

        if ((geoEngine || modelPartMgr) && !outMesh.partIds.empty())
        {
            for (int pid : outMesh.partIds)
            {
                if (pid <= 0)
                    continue;

                std::vector<int> partSolids;
                if (geoEngine)
                {
                    try
                    {
                        for (int sid : geoEngine->geoCalculate().getAllGeoIDByPart(pid, 3))
                        {
                            if (sid > 0)
                            {
                                partSolids.push_back(sid);
                                uniqueSolids.insert(sid);
                            }
                        }
                    }
                    catch (...)
                    {
                    }
                }

                // 优先通过部件指针零拷贝读取离散网格（避免 70MB+ STEP 大总成按值深拷贝 std::map 顶点表）
                const GeoNeutralData::GN_Part* zeroCopyPart = modelPartMgr ? modelPartMgr->getPartPtrById(pid) : nullptr;
                const GeoNeutralData::GN_TessellationMesh* discPtr = nullptr;
                const std::map<int, std::vector<int>>* faceSolidMapPtr = nullptr;

                GeoNeutralData::GN_Part fallbackPartCopy;
                GeoNeutralData::GN_TessellationMesh fallbackDisc;
                std::map<int, std::vector<int>> fallbackFaceSolidMap;

                if (zeroCopyPart)
                {
                    const auto& d = zeroCopyPart->getGeoDiscreteData();
                    if (!d.facePoints.empty() || !d.isolatedFaces.empty())
                    {
                        discPtr = &d;
                        fallbackFaceSolidMap = zeroCopyPart->getFaceSolidMap();
                        faceSolidMapPtr = &fallbackFaceSolidMap;
                    }
                }

                if (!discPtr && geoEngine)
                {
                    try
                    {
                        fallbackPartCopy = geoEngine->context().PartManager().getPartById(pid);
                        fallbackFaceSolidMap = fallbackPartCopy.getFaceSolidMap();
                        faceSolidMapPtr = &fallbackFaceSolidMap;
                        const auto& d = fallbackPartCopy.getGeoDiscreteData();
                        if (!d.facePoints.empty() || !d.isolatedFaces.empty())
                            discPtr = &d;
                    }
                    catch (...)
                    {
                    }
                }

                if (!discPtr && geoEngine)
                {
                    try
                    {
                        EventDispatcher::mGeoTessellationRequest req;
                        req.partID = static_cast<uint64_t>(pid);
                        req.linearDeflection = 0.08;
                        const auto res = geoEngine->partTessellation(req);
                        if (res.succeeded() && (!res.mesh.facePoints.empty() || !res.mesh.isolatedFaces.empty()))
                        {
                            fallbackDisc = res.mesh;
                            discPtr = &fallbackDisc;
                        }
                    }
                    catch (...)
                    {
                    }
                }

                if (!discPtr && geoEngine)
                {
                    try
                    {
                        for (int fid : geoEngine->geoCalculate().getAllGeoIDByPart(pid, 2))
                            if (fid > 0) uniqueFaces.insert(fid);
                    }
                    catch (...)
                    {
                    }
                }

                if (discPtr && !discPtr->globalPoints.empty())
                {
                    // 按单个部件局部重置顶点焊接哈希表（驻留 L2 缓存，且彻底防止同刚体内紧贴轴承/缸盖部件跨零件误焊接）
                    const auto& gpts = discPtr->globalPoints;
                    welded.clear();
                    welded.reserve(gpts.size());

                    const int minPtId = gpts.begin()->first;
                    const int maxPtId = gpts.rbegin()->first;
                    const long long idSpan = static_cast<long long>(maxPtId) - static_cast<long long>(minPtId) + 1;
                    const bool useFlatTable = (idSpan > 0 && idSpan <= static_cast<long long>(gpts.size()) * 4 + 128);

                    std::vector<int> flatPtMap;
                    std::unordered_map<int, int> hashPtMap;
                    if (useFlatTable)
                        flatPtMap.assign(static_cast<std::size_t>(idSpan), -1);
                    else
                        hashPtMap.reserve(gpts.size());

                    for (const auto& pkv : gpts)
                    {
                        const auto& gp = pkv.second;
                        if (!std::isfinite(gp.x()) || !std::isfinite(gp.y()) || !std::isfinite(gp.z()))
                            continue;
                        const int vIdx = addVertex(gp.x(), gp.y(), gp.z());
                        if (useFlatTable)
                            flatPtMap[static_cast<std::size_t>(pkv.first - minPtId)] = vIdx;
                        else
                            hashPtMap.emplace(pkv.first, vIdx);
                    }

                    auto lookupWeldedVert = [&](int gpId) -> int {
                        if (useFlatTable)
                        {
                            if (gpId < minPtId || gpId > maxPtId)
                                return -1;
                            return flatPtMap[static_cast<std::size_t>(gpId - minPtId)];
                        }
                        const auto it = hashPtMap.find(gpId);
                        return (it != hashPtMap.end()) ? it->second : -1;
                    };

                    // 为当前部件赋予严格独立的非零子实体 ID（杜绝 168 部件机匣因 faceSolidMap 为空而坍缩合并为同一 solidId=0）
                    const int defaultPartSolidId = (partSolids.size() == 1)
                        ? partSolids.front()
                        : (kSyntheticPartSolidBase + pid);

                    auto ingestFaceMap = [&](const std::map<int, std::vector<int>>& fmap) {
                        for (const auto& kv : fmap)
                        {
                            const int fid = kv.first;
                            if (fid > 0)
                                uniqueFaces.insert(fid);
                            int sid = -1;
                            if (faceSolidMapPtr)
                            {
                                const auto fsIt = faceSolidMapPtr->find(fid);
                                if (fsIt != faceSolidMapPtr->end() && !fsIt->second.empty())
                                    sid = fsIt->second.front();
                            }
                            if (sid <= 0)
                                sid = defaultPartSolidId;
                            const auto& idx = kv.second;
                            for (std::size_t i = 0; i + 2 < idx.size(); i += 3)
                            {
                                const int ia = lookupWeldedVert(idx[i]);
                                const int ib = lookupWeldedVert(idx[i + 1]);
                                const int ic = lookupWeldedVert(idx[i + 2]);
                                addWeldedIdxTriangle(ia, ib, ic, fid, sid);
                            }
                        }
                    };
                    ingestFaceMap(discPtr->facePoints);
                    ingestFaceMap(discPtr->isolatedFaces);
                }
            }
        }

        // 若部件尚未生成缓存网格，使用面级离散或已准备的求解输入网格兜底
        if (outMesh.triangles.empty() && geoEngine && !uniqueFaces.empty())
        {
            for (int fid : uniqueFaces)
            {
                try
                {
                    const EventDispatcher::mGeoObjectRef faceRef(GeoNeutralData::GN_ShapeType::Face, fid);
                    const auto ft = geoEngine->faceTessellation(faceRef, 0.08);
                    if (!ft.ok || ft.points.empty() || ft.triangles.empty())
                        continue;
                    for (std::size_t i = 0; i + 2 < ft.triangles.size(); i += 3)
                    {
                        const int i0 = ft.triangles[i];
                        const int i1 = ft.triangles[i + 1];
                        const int i2 = ft.triangles[i + 2];
                        if (i0 < 0 || i1 < 0 || i2 < 0 ||
                            static_cast<std::size_t>(i0) >= ft.points.size() ||
                            static_cast<std::size_t>(i1) >= ft.points.size() ||
                            static_cast<std::size_t>(i2) >= ft.points.size())
                        {
                            continue;
                        }
                        addTriangle(ft.points[static_cast<std::size_t>(i0)],
                                    ft.points[static_cast<std::size_t>(i1)],
                                    ft.points[static_cast<std::size_t>(i2)],
                                    fid, -1);
                    }
                }
                catch (...)
                {
                }
            }
        }

        if (outMesh.triangles.empty())
        {
            for (const auto& kv : rec.solvedInputs)
            {
                if (!kv.second || !kv.second->geometry)
                    continue;
                const auto bmIt = kv.second->geometry->bodyMeshes.find(bodyId);
                if (bmIt == kv.second->geometry->bodyMeshes.end())
                    continue;
                Eigen::Vector3d comOffset = Eigen::Vector3d::Zero();
                if (auto* body = rec.bodies.getData(bodyId))
                {
                    const QVector3D c = body->getCenterOfMass();
                    comOffset = Eigen::Vector3d(c.x(), c.y(), c.z());
                }
                const auto& src = bmIt->second;
                for (std::size_t i = 0; i + 2 < src.triangles.size(); i += 3)
                {
                    const int i0 = 3 * src.triangles[i];
                    const int i1 = 3 * src.triangles[i + 1];
                    const int i2 = 3 * src.triangles[i + 2];
                    if (i0 < 0 || i1 < 0 || i2 < 0 ||
                        static_cast<std::size_t>(i0 + 2) >= src.nodes.size() ||
                        static_cast<std::size_t>(i1 + 2) >= src.nodes.size() ||
                        static_cast<std::size_t>(i2 + 2) >= src.nodes.size())
                    {
                        continue;
                    }
                    addTriangle(
                        GeoNeutralData::GN_Point(src.nodes[static_cast<std::size_t>(i0)] + comOffset.x(),
                                                 src.nodes[static_cast<std::size_t>(i0 + 1)] + comOffset.y(),
                                                 src.nodes[static_cast<std::size_t>(i0 + 2)] + comOffset.z()),
                        GeoNeutralData::GN_Point(src.nodes[static_cast<std::size_t>(i1)] + comOffset.x(),
                                                 src.nodes[static_cast<std::size_t>(i1 + 1)] + comOffset.y(),
                                                 src.nodes[static_cast<std::size_t>(i1 + 2)] + comOffset.z()),
                        GeoNeutralData::GN_Point(src.nodes[static_cast<std::size_t>(i2)] + comOffset.x(),
                                                 src.nodes[static_cast<std::size_t>(i2 + 1)] + comOffset.y(),
                                                 src.nodes[static_cast<std::size_t>(i2 + 2)] + comOffset.z()),
                        -1, -1);
                }
                if (!outMesh.triangles.empty())
                    break;
            }
        }

        outMesh.geoSolidIds.assign(uniqueSolids.begin(), uniqueSolids.end());
        outMesh.geoFaceIds.assign(uniqueFaces.begin(), uniqueFaces.end());
        outMesh.buildSpatialAcceleration();

        // 仅对低面片解析简模补充几何引擎紧致包围盒（精细离散 CAD 零件顶点已具备 <=0.08mm 紧致包络，跳过重型 NURBS 极值求解）
        if (geoEngine && !outMesh.geoSolidIds.empty()
            && outMesh.geoSolidIds.size() <= 4
            && outMesh.triangles.size() <= 400)
        {
            for (int sid : outMesh.geoSolidIds)
            {
                try
                {
                    const EventDispatcher::mGeoObjectRef sRef(GeoNeutralData::GN_ShapeType::Solid, sid);
                    const auto obbBox = geoEngine->optimalBoundingBox(sRef);
                    if (obbBox.valid)
                    {
                        const Eigen::Vector3d sMin = toEigenVec(obbBox.minCorner);
                        const Eigen::Vector3d sMax = toEigenVec(obbBox.maxCorner);
                        outMesh.localAabbMin = outMesh.localAabbMin.cwiseMin(sMin);
                        outMesh.localAabbMax = outMesh.localAabbMax.cwiseMax(sMax);
                        for (auto& sb : outMesh.solidBounds)
                        {
                            if (sb.solidId == sid)
                            {
                                sb.aabbMin = sb.aabbMin.cwiseMin(sMin);
                                sb.aabbMax = sb.aabbMax.cwiseMax(sMax);
                            }
                        }
                    }
                }
                catch (...)
                {
                }
            }
        }

        if (outMesh.empty())
        {
            if (outError)
                *outError = QStringLiteral("运动体“%1”未找到可用于空间间隙检查的几何表面网格。").arg(outMesh.bodyName);
            return false;
        }

        if (model && partSig != 0 && !outMesh.partIds.empty())
        {
            std::lock_guard<std::mutex> lk(g_rigidMeshCacheMutex);
            bool updated = false;
            for (auto& entry : g_rigidMeshCache)
            {
                if (entry.modelPtr == model && entry.modelId == modelIdForCache && entry.bodyId == bodyId)
                {
                    entry.partIds = outMesh.partIds;
                    entry.discreteSignature = partSig;
                    entry.mesh = outMesh;
                    updated = true;
                    break;
                }
            }
            if (!updated)
            {
                if (g_rigidMeshCache.size() >= 48)
                    g_rigidMeshCache.erase(g_rigidMeshCache.begin());
                g_rigidMeshCache.push_back({model, modelIdForCache, bodyId, outMesh.partIds, partSig, outMesh});
            }
        }
        return true;
    }

    bool MotionClearanceInspector::computeStaticBooleanCommonPreview(
        GeoServer::mGeoEngineHandle& engineHandle,
        const std::vector<int>& solidsA,
        const std::vector<int>& solidsB,
        QVector<QVector3D>& outPreviewTriangles,
        double& outVolumeMm3)
    {
        outPreviewTriangles.clear();
        outVolumeMm3 = 0.0;
        if (solidsA.empty() || solidsB.empty())
            return false;

        try
        {
            EventDispatcher::mGeoBooleanPreviewRequest req;
            req.kind = EventDispatcher::mGeoBooleanKind::Common;
            req.objtype = GeoNeutralData::GN_ShapeType::Solid;
            for (int id : solidsA)
                if (id > 0) req.targets.push_back(static_cast<uint64_t>(id));
            for (int id : solidsB)
                if (id > 0) req.tools.push_back(static_cast<uint64_t>(id));
            req.simplify = true;
            req.keepTarget = false;
            req.name = QStringLiteral("MotionClearanceCommonPreview");

            if (req.targets.empty() || req.tools.empty())
                return false;

            const EventDispatcher::mGeoPreviewResult res = engineHandle.booleans().executePreview(req);
            if (!res.succeeded() || res.mesh.faceTriangles.size() < 3)
                return false;

            outPreviewTriangles.reserve(static_cast<int>(res.mesh.faceTriangles.size()));
            for (const auto& pt : res.mesh.faceTriangles)
            {
                outPreviewTriangles.append(QVector3D(
                    static_cast<float>(pt.x()),
                    static_cast<float>(pt.y()),
                    static_cast<float>(pt.z())));
            }
            outVolumeMm3 = computeOrientedClosedVolumeMm3(outPreviewTriangles);
            return !outPreviewTriangles.isEmpty();
        }
        catch (...)
        {
            return false;
        }
    }

    namespace
    {
        FrameClearanceSample evaluateFramePairWithPrune(
            int frameIdx,
            double timeSec,
            const NeutralSurfaceMesh& meshA,
            const Eigen::Isometry3d& poseA,
            const NeutralSurfaceMesh& meshB,
            const Eigen::Isometry3d& poseB,
            GeoServer::mGeoEngineHandle* engineHandle,
            bool refineExactCad,
            bool buildInterferencePreview,
            int maxHighlightTriangles,
            double initialDistUpperMm,
            bool allowHitSaturation,
            int sweepVoxelRes);
    }

    FrameClearanceSample MotionClearanceInspector::evaluateFramePair(
        int frameIdx,
        double timeSec,
        const NeutralSurfaceMesh& meshA,
        const Eigen::Isometry3d& poseA,
        const NeutralSurfaceMesh& meshB,
        const Eigen::Isometry3d& poseB,
        GeoServer::mGeoEngineHandle* engineHandle,
        bool refineExactCad,
        bool buildInterferencePreview,
        int maxHighlightTriangles)
    {
        return evaluateFramePairWithPrune(
            frameIdx,
            timeSec,
            meshA,
            poseA,
            meshB,
            poseB,
            engineHandle,
            refineExactCad,
            buildInterferencePreview,
            maxHighlightTriangles,
            std::numeric_limits<double>::infinity(),
            false,
            7);
    }

    namespace
    {
        FrameClearanceSample evaluateFramePairWithPrune(
            int frameIdx,
            double timeSec,
            const NeutralSurfaceMesh& meshA,
            const Eigen::Isometry3d& poseA,
            const NeutralSurfaceMesh& meshB,
            const Eigen::Isometry3d& poseB,
            GeoServer::mGeoEngineHandle* engineHandle,
            bool refineExactCad,
            bool buildInterferencePreview,
            int maxHighlightTriangles,
            double initialDistUpperMm,
            bool allowHitSaturation,
            int sweepVoxelRes)
    {
        FrameClearanceSample out;
        out.frameIndex = frameIdx;
        out.timeSec = timeSec;
        out.closestBodyAId = meshA.bodyId;
        out.closestBodyBId = meshB.bodyId;
        out.closestBodyAName = meshA.bodyName;
        out.closestBodyBName = meshB.bodyName;
        out.minDistanceMm = std::numeric_limits<double>::infinity();

        if (meshA.empty() || meshB.empty() || meshA.bvhNodes.empty() || meshB.bvhNodes.empty())
        {
            out.minDistanceMm = 0.0;
            return out;
        }

        // 1) 宽相 OBB 分离轴距离下界
        out.bvhLowerBoundMm = MotionClearanceInspector::obbDistanceLowerBound(meshA.obb, poseA, meshB.obb, poseB);
        if (std::isfinite(initialDistUpperMm) && out.bvhLowerBoundMm > std::max(0.0, initialDistUpperMm) + 1e-6)
        {
            out.minDistanceMm = out.bvhLowerBoundMm;
            return out;
        }

        // 2) 在 B 的局部参考系下执行双 BVH 分支定界遍历（避免逐帧对全量网格顶点做世界系重变换）
        const Eigen::Isometry3d poseBInv = poseB.inverse();
        const Eigen::Isometry3d relBA = poseBInv * poseA;
        const Eigen::Isometry3d relAB = relBA.inverse();
        const Eigen::Matrix3d rotBA = relBA.linear();
        const Eigen::Matrix3d absRotBA = rotBA.cwiseAbs();
        const Eigen::Vector3d transBA = relBA.translation();

        const bool onlyInterference = (initialDistUpperMm <= 0.0);
        double bestDistSq = onlyInterference
            ? 0.0
            : (std::isfinite(initialDistUpperMm)
                ? initialDistUpperMm * initialDistUpperMm
                : std::numeric_limits<double>::infinity());
        bool foundDistanceWitness = false;
        Eigen::Vector3d bestAInB = rotBA * meshA.vertices.front() + transBA;
        Eigen::Vector3d bestBInB = meshB.vertices.front();
        int bestTriA = 0;
        int bestTriB = 0;
        double maxMeshPenEst = 0.0;
        double intersectPatchAreaMm2 = 0.0;

        std::vector<int> hitTrisA;
        std::vector<int> hitTrisB;
        std::unordered_set<int> hitTriSetA;
        std::unordered_set<int> hitTriSetB;
        const int sweepTriCap = buildInterferencePreview
            ? std::max(300, maxHighlightTriangles)
            : std::clamp(maxHighlightTriangles, 60, 240);
        if (buildInterferencePreview)
        {
            hitTriSetA.reserve(128);
            hitTriSetB.reserve(128);
        }
        else
        {
            hitTrisA.reserve(static_cast<std::size_t>(sweepTriCap));
            hitTrisB.reserve(static_cast<std::size_t>(sweepTriCap));
        }

        std::vector<std::pair<int, int>> rawHitSolidPairs;
        rawHitSolidPairs.reserve(8);
        auto recordHitSolidPair = [&](int sidA, int sidB) {
            for (const auto& sp : rawHitSolidPairs)
            {
                if (sp.first == sidA && sp.second == sidB)
                    return;
            }
            rawHitSolidPairs.emplace_back(sidA, sidB);
        };

        struct SolidPairHitCounter
        {
            int slotA = -1;
            int slotB = -1;
            int hits = 0;
            int leafVisits = 0;
        };
        constexpr int kSweepPairHitCap = 24;
        constexpr int kSweepPairLeafCap = 96;
        constexpr int kOnlyInterfNonHitLeafCap = 256;
        std::vector<SolidPairHitCounter> pairHitCounts;
        pairHitCounts.reserve(12);
        bool anyPairSaturated = false;

        // 大帧数快速扫掠态（allowHitSaturation=true）对每子实体对启用叶节点预算，阻断同轴活塞-缸套 360° 曲面 O(T^2) 穷举；
        // 极值精修态（allowHitSaturation=false）在已检出他处干涉（onlyInterference=true）时亦对零命中同轴滑动副在 256 叶对后安全止损
        auto isSolidPairSaturated = [&](int slotA, int slotB) -> bool {
            if (buildInterferencePreview || slotA < 0 || slotB < 0)
                return false;
            const bool enforceCap = allowHitSaturation || onlyInterference;
            if (!enforceCap)
                return false;
            for (const auto& c : pairHitCounts)
            {
                if (c.slotA == slotA && c.slotB == slotB)
                {
                    if (allowHitSaturation)
                        return c.hits >= kSweepPairHitCap || c.leafVisits >= kSweepPairLeafCap;
                    return c.hits == 0 && c.leafVisits >= kOnlyInterfNonHitLeafCap;
                }
            }
            return false;
        };
        auto bumpSolidPairLeafVisits = [&](int slotA, int slotB) -> int {
            if (buildInterferencePreview || slotA < 0 || slotB < 0 || (!allowHitSaturation && !onlyInterference))
                return 0;
            for (auto& c : pairHitCounts)
            {
                if (c.slotA == slotA && c.slotB == slotB)
                {
                    ++c.leafVisits;
                    if (allowHitSaturation && c.leafVisits >= kSweepPairLeafCap)
                        anyPairSaturated = true;
                    return c.leafVisits;
                }
            }
            pairHitCounts.push_back({slotA, slotB, 0, 1});
            return 1;
        };
        auto bumpSolidPairHits = [&](int slotA, int slotB) -> bool {
            if (!allowHitSaturation || buildInterferencePreview || slotA < 0 || slotB < 0)
                return false;
            for (auto& c : pairHitCounts)
            {
                if (c.slotA == slotA && c.slotB == slotB)
                {
                    ++c.hits;
                    if (c.hits >= kSweepPairHitCap)
                    {
                        anyPairSaturated = true;
                        return true;
                    }
                    return false;
                }
            }
            pairHitCounts.push_back({slotA, slotB, 1, 1});
            return false;
        };

        Eigen::Vector3d interMinInB(1e300, 1e300, 1e300);
        Eigen::Vector3d interMaxInB(-1e300, -1e300, -1e300);

        struct NodePair
        {
            int idxA = 0;
            int idxB = 0;
            double gapKey = 0.0; // >0 为距离平方 gapSq；<=0 为 -minAxisOverlap（重叠越深键值越小，优先出栈）
        };

        auto pairGapKey = [&](int ia, int ib) -> double {
            const ClearanceBvhNode& na = meshA.bvhNodes[static_cast<std::size_t>(ia)];
            const ClearanceBvhNode& nb = meshB.bvhNodes[static_cast<std::size_t>(ib)];
            Eigen::Vector3d aminB, amaxB;
            transformAabbToTargetFrame(na.aabbMin, na.aabbMax, rotBA, absRotBA, transBA, aminB, amaxB);
            double d2 = 0.0;
            double minOverlap = std::numeric_limits<double>::infinity();
            for (int k = 0; k < 3; ++k)
            {
                if (amaxB[k] < nb.aabbMin[k])
                {
                    const double d = nb.aabbMin[k] - amaxB[k];
                    d2 += d * d;
                }
                else if (nb.aabbMax[k] < aminB[k])
                {
                    const double d = aminB[k] - nb.aabbMax[k];
                    d2 += d * d;
                }
                else
                {
                    const double ov = std::min(amaxB[k], nb.aabbMax[k]) - std::max(aminB[k], nb.aabbMin[k]);
                    minOverlap = std::min(minOverlap, ov);
                }
            }
            if (d2 > 0.0)
                return d2;
            return -std::max(0.0, minOverlap);
        };

        std::vector<NodePair> stack;
        stack.reserve(128);
        stack.push_back({0, 0, pairGapKey(0, 0)});

        while (!stack.empty())
        {
            const NodePair cur = stack.back();
            stack.pop_back();

            const double pruneLimit = out.hasInterference ? 0.0 : bestDistSq;
            if (cur.gapKey > pruneLimit)
                continue;

            const ClearanceBvhNode& na = meshA.bvhNodes[static_cast<std::size_t>(cur.idxA)];
            const ClearanceBvhNode& nb = meshB.bvhNodes[static_cast<std::size_t>(cur.idxB)];
            if (isSolidPairSaturated(na.ownerSolidSlot, nb.ownerSolidSlot))
                continue;

            const bool leafA = (na.primCount > 0);
            const bool leafB = (nb.primCount > 0);

            if (leafA && leafB)
            {
                const int curLeafVisits = bumpSolidPairLeafVisits(na.ownerSolidSlot, nb.ownerSolidSlot);
                const bool skipSubMicronDist = onlyInterference
                    || (allowHitSaturation && bestDistSq <= 1e-4 && curLeafVisits > 192);
                bool leafPairSaturated = false;
                for (int i = 0; i < na.primCount && !leafPairSaturated; ++i)
                {
                    const int taIdx = meshA.primIndices[static_cast<std::size_t>(na.startPrim + i)];
                    const auto& ta = meshA.triangles[static_cast<std::size_t>(taIdx)];
                    const Eigen::Vector3d a0 = rotBA * meshA.vertices[static_cast<std::size_t>(ta[0])] + transBA;
                    const Eigen::Vector3d a1 = rotBA * meshA.vertices[static_cast<std::size_t>(ta[1])] + transBA;
                    const Eigen::Vector3d a2 = rotBA * meshA.vertices[static_cast<std::size_t>(ta[2])] + transBA;
                    const Eigen::Vector3d amin = a0.cwiseMin(a1).cwiseMin(a2);
                    const Eigen::Vector3d amax = a0.cwiseMax(a1).cwiseMax(a2);

                    for (int j = 0; j < nb.primCount; ++j)
                    {
                        const int tbIdx = meshB.primIndices[static_cast<std::size_t>(nb.startPrim + j)];
                        const auto& tb = meshB.triangles[static_cast<std::size_t>(tbIdx)];
                        const Eigen::Vector3d& b0 = meshB.vertices[static_cast<std::size_t>(tb[0])];
                        const Eigen::Vector3d& b1 = meshB.vertices[static_cast<std::size_t>(tb[1])];
                        const Eigen::Vector3d& b2 = meshB.vertices[static_cast<std::size_t>(tb[2])];
                        const Eigen::Vector3d bmin = b0.cwiseMin(b1).cwiseMin(b2);
                        const Eigen::Vector3d bmax = b0.cwiseMax(b1).cwiseMax(b2);

                        const double triGapSq = aabbGapSq(amin, amax, bmin, bmax);
                        if (triGapSq > (out.hasInterference ? 0.0 : bestDistSq))
                            continue;

                        if (triGapSq <= 0.0)
                        {
                            double pen = 0.0;
                            if (MotionClearanceInspector::trianglesIntersect(a0, a1, a2, b0, b1, b2, pen))
                            {
                                out.hasInterference = true;
                                bestDistSq = 0.0;
                                recordHitSolidPair(normalizedSolidId(meshA, taIdx),
                                                   normalizedSolidId(meshB, tbIdx));
                                const Eigen::Vector3d ovMin = amin.cwiseMax(bmin);
                                const Eigen::Vector3d ovMax = amax.cwiseMin(bmax);
                                const Eigen::Vector3d ovSpan = (ovMax - ovMin).cwiseMax(Eigen::Vector3d::Zero());
                                const double localPen = std::min(pen, ovSpan.maxCoeff());
                                if (localPen > maxMeshPenEst || bestTriA < 0)
                                {
                                    maxMeshPenEst = localPen;
                                    const Eigen::Vector3d hitCenter = 0.5 * (ovMin + ovMax);
                                    bestAInB = hitCenter;
                                    bestBInB = hitCenter;
                                    bestTriA = taIdx;
                                    bestTriB = tbIdx;
                                }
                                if (buildInterferencePreview)
                                {
                                    hitTriSetA.insert(taIdx);
                                    hitTriSetB.insert(tbIdx);
                                }
                                else
                                {
                                    if (static_cast<int>(hitTrisA.size()) < sweepTriCap
                                        && (hitTrisA.empty() || hitTrisA.back() != taIdx))
                                    {
                                        hitTrisA.push_back(taIdx);
                                    }
                                    if (static_cast<int>(hitTrisB.size()) < sweepTriCap
                                        && (hitTrisB.empty() || hitTrisB.back() != tbIdx))
                                    {
                                        hitTrisB.push_back(tbIdx);
                                    }
                                }
                                interMinInB = interMinInB.cwiseMin(ovMin);
                                interMaxInB = interMaxInB.cwiseMax(ovMax);
                                const double rawTriArea = 0.25 * ((a1 - a0).cross(a2 - a0).norm()
                                                                + (b1 - b0).cross(b2 - b0).norm());
                                const double boxCrossArea = ovSpan.x() * ovSpan.y()
                                                          + ovSpan.y() * ovSpan.z()
                                                          + ovSpan.z() * ovSpan.x();
                                intersectPatchAreaMm2 += std::min(rawTriArea, std::max(1e-2, 0.5 * boxCrossArea));
                                if (bumpSolidPairHits(na.ownerSolidSlot, nb.ownerSolidSlot))
                                {
                                    leafPairSaturated = true;
                                    break;
                                }
                                continue;
                            }
                        }

                        if (!out.hasInterference && !skipSubMicronDist)
                        {
                            Eigen::Vector3d pa, pb;
                            const double d2 = MotionClearanceInspector::closestPointsTriangleTriangle(a0, a1, a2, b0, b1, b2, pa, pb);
                            if (d2 < bestDistSq)
                            {
                                bestDistSq = d2;
                                foundDistanceWitness = true;
                                bestAInB = pa;
                                bestBInB = pb;
                                bestTriA = taIdx;
                                bestTriB = tbIdx;
                            }
                        }
                    }
                }
                continue;
            }

            // 展开包围盒体积较大一侧，并按距离由远及近入栈以使最近分支优先出栈裁剪
            const double extA = (na.aabbMax - na.aabbMin).squaredNorm();
            const double extB = (nb.aabbMax - nb.aabbMin).squaredNorm();
            const bool splitA = !leafA && (leafB || extA >= extB);

            int c0A = cur.idxA, c0B = cur.idxB;
            int c1A = cur.idxA, c1B = cur.idxB;
            if (splitA)
            {
                c0A = na.leftChild;
                c1A = na.rightChild;
            }
            else
            {
                c0B = nb.leftChild;
                c1B = nb.rightChild;
            }

            const double g0 = (c0A >= 0 && c0B >= 0) ? pairGapKey(c0A, c0B) : std::numeric_limits<double>::infinity();
            const double g1 = (c1A >= 0 && c1B >= 0) ? pairGapKey(c1A, c1B) : std::numeric_limits<double>::infinity();
            const double limitNow = out.hasInterference ? 0.0 : bestDistSq;
            if (g0 < g1)
            {
                if (g1 <= limitNow) stack.push_back({c1A, c1B, g1});
                if (g0 <= limitNow) stack.push_back({c0A, c0B, g0});
            }
            else
            {
                if (g0 <= limitNow) stack.push_back({c0A, c0B, g0});
                if (g1 <= limitNow) stack.push_back({c1A, c1B, g1});
            }
        }

        // 3) 分离态下进一步检验完全包含型干涉，并用精确曲面投影与点-体距离精化极小间隙
        if (!out.hasInterference)
        {
            if (onlyInterference && !foundDistanceWitness)
            {
                out.minDistanceMm = std::max(0.001, out.bvhLowerBoundMm);
                return out;
            }
            const Eigen::Vector3d bestAInA = relAB * bestAInB;
            const int solidA = (bestTriA >= 0 && static_cast<std::size_t>(bestTriA) < meshA.triangleSolidIds.size())
                ? meshA.triangleSolidIds[static_cast<std::size_t>(bestTriA)] : -1;
            const int solidB = (bestTriB >= 0 && static_cast<std::size_t>(bestTriB) < meshB.triangleSolidIds.size())
                ? meshB.triangleSolidIds[static_cast<std::size_t>(bestTriB)] : -1;

            if (bestDistSq < 25.0)
            {
                if (classifyPointInBodySolids(engineHandle, meshB, bestAInB, solidB)
                    || classifyPointInBodySolids(engineHandle, meshA, relAB * bestBInB, solidA))
                {
                    out.hasInterference = true;
                }
            }

            if (!out.hasInterference)
            {
                Eigen::Vector3d refinedAInA = bestAInA;
                Eigen::Vector3d refinedBInB = bestBInB;
                double finalDist = std::sqrt(bestDistSq);

                if (refineExactCad && engineHandle && finalDist <= 35.0)
                {
                    const int faceA = (bestTriA >= 0 && static_cast<std::size_t>(bestTriA) < meshA.triangleFaceIds.size())
                        ? meshA.triangleFaceIds[static_cast<std::size_t>(bestTriA)] : -1;
                    const int faceB = (bestTriB >= 0 && static_cast<std::size_t>(bestTriB) < meshB.triangleFaceIds.size())
                        ? meshB.triangleFaceIds[static_cast<std::size_t>(bestTriB)] : -1;

                    // 收集主最近面及最多 1 个紧邻面执行局部精确修剪曲面投影
                    std::set<int> candFacesA;
                    std::set<int> candFacesB;
                    if (faceA > 0) candFacesA.insert(faceA);
                    if (faceB > 0) candFacesB.insert(faceB);

                    const double searchPad = std::clamp(0.15 * finalDist + 0.8, 1.0, 4.0);
                    if (candFacesB.size() < 2)
                    {
                        std::vector<int> nearTrisB;
                        collectTrianglesInAabb(meshB,
                                               bestBInB - Eigen::Vector3d::Constant(searchPad),
                                               bestBInB + Eigen::Vector3d::Constant(searchPad),
                                               nearTrisB);
                        for (int tid : nearTrisB)
                        {
                            if (candFacesB.size() >= 2) break;
                            const int fid = meshB.triangleFaceIds[static_cast<std::size_t>(tid)];
                            if (fid > 0) candFacesB.insert(fid);
                        }
                    }

                    if (candFacesA.size() < 2)
                    {
                        std::vector<int> nearTrisA;
                        collectTrianglesInAabb(meshA,
                                               bestAInA - Eigen::Vector3d::Constant(searchPad),
                                               bestAInA + Eigen::Vector3d::Constant(searchPad),
                                               nearTrisA);
                        for (int tid : nearTrisA)
                        {
                            if (candFacesA.size() >= 2) break;
                            const int fid = meshA.triangleFaceIds[static_cast<std::size_t>(tid)];
                            if (fid > 0) candFacesA.insert(fid);
                        }
                    }

                    Eigen::Vector3d curA = refinedAInA;
                    Eigen::Vector3d curB = refinedBInB;
                    bool improvedB = false;
                    bool improvedA = false;

                    {
                        const Eigen::Vector3d queryInB = relBA * curA;
                        double bestBProjDist = std::numeric_limits<double>::infinity();
                        Eigen::Vector3d nextB = curB;
                        for (int fidB : candFacesB)
                        {
                            Eigen::Vector3d np;
                            double nd = 0.0;
                            if (projectPointOntoTrimmedFace(engineHandle, fidB, queryInB, np, nd, fidB == faceB)
                                && nd < bestBProjDist)
                            {
                                bestBProjDist = nd;
                                nextB = np;
                            }
                        }
                        if (std::isfinite(bestBProjDist))
                        {
                            curB = nextB;
                            improvedB = true;
                        }

                        const Eigen::Vector3d queryInA = relAB * curB;
                        double bestAProjDist = std::numeric_limits<double>::infinity();
                        Eigen::Vector3d nextA = curA;
                        for (int fidA : candFacesA)
                        {
                            Eigen::Vector3d np;
                            double nd = 0.0;
                            if (projectPointOntoTrimmedFace(engineHandle, fidA, queryInA, np, nd, fidA == faceA)
                                && nd < bestAProjDist)
                            {
                                bestAProjDist = nd;
                                nextA = np;
                            }
                        }
                        if (std::isfinite(bestAProjDist))
                        {
                            curA = nextA;
                            improvedA = true;
                        }
                    }

                    const bool improvedAny = improvedA || improvedB;
                    if (improvedAny)
                    {
                        const double candDist = (relBA * curA - curB).norm();
                        // 允许精确解析曲面修正在弦高容差邻域内替代离散折面结果
                        if (std::isfinite(candDist) && std::abs(candDist - finalDist) <= std::max(1.5, 0.15 * finalDist))
                        {
                            refinedAInA = curA;
                            refinedBInB = curB;
                            finalDist = candDist;
                            out.refinedByExactProximity = true;
                        }
                    }

                    // 仅当局部面投影未命中且目标实体为紧凑简单几何时回退实体级点到形状距离（避免大机身全实体极值遍历）
                    if (!out.refinedByExactProximity && isRealOccSolidId(solidB) && meshB.triangles.size() <= 250)
                    {
                        try
                        {
                            const EventDispatcher::mGeoObjectRef sRefB(GeoNeutralData::GN_ShapeType::Solid, solidB);
                            const double exactPtShapeDist = engineHandle->distancePointToShape(sRefB, toGnPoint(relBA * refinedAInA));
                            if (exactPtShapeDist >= 0.0 && std::isfinite(exactPtShapeDist))
                            {
                                if (exactPtShapeDist < finalDist && (finalDist - exactPtShapeDist) <= 1.5)
                                {
                                    const Eigen::Vector3d dir = refinedBInB - (relBA * refinedAInA);
                                    const double dNorm = dir.norm();
                                    if (dNorm > kEps)
                                        refinedBInB = (relBA * refinedAInA) + dir * (exactPtShapeDist / dNorm);
                                    finalDist = exactPtShapeDist;
                                }
                                out.refinedByExactProximity = true;
                            }
                        }
                        catch (...)
                        {
                        }
                    }
                }

                const Eigen::Vector3d worldA = poseA * refinedAInA;
                const Eigen::Vector3d worldB = poseB * refinedBInB;
                out.minDistanceMm = finalDist;
                out.penetrationDepthMm = 0.0;
                out.interferenceVolumeMm3 = 0.0;
                out.witnessPointA = toQVec3(worldA);
                out.witnessPointB = toQVec3(worldB);
                return out;
            }
        }

        // 4) 干涉穿透态：无损布尔相交预览 / 闭合交集体裁剪 + 精确穿透深度与干涉体积求值
        Eigen::Vector3d aminInB, amaxInB;
        transformAabbToTargetFrame(meshA.localAabbMin, meshA.localAabbMax, rotBA, absRotBA, transBA, aminInB, amaxInB);
        const Eigen::Vector3d overlapMinInB = aminInB.cwiseMax(meshB.localAabbMin);
        const Eigen::Vector3d overlapMaxInB = amaxInB.cwiseMin(meshB.localAabbMax);

        if (engineHandle
            && buildInterferencePreview
            && isNearIdentityPose(poseA)
            && isNearIdentityPose(poseB)
            && !meshA.geoSolidIds.empty()
            && !meshB.geoSolidIds.empty())
        {
            // 仅对局部包围盒确实重叠的子实体执行无损布尔预览
            std::vector<int> activeSolidsA;
            std::vector<int> activeSolidsB;
            for (const auto& sb : meshA.solidBounds)
            {
                if (isRealOccSolidId(sb.solidId) && aabbGapSq(sb.aabbMin, sb.aabbMax, overlapMinInB, overlapMaxInB) <= 1e-3)
                    activeSolidsA.push_back(sb.solidId);
            }
            for (const auto& sb : meshB.solidBounds)
            {
                if (isRealOccSolidId(sb.solidId) && aabbGapSq(sb.aabbMin, sb.aabbMax, overlapMinInB, overlapMaxInB) <= 1e-3)
                    activeSolidsB.push_back(sb.solidId);
            }
            if (activeSolidsA.empty()) activeSolidsA = meshA.geoSolidIds;
            if (activeSolidsB.empty()) activeSolidsB = meshB.geoSolidIds;

            QVector<QVector3D> boolPreviewTris;
            double boolVolMm3 = 0.0;
            if (MotionClearanceInspector::computeStaticBooleanCommonPreview(*engineHandle, activeSolidsA, activeSolidsB,
                                                                            boolPreviewTris, boolVolMm3))
            {
                out.highlightTriangles = std::move(boolPreviewTris);
                out.interferenceVolumeMm3 = boolVolMm3;
                out.usedBooleanPreview = true;
            }
        }

        std::vector<Eigen::Vector3d> submergedAInB;
        std::vector<Eigen::Vector3d> submergedBInA;
        std::vector<int> activeSolidIndicesA;
        std::vector<int> activeSolidIndicesB;
        std::vector<std::pair<int, int>> activeClosedPairs;

        if ((overlapMaxInB.array() >= overlapMinInB.array()).all())
        {
            // 引入亚微米级非对称消歧微扰，彻底消除两刚体共面边界面在奇偶射线裁剪下的漏判与重计
            const Eigen::Vector3d kCsgTieBreakInB(1.13e-4, 1.79e-4, 2.31e-4);
            const Eigen::Vector3d transBAClip = transBA + kCsgTieBreakInB;

            const Eigen::Matrix3d rotAB = relAB.linear();
            const Eigen::Matrix3d absRotAB = rotAB.cwiseAbs();
            const Eigen::Vector3d transAB = relAB.translation();
            const Eigen::Vector3d transABClip = rotAB * (-kCsgTieBreakInB) + transAB;

            // 基于拓扑边界相交与单代表点包含准则精确筛选真正发生干涉的子实体对，彻底跳过机匣等外包空腔中的无关零件
            auto addUniqueIdx = [](std::vector<int>& vec, int v) {
                if (std::find(vec.begin(), vec.end(), v) == vec.end())
                    vec.push_back(v);
            };
            auto isRawHitPair = [&](int sidA, int sidB) {
                for (const auto& sp : rawHitSolidPairs)
                {
                    if (sp.first == sidA && sp.second == sidB)
                        return true;
                }
                return false;
            };

            const bool checkNonCrossingContainment = rawHitSolidPairs.empty() || buildInterferencePreview;
            for (int ia = 0; ia < static_cast<int>(meshA.solidBounds.size()); ++ia)
            {
                const auto& sbA = meshA.solidBounds[static_cast<std::size_t>(ia)];
                Eigen::Vector3d aMinInB, aMaxInB;
                transformAabbToTargetFrame(sbA.aabbMin, sbA.aabbMax, rotBA, absRotBA, transBAClip, aMinInB, aMaxInB);
                for (int ib = 0; ib < static_cast<int>(meshB.solidBounds.size()); ++ib)
                {
                    const auto& sbB = meshB.solidBounds[static_cast<std::size_t>(ib)];
                    const Eigen::Vector3d pMinB = aMinInB.cwiseMax(sbB.aabbMin);
                    const Eigen::Vector3d pMaxB = aMaxInB.cwiseMin(sbB.aabbMax);
                    if ((pMaxB.array() - pMinB.array() <= 1e-5).any())
                        continue;

                    bool pairCollides = isRawHitPair(sbA.solidId, sbB.solidId);
                    if (!pairCollides && checkNonCrossingContainment && sbA.isClosedManifold && sbB.isClosedManifold)
                    {
                        // 检测完全内含情形（一方紧致包围盒落在对方包围盒内，且其代表顶点严格位于对方闭合实体内部）
                        if ((aMinInB.array() >= sbB.aabbMin.array() - 1e-2).all()
                            && (aMaxInB.array() <= sbB.aabbMax.array() + 1e-2).all()
                            && sbA.sampleVertexIdx >= 0
                            && static_cast<std::size_t>(sbA.sampleVertexIdx) < meshA.vertices.size())
                        {
                            const Eigen::Vector3d vInB =
                                rotBA * meshA.vertices[static_cast<std::size_t>(sbA.sampleVertexIdx)] + transBAClip;
                            pairCollides = isPointInsideClosedSolid(meshB, sbB, vInB);
                        }
                        if (!pairCollides
                            && (sbB.aabbMin.array() >= aMinInB.array() - 1e-2).all()
                            && (sbB.aabbMax.array() <= aMaxInB.array() + 1e-2).all()
                            && sbB.sampleVertexIdx >= 0
                            && static_cast<std::size_t>(sbB.sampleVertexIdx) < meshB.vertices.size())
                        {
                            const Eigen::Vector3d vInA =
                                rotAB * meshB.vertices[static_cast<std::size_t>(sbB.sampleVertexIdx)] + transABClip;
                            pairCollides = isPointInsideClosedSolid(meshA, sbA, vInA);
                        }
                    }

                    if (pairCollides)
                    {
                        addUniqueIdx(activeSolidIndicesA, ia);
                        addUniqueIdx(activeSolidIndicesB, ib);
                        if (sbA.isClosedManifold && sbB.isClosedManifold)
                            activeClosedPairs.emplace_back(ia, ib);
                        if (anyPairSaturated)
                        {
                            interMinInB = interMinInB.cwiseMin(pMinB);
                            interMaxInB = interMaxInB.cwiseMax(pMaxB);
                        }
                    }
                }
            }

            const double queryPad = buildInterferencePreview
                ? std::clamp(maxMeshPenEst * 2.0 + 12.0, 15.0, 45.0)
                : std::clamp(maxMeshPenEst * 1.5 + 8.0, 10.0, 28.0);
            const Eigen::Vector3d queryMinB = interMinInB.allFinite() && (interMaxInB.array() >= interMinInB.array()).all()
                ? overlapMinInB.cwiseMax(interMinInB - Eigen::Vector3d::Constant(queryPad))
                : overlapMinInB;
            const Eigen::Vector3d queryMaxB = interMinInB.allFinite() && (interMaxInB.array() >= interMinInB.array()).all()
                ? overlapMaxInB.cwiseMin(interMaxInB + Eigen::Vector3d::Constant(queryPad))
                : overlapMaxInB;

            Eigen::Vector3d queryMinA, queryMaxA;
            transformAabbToTargetFrame(queryMinB, queryMaxB, rotAB, absRotAB, transABClip, queryMinA, queryMaxA);
            Eigen::Vector3d overlapMinInA, overlapMaxInA;
            transformAabbToTargetFrame(overlapMinInB, overlapMaxInB, rotAB, absRotAB, transABClip, overlapMinInA, overlapMaxInA);

            std::vector<int> candTrisA;
            std::vector<int> candTrisB;
            collectTrianglesInAabbForSolids(meshA, activeSolidIndicesA, queryMinA, queryMaxA, candTrisA);
            collectTrianglesInAabbForSolids(meshB, activeSolidIndicesB, queryMinB, queryMaxB, candTrisB);

            if (!buildInterferencePreview)
            {
                // 全帧快速扫掠态：优先检验双 BVH 真实命中相交片顶点 + 活跃碰撞子实体邻域顶点获取精确浸入深度，并按 sweepVoxelRes 积分体积
                const std::size_t hitSampleBudget = allowHitSaturation ? 28 : 160;
                const std::size_t candSampleBudget = allowHitSaturation ? 32 : 260;
                if (!activeSolidIndicesB.empty())
                {
                    const std::size_t hitStepA = std::max<std::size_t>(1, hitTrisA.size() / hitSampleBudget);
                    for (std::size_t idx = 0; idx < hitTrisA.size(); idx += hitStepA)
                    {
                        const auto& t = meshA.triangles[static_cast<std::size_t>(hitTrisA[idx])];
                        for (int vk = 0; vk < 3; ++vk)
                        {
                            const Eigen::Vector3d av = rotBA * meshA.vertices[static_cast<std::size_t>(t[vk])] + transBAClip;
                            if (isPointInsideSelectedSolids(meshB, activeSolidIndicesB, av))
                                submergedAInB.push_back(av);
                        }
                    }
                    const std::size_t stepA = std::max<std::size_t>(1, candTrisA.size() / candSampleBudget);
                    for (std::size_t idx = 0; idx < candTrisA.size(); idx += stepA)
                    {
                        const auto& t = meshA.triangles[static_cast<std::size_t>(candTrisA[idx])];
                        const Eigen::Vector3d a0 = rotBA * meshA.vertices[static_cast<std::size_t>(t[0])] + transBAClip;
                        const Eigen::Vector3d a1 = rotBA * meshA.vertices[static_cast<std::size_t>(t[1])] + transBAClip;
                        const Eigen::Vector3d a2 = rotBA * meshA.vertices[static_cast<std::size_t>(t[2])] + transBAClip;
                        const Eigen::Vector3d mid = (a0 + a1 + a2) / 3.0;
                        if (isPointInsideSelectedSolids(meshB, activeSolidIndicesB, a0)) submergedAInB.push_back(a0);
                        if (isPointInsideSelectedSolids(meshB, activeSolidIndicesB, a1)) submergedAInB.push_back(a1);
                        if (isPointInsideSelectedSolids(meshB, activeSolidIndicesB, a2)) submergedAInB.push_back(a2);
                        if (isPointInsideSelectedSolids(meshB, activeSolidIndicesB, mid)) submergedAInB.push_back(mid);
                    }
                }
                if (!activeSolidIndicesA.empty())
                {
                    const std::size_t hitStepB = std::max<std::size_t>(1, hitTrisB.size() / hitSampleBudget);
                    for (std::size_t idx = 0; idx < hitTrisB.size(); idx += hitStepB)
                    {
                        const auto& t = meshB.triangles[static_cast<std::size_t>(hitTrisB[idx])];
                        for (int vk = 0; vk < 3; ++vk)
                        {
                            const Eigen::Vector3d bv = rotAB * meshB.vertices[static_cast<std::size_t>(t[vk])] + transABClip;
                            if (isPointInsideSelectedSolids(meshA, activeSolidIndicesA, bv))
                                submergedBInA.push_back(bv);
                        }
                    }
                    const std::size_t stepB = std::max<std::size_t>(1, candTrisB.size() / candSampleBudget);
                    for (std::size_t idx = 0; idx < candTrisB.size(); idx += stepB)
                    {
                        const auto& t = meshB.triangles[static_cast<std::size_t>(candTrisB[idx])];
                        const Eigen::Vector3d b0 = rotAB * meshB.vertices[static_cast<std::size_t>(t[0])] + transABClip;
                        const Eigen::Vector3d b1 = rotAB * meshB.vertices[static_cast<std::size_t>(t[1])] + transABClip;
                        const Eigen::Vector3d b2 = rotAB * meshB.vertices[static_cast<std::size_t>(t[2])] + transABClip;
                        const Eigen::Vector3d mid = (b0 + b1 + b2) / 3.0;
                        if (isPointInsideSelectedSolids(meshA, activeSolidIndicesA, b0)) submergedBInA.push_back(b0);
                        if (isPointInsideSelectedSolids(meshA, activeSolidIndicesA, b1)) submergedBInA.push_back(b1);
                        if (isPointInsideSelectedSolids(meshA, activeSolidIndicesA, b2)) submergedBInA.push_back(b2);
                        if (isPointInsideSelectedSolids(meshA, activeSolidIndicesA, mid)) submergedBInA.push_back(mid);
                    }
                }

                if (!out.usedBooleanPreview)
                {
                    out.interferenceVolumeMm3 = computeSelectedSolidPairsOverlapVolumeMm3(
                        meshA, meshB, activeClosedPairs, rotBA, absRotBA, transBAClip, rotAB, transABClip,
                        std::max(3, sweepVoxelRes));
                }
            }
            else
            {
                const bool denseComplexPair = (candTrisA.size() + candTrisB.size() > 1200)
                                           || (meshA.triangles.size() + meshB.triangles.size() > 4000);
                const int subdivDepth = denseComplexPair ? 0 : 2;

                std::vector<std::array<Eigen::Vector3d, 3>> clippedInB;
                clippedInB.reserve(hitTriSetA.size() * 4 + hitTriSetB.size() * 4 + 32);

                // 4a) A 的面片裁剪保留在 B 内部的部分
                const std::size_t strideA = denseComplexPair ? std::max<std::size_t>(1, candTrisA.size() / 300) : 1;
                for (std::size_t i = 0; i < candTrisA.size(); i += strideA)
                {
                    const int taIdx = candTrisA[i];
                    const auto& t = meshA.triangles[static_cast<std::size_t>(taIdx)];
                    const Eigen::Vector3d a0 = rotBA * meshA.vertices[static_cast<std::size_t>(t[0])] + transBAClip;
                    const Eigen::Vector3d a1 = rotBA * meshA.vertices[static_cast<std::size_t>(t[1])] + transBAClip;
                    const Eigen::Vector3d a2 = rotBA * meshA.vertices[static_cast<std::size_t>(t[2])] + transBAClip;
                    const bool straddles = (hitTriSetA.count(taIdx) > 0);
                    clipTriangleAgainstLocalMesh(a0, a1, a2, straddles, overlapMinInB, overlapMaxInB,
                                                 meshB, clippedInB, submergedAInB, subdivDepth);
                }

                // 4b) B 的面片在 A 参考系下裁剪保留在 A 内部的部分，再映射回 B 参考系
                std::vector<std::array<Eigen::Vector3d, 3>> clippedBInA;
                clippedBInA.reserve(hitTriSetB.size() * 4 + 16);
                const std::size_t strideB = denseComplexPair ? std::max<std::size_t>(1, candTrisB.size() / 300) : 1;
                for (std::size_t i = 0; i < candTrisB.size(); i += strideB)
                {
                    const int tbIdx = candTrisB[i];
                    const auto& t = meshB.triangles[static_cast<std::size_t>(tbIdx)];
                    const Eigen::Vector3d b0InA = rotAB * meshB.vertices[static_cast<std::size_t>(t[0])] + transABClip;
                    const Eigen::Vector3d b1InA = rotAB * meshB.vertices[static_cast<std::size_t>(t[1])] + transABClip;
                    const Eigen::Vector3d b2InA = rotAB * meshB.vertices[static_cast<std::size_t>(t[2])] + transABClip;
                    const bool straddles = (hitTriSetB.count(tbIdx) > 0);
                    clipTriangleAgainstLocalMesh(b0InA, b1InA, b2InA, straddles, overlapMinInA, overlapMaxInA,
                                                 meshA, clippedBInA, submergedBInA, subdivDepth);
                }
                for (const auto& triInA : clippedBInA)
                {
                    clippedInB.push_back({
                        rotBA * triInA[0] + transBAClip,
                        rotBA * triInA[1] + transBAClip,
                        rotBA * triInA[2] + transBAClip
                    });
                }

                // 严格按活跃闭合子实体重叠对执行 12x12x12 高精度体素体积积分
                if (!out.usedBooleanPreview)
                {
                    out.interferenceVolumeMm3 = computeSelectedSolidPairsOverlapVolumeMm3(
                        meshA, meshB, activeClosedPairs, rotBA, absRotBA, transBAClip, rotAB, transABClip, 12);
                }

                // 统一将相交体表面法向校准为朝向交集体外部，生成高精度半透明红区预览网格
                if (!clippedInB.empty())
                {
                    Eigen::Vector3d centerB = Eigen::Vector3d::Zero();
                    for (const auto& tri : clippedInB)
                        centerB += (tri[0] + tri[1] + tri[2]) / 3.0;
                    centerB /= static_cast<double>(clippedInB.size());

                    QVector<QVector3D> allWorldTris;
                    allWorldTris.reserve(static_cast<int>(clippedInB.size() * 3));

                    for (auto& tri : clippedInB)
                    {
                        const Eigen::Vector3d cr = (tri[1] - tri[0]).cross(tri[2] - tri[0]);
                        const double crLen = cr.norm();
                        if (crLen <= 1e-12)
                            continue;
                        const Eigen::Vector3d n = cr / crLen;
                        const Eigen::Vector3d mid = (tri[0] + tri[1] + tri[2]) / 3.0;
                        bool flip = false;
                        if (!denseComplexPair)
                        {
                            const double probeStep = std::clamp(0.02 * std::sqrt(crLen), 5e-4, 0.08);
                            const Eigen::Vector3d pPlusB = mid + probeStep * n;
                            const Eigen::Vector3d pMinusB = mid - probeStep * n;
                            const bool plusInBoth = isPointInsideSelectedSolids(meshB, activeSolidIndicesB, pPlusB)
                                                 && isPointInsideSelectedSolids(meshA, activeSolidIndicesA, rotAB * pPlusB + transABClip);
                            const bool minusInBoth = isPointInsideSelectedSolids(meshB, activeSolidIndicesB, pMinusB)
                                                  && isPointInsideSelectedSolids(meshA, activeSolidIndicesA, rotAB * pMinusB + transABClip);
                            if (plusInBoth && !minusInBoth)
                                flip = true;
                            else if (plusInBoth == minusInBoth && n.dot(mid - centerB) < 0.0)
                                flip = true;
                        }
                        else if (n.dot(mid - centerB) < 0.0)
                        {
                            flip = true;
                        }

                        if (flip)
                            std::swap(tri[1], tri[2]);

                        allWorldTris.append(toQVec3(poseB * tri[0]));
                        allWorldTris.append(toQVec3(poseB * tri[1]));
                        allWorldTris.append(toQVec3(poseB * tri[2]));
                    }

                    if (!out.usedBooleanPreview)
                    {
                        if (out.interferenceVolumeMm3 <= 1e-6 && !denseComplexPair)
                            out.interferenceVolumeMm3 = computeOrientedClosedVolumeMm3(allWorldTris);
                        const int maxVerts = std::max(300, maxHighlightTriangles * 3);
                        if (allWorldTris.size() <= maxVerts)
                            out.highlightTriangles = std::move(allWorldTris);
                        else
                        {
                            out.highlightTriangles.reserve(maxVerts);
                            const int totalTris = allWorldTris.size() / 3;
                            const int keepTris = maxVerts / 3;
                            for (int k = 0; k < keepTris; ++k)
                            {
                                const int srcT = static_cast<int>((static_cast<long long>(k) * totalTris) / keepTris);
                                out.highlightTriangles.append(allWorldTris[3 * srcT]);
                                out.highlightTriangles.append(allWorldTris[3 * srcT + 1]);
                                out.highlightTriangles.append(allWorldTris[3 * srcT + 2]);
                            }
                        }
                    }
                }
            }
        }

        // 快速扫掠态或开放薄壳下直接复用双 BVH 已命中的相交三角片生成即时红区高亮（零额外射线开销）
        if (out.highlightTriangles.isEmpty())
        {
            const int maxOutVerts = sweepTriCap * 3;
            auto appendHitTriA = [&](int taIdx) {
                if (out.highlightTriangles.size() >= maxOutVerts)
                    return false;
                const auto& t = meshA.triangles[static_cast<std::size_t>(taIdx)];
                out.highlightTriangles.append(toQVec3(poseA * meshA.vertices[static_cast<std::size_t>(t[0])]));
                out.highlightTriangles.append(toQVec3(poseA * meshA.vertices[static_cast<std::size_t>(t[1])]));
                out.highlightTriangles.append(toQVec3(poseA * meshA.vertices[static_cast<std::size_t>(t[2])]));
                return true;
            };
            auto appendHitTriB = [&](int tbIdx) {
                if (out.highlightTriangles.size() >= maxOutVerts)
                    return false;
                const auto& t = meshB.triangles[static_cast<std::size_t>(tbIdx)];
                out.highlightTriangles.append(toQVec3(poseB * meshB.vertices[static_cast<std::size_t>(t[0])]));
                out.highlightTriangles.append(toQVec3(poseB * meshB.vertices[static_cast<std::size_t>(t[1])]));
                out.highlightTriangles.append(toQVec3(poseB * meshB.vertices[static_cast<std::size_t>(t[2])]));
                return true;
            };

            if (buildInterferencePreview)
            {
                for (int taIdx : hitTriSetA) { if (!appendHitTriA(taIdx)) break; }
                for (int tbIdx : hitTriSetB) { if (!appendHitTriB(tbIdx)) break; }
            }
            else
            {
                for (int taIdx : hitTrisA) { if (!appendHitTriA(taIdx)) break; }
                for (int tbIdx : hitTrisB) { if (!appendHitTriB(tbIdx)) break; }
            }
        }

        // 5) 求最深穿透点对与精确穿透深度（基于浸入点到活跃对偶子实体边界最短距离 + 精确修剪曲面法向投影）
        double deepestPenMm = 0.0;
        Eigen::Vector3d witnessWorldA = poseB * bestAInB;
        Eigen::Vector3d witnessWorldB = poseB * bestBInB;

        auto evalSubmergedCandidates = [&](const std::vector<Eigen::Vector3d>& ptsInOpp,
                                           const NeutralSurfaceMesh& oppMesh,
                                           const std::vector<int>& activeOppSolids,
                                           const Eigen::Isometry3d& poseOpp,
                                           bool ptsBelongToA) {
            if (ptsInOpp.empty())
                return;
            const std::size_t maxEvalPts = allowHitSaturation ? 160 : 1024;
            const std::size_t stride = std::max<std::size_t>(1, ptsInOpp.size() / maxEvalPts);
            int bestCandIdx = -1;
            double bestMeshDepth = deepestPenMm;
            Eigen::Vector3d bestOppSurface = Eigen::Vector3d::Zero();
            int bestOppTri = -1;

            for (std::size_t idx = 0; idx < ptsInOpp.size(); idx += stride)
            {
                Eigen::Vector3d qSurf;
                int tIdx = -1;
                const double d = closestPointOnSelectedSolidsBvh(
                    oppMesh, activeOppSolids, ptsInOpp[idx], qSurf, &tIdx);
                if (std::isfinite(d) && d > bestMeshDepth)
                {
                    bestMeshDepth = d;
                    bestCandIdx = static_cast<int>(idx);
                    bestOppSurface = qSurf;
                    bestOppTri = tIdx;
                }
            }

            if (bestCandIdx < 0)
                return;

            Eigen::Vector3d deepPt = ptsInOpp[static_cast<std::size_t>(bestCandIdx)];
            Eigen::Vector3d surfPt = bestOppSurface;
            double refinedDepth = bestMeshDepth;

            if (refineExactCad && engineHandle)
            {
                const int fid = (bestOppTri >= 0 && static_cast<std::size_t>(bestOppTri) < oppMesh.triangleFaceIds.size())
                    ? oppMesh.triangleFaceIds[static_cast<std::size_t>(bestOppTri)] : -1;
                const int sid = (bestOppTri >= 0 && static_cast<std::size_t>(bestOppTri) < oppMesh.triangleSolidIds.size())
                    ? oppMesh.triangleSolidIds[static_cast<std::size_t>(bestOppTri)] : -1;

                const double depthTol = std::max(1.5, 0.25 * bestMeshDepth);
                bool insideConfirmed = true;
                if (isRealOccSolidId(sid) && oppMesh.triangles.size() <= 300 && pointInSolidLocalBound(oppMesh, sid, deepPt))
                {
                    try
                    {
                        const EventDispatcher::mGeoObjectRef sRef(GeoNeutralData::GN_ShapeType::Solid, sid);
                        const auto cls = engineHandle->classifyPointInSolid(sRef, toGnPoint(deepPt), 1e-5);
                        insideConfirmed = (cls == EventDispatcher::mGeoClassification::In);
                    }
                    catch (...)
                    {
                    }
                }

                if (insideConfirmed)
                {
                    bool faceRefined = false;
                    if (fid > 0)
                    {
                        Eigen::Vector3d exactSurf;
                        double exactDist = 0.0;
                        if (projectPointOntoTrimmedFace(engineHandle, fid, deepPt, exactSurf, exactDist, false)
                            && exactDist > 0.0
                            && std::abs(exactDist - bestMeshDepth) <= depthTol)
                        {
                            surfPt = exactSurf;
                            refinedDepth = exactDist;
                            out.refinedByExactProximity = true;
                            faceRefined = true;
                        }
                    }

                    // 仅当单面投影未命中且实体面片规模紧凑时回退实体距离求值
                    if (!faceRefined && isRealOccSolidId(sid) && oppMesh.triangles.size() <= 250)
                    {
                        try
                        {
                            const EventDispatcher::mGeoObjectRef sRef(GeoNeutralData::GN_ShapeType::Solid, sid);
                            const double dShape = engineHandle->distancePointToShape(sRef, toGnPoint(deepPt));
                            if (dShape > 0.0 && std::isfinite(dShape)
                                && std::abs(dShape - bestMeshDepth) <= depthTol)
                            {
                                const Eigen::Vector3d dir = surfPt - deepPt;
                                const double dNorm = dir.norm();
                                if (dNorm > kEps)
                                    surfPt = deepPt + dir * (dShape / dNorm);
                                refinedDepth = dShape;
                                out.refinedByExactProximity = true;
                            }
                        }
                        catch (...)
                        {
                        }
                    }
                }
            }

            if (refinedDepth >= deepestPenMm)
            {
                deepestPenMm = refinedDepth;
                if (ptsBelongToA)
                {
                    witnessWorldA = poseOpp * deepPt;
                    witnessWorldB = poseOpp * surfPt;
                }
                else
                {
                    witnessWorldA = poseOpp * surfPt;
                    witnessWorldB = poseOpp * deepPt;
                }
            }
        };

        evalSubmergedCandidates(submergedAInB, meshB, activeSolidIndicesB, poseB, true);
        evalSubmergedCandidates(submergedBInA, meshA, activeSolidIndicesA, poseA, false);

        if (deepestPenMm <= 1e-6)
        {
            deepestPenMm = std::clamp(0.15 * maxMeshPenEst, 1e-2, 4.0);
            const Eigen::Vector3d hitMidB = 0.5 * (bestAInB + bestBInB);
            Eigen::Vector3d hitNormalB(0.0, 0.0, 1.0);
            if (bestTriB >= 0 && static_cast<std::size_t>(bestTriB) < meshB.triangles.size())
            {
                const auto& tb = meshB.triangles[static_cast<std::size_t>(bestTriB)];
                const Eigen::Vector3d cr = (meshB.vertices[static_cast<std::size_t>(tb[1])]
                                          - meshB.vertices[static_cast<std::size_t>(tb[0])]).cross(
                                            meshB.vertices[static_cast<std::size_t>(tb[2])]
                                          - meshB.vertices[static_cast<std::size_t>(tb[0])]);
                if (cr.norm() > kEps)
                    hitNormalB = cr.normalized();
            }
            witnessWorldA = poseB * (hitMidB - 0.5 * deepestPenMm * hitNormalB);
            witnessWorldB = poseB * (hitMidB + 0.5 * deepestPenMm * hitNormalB);
        }
        if (out.interferenceVolumeMm3 <= 1e-6 && intersectPatchAreaMm2 > 0.0)
            out.interferenceVolumeMm3 = std::min(250000.0, 0.35 * intersectPatchAreaMm2 * deepestPenMm);

        out.penetrationDepthMm = deepestPenMm;
        out.minDistanceMm = -deepestPenMm;
        out.witnessPointA = toQVec3(witnessWorldA);
        out.witnessPointB = toQVec3(witnessWorldB);
        return out;
    }
    } // namespace

    bool MotionClearanceInspector::runDynamicCheck(
        ModelData::mModelData* model,
        const MotionModelRecord& rec,
        int scenarioId,
        const MechMotionData::mMotionResultData* resultData,
        const ClearanceCheckOptions& options,
        DynamicClearanceReport& outReport,
        QString& outError,
        const std::function<void(int, int)>& progressCallback)
    {
        outReport = DynamicClearanceReport{};
        outError.clear();

        if (!resultData || resultData->m_frames.empty())
        {
            outError = QStringLiteral("当前求解方案尚无运动结果帧，请先完成动力学或运动学求解。");
            return false;
        }

        std::vector<int> uniqueA;
        std::vector<int> uniqueB;
        {
            std::set<int> setA(options.groupABodyIds.begin(), options.groupABodyIds.end());
            std::set<int> setB(options.groupBBodyIds.begin(), options.groupBBodyIds.end());
            uniqueA.assign(setA.begin(), setA.end());
            uniqueB.assign(setB.begin(), setB.end());
        }
        if (uniqueA.empty() || uniqueB.empty())
        {
            outError = QStringLiteral("请至少在组 A 与组 B 中各选择一个运动体。");
            return false;
        }

        bool hasDistinctPair = false;
        for (int a : uniqueA)
        {
            for (int b : uniqueB)
            {
                if (a != b)
                {
                    hasDistinctPair = true;
                    break;
                }
            }
            if (hasDistinctPair)
                break;
        }
        if (!hasDistinctPair)
        {
            outError = QStringLiteral("组 A 与组 B 不能仅包含同一个运动体。");
            return false;
        }

        // 1) 一次性构建参与运动体的中性表面网格与局部常驻 BVH/OBB 空间加速树
        std::map<int, const MechMotionData::mMotionFlexBodyData*> flexBodyMap;
        for (const auto& fb : resultData->m_flexBodies)
        {
            if (fb.m_bodyId >= 0)
                flexBodyMap[fb.m_bodyId] = &fb;
        }

        std::map<int, NeutralSurfaceMesh> bodyMeshes;
        std::set<int> flexNodeMeshBodies;
        std::set<int> allBodyIds(uniqueA.begin(), uniqueA.end());
        allBodyIds.insert(uniqueB.begin(), uniqueB.end());

        for (int bid : allBodyIds)
        {
            NeutralSurfaceMesh m;
            bool builtFromFlex = false;

            // 柔性体（AutoFlex / MNF）优先从其有限元参考节点与外表面三角网构建，确保与逐帧变形节点 m_nodePositions 严格一一对应
            const auto fbIt = flexBodyMap.find(bid);
            if (fbIt != flexBodyMap.end() && fbIt->second
                && fbIt->second->m_nodeX0.size() >= 9 && fbIt->second->m_surfaceTris.size() >= 3)
            {
                const auto& fb = *fbIt->second;
                m.bodyId = bid;
                m.bodyName = fb.m_name.trimmed();
                if (m.bodyName.isEmpty())
                {
                    if (auto* bObj = rec.bodies.getData(bid))
                        m.bodyName = bObj->getName();
                    if (m.bodyName.isEmpty())
                        m.bodyName = QStringLiteral("柔性体_%1").arg(bid);
                }
                const int nNodes = fb.m_nodeX0.size() / 3;
                m.vertices.resize(static_cast<std::size_t>(nNodes));
                for (int ni = 0; ni < nNodes; ++ni)
                {
                    m.vertices[static_cast<std::size_t>(ni)] = Eigen::Vector3d(
                        fb.m_nodeX0[3 * ni], fb.m_nodeX0[3 * ni + 1], fb.m_nodeX0[3 * ni + 2]);
                }
                for (int ti = 0; ti + 2 < fb.m_surfaceTris.size(); ti += 3)
                {
                    const int i0 = fb.m_surfaceTris[ti];
                    const int i1 = fb.m_surfaceTris[ti + 1];
                    const int i2 = fb.m_surfaceTris[ti + 2];
                    if (i0 >= 0 && i1 >= 0 && i2 >= 0 && i0 < nNodes && i1 < nNodes && i2 < nNodes)
                        m.triangles.push_back({i0, i1, i2});
                }
                m.triangleFaceIds.assign(m.triangles.size(), -1);
                m.triangleSolidIds.assign(m.triangles.size(), 1);
                m.buildSpatialAcceleration();
                if (!m.empty())
                {
                    bodyMeshes.emplace(bid, std::move(m));
                    flexNodeMeshBodies.insert(bid);
                    builtFromFlex = true;
                }
            }

            if (!builtFromFlex)
            {
                QString meshErr;
                if (extractBodySurfaceMesh(model, rec, bid, m, &meshErr))
                    bodyMeshes.emplace(bid, std::move(m));
            }
        }

        std::vector<int> activeA;
        std::vector<int> activeB;
        for (int a : uniqueA) if (bodyMeshes.count(a)) activeA.push_back(a);
        for (int b : uniqueB) if (bodyMeshes.count(b)) activeB.push_back(b);
        if (activeA.empty() || activeB.empty())
        {
            outError = QStringLiteral("所选运动体未关联有效的三维几何部件或表面网格。");
            return false;
        }

        std::map<int, QVector3D> initialComMap;
        for (int bid : allBodyIds)
        {
            if (auto* body = rec.bodies.getData(bid))
                initialComMap[bid] = body->getCenterOfMass();
            else
                initialComMap[bid] = QVector3D(0.0f, 0.0f, 0.0f);
        }

        const int totalFrames = static_cast<int>(resultData->m_frames.size());
        const int stride = std::max(1, options.frameStride);
        std::vector<int> frameIndices;
        frameIndices.reserve(static_cast<std::size_t>((totalFrames + stride - 1) / stride + 1));
        for (int f = 0; f < totalFrames; f += stride)
            frameIndices.push_back(f);
        if (frameIndices.back() != totalFrames - 1)
            frameIndices.push_back(totalFrames - 1);

        GeoServer::mGeoEngineHandle* geoEngine =
            (model && model->getGeoEngineDataMgr()) ? &model->getGeoEngineDataMgr()->engine() : nullptr;

        auto poseOfBodyAtFrame = [&](int bid, int frameIdx) -> Eigen::Isometry3d {
            const auto& frame = resultData->m_frames[static_cast<std::size_t>(frameIdx)];
            const auto tfIt = frame.m_bodyTransforms.find(bid);
            if (tfIt != frame.m_bodyTransforms.end())
                return qMatrixToIsometry(tfIt->second);

            const auto comIt = initialComMap.find(bid);
            const QVector3D initCom = (comIt != initialComMap.end()) ? comIt->second : QVector3D(0.0f, 0.0f, 0.0f);
            QMatrix4x4 mat;
            if (MechMainWindow::mMotionResultQueryService::getBodyMatrix(
                    resultData, bid, initCom, frame.m_time, mat))
            {
                return qMatrixToIsometry(mat);
            }
            return Eigen::Isometry3d::Identity();
        };

        auto syncFrameBodyStatesForThread = [&](int frameIdx,
                                                std::map<int, NeutralSurfaceMesh>& flexMeshesSlot,
                                                std::map<int, Eigen::Isometry3d>& outPoses) {
            outPoses.clear();
            for (int bid : allBodyIds)
            {
                if (!bodyMeshes.count(bid))
                    continue;
                const auto fbIt = flexBodyMap.find(bid);
                if (fbIt != flexBodyMap.end() && fbIt->second && frameIdx >= 0 && frameIdx < fbIt->second->m_frames.size())
                {
                    const auto& fb = *fbIt->second;
                    const auto& ff = fb.m_frames[frameIdx];
                    if (flexNodeMeshBodies.count(bid))
                    {
                        auto flexMeshIt = flexMeshesSlot.find(bid);
                        if (flexMeshIt != flexMeshesSlot.end()
                            && flexMeshIt->second.refitDeformedVertices(ff.m_nodePositions))
                        {
                            outPoses[bid] = Eigen::Isometry3d::Identity();
                            continue;
                        }
                    }
                    if (ff.m_interfacePose.size() >= 7 && fb.m_interfacePose0.size() >= 7)
                    {
                        const Eigen::Vector3d p0(fb.m_interfacePose0[0], fb.m_interfacePose0[1], fb.m_interfacePose0[2]);
                        Eigen::Quaterniond q0(fb.m_interfacePose0[3], fb.m_interfacePose0[4], fb.m_interfacePose0[5], fb.m_interfacePose0[6]);
                        if (q0.squaredNorm() > 1e-24) q0.normalize(); else q0 = Eigen::Quaterniond::Identity();

                        const Eigen::Vector3d pt(ff.m_interfacePose[0], ff.m_interfacePose[1], ff.m_interfacePose[2]);
                        Eigen::Quaterniond qt(ff.m_interfacePose[3], ff.m_interfacePose[4], ff.m_interfacePose[5], ff.m_interfacePose[6]);
                        if (qt.squaredNorm() > 1e-24) qt.normalize(); else qt = Eigen::Quaterniond::Identity();

                        const Eigen::Matrix3d dR = (qt * q0.conjugate()).toRotationMatrix();
                        Eigen::Isometry3d tf = Eigen::Isometry3d::Identity();
                        tf.linear() = dR;
                        tf.translation() = pt - dR * p0;
                        outPoses[bid] = tf;
                        continue;
                    }
                }
                outPoses[bid] = poseOfBodyAtFrame(bid, frameIdx);
            }
        };

        auto cloneFlexMeshes = [&]() -> std::map<int, NeutralSurfaceMesh> {
            std::map<int, NeutralSurfaceMesh> copy;
            for (int bid : flexNodeMeshBodies)
            {
                const auto it = bodyMeshes.find(bid);
                if (it != bodyMeshes.end())
                    copy.emplace(bid, it->second);
            }
            return copy;
        };

        outReport.scenarioId = scenarioId;
        outReport.groupABodyIds = activeA;
        outReport.groupBBodyIds = activeB;
        outReport.safetyThresholdMm = options.safetyThresholdMm;
        outReport.frameStride = stride;
        outReport.totalSampledFrames = static_cast<int>(frameIndices.size());

        const std::size_t nSamples = frameIndices.size();
        outReport.samples.resize(nSamples);

        const double refineDistanceCutoff = std::max(
            options.safetyThresholdMm * 2.5,
            options.safetyThresholdMm + options.exactRefineMarginMm);

        const bool useSweepSaturation = (nSamples >= 160);
        const int fastSweepVoxelRes = (nSamples > 400) ? 4 : 7;

        auto evaluateSampleAt = [&](std::size_t sIdx,
                                    std::map<int, NeutralSurfaceMesh>& flexMeshesSlot,
                                    std::map<int, Eigen::Isometry3d>& framePoses,
                                    GeoServer::mGeoEngineHandle* engineForEval,
                                    bool allowExactCad,
                                    bool buildPreview,
                                    bool allowSaturation,
                                    int voxelRes,
                                    int& ioHintA,
                                    int& ioHintB) -> FrameClearanceSample {
            const int fIdx = frameIndices[sIdx];
            const double tSec = resultData->m_frames[static_cast<std::size_t>(fIdx)].m_time;

            syncFrameBodyStatesForThread(fIdx, flexMeshesSlot, framePoses);

            auto meshOf = [&](int bid) -> const NeutralSurfaceMesh& {
                if (flexNodeMeshBodies.count(bid))
                {
                    const auto fit = flexMeshesSlot.find(bid);
                    if (fit != flexMeshesSlot.end())
                        return fit->second;
                }
                return bodyMeshes.at(bid);
            };

            struct CandidateBodyPair
            {
                int idA = -1;
                int idB = -1;
                double obbLowerMm = 0.0;
            };
            std::vector<CandidateBodyPair> pairs;
            pairs.reserve(activeA.size() * activeB.size());
            for (int idA : activeA)
            {
                for (int idB : activeB)
                {
                    if (idA == idB)
                        continue;
                    const double lb = obbDistanceLowerBound(
                        meshOf(idA).obb, framePoses.at(idA),
                        meshOf(idB).obb, framePoses.at(idB));
                    pairs.push_back({idA, idB, lb});
                }
            }
            // 按 OBB 下界排序，并在 OBB 等距重叠时优先检测上一帧最近/发生干涉的构件对，以最早收缩全帧距离上界至 0
            std::sort(pairs.begin(), pairs.end(), [&](const CandidateBodyPair& l, const CandidateBodyPair& r) {
                if (std::abs(l.obbLowerMm - r.obbLowerMm) > 1e-4)
                    return l.obbLowerMm < r.obbLowerMm;
                const bool lHint = (l.idA == ioHintA && l.idB == ioHintB);
                const bool rHint = (r.idA == ioHintA && r.idB == ioHintB);
                if (lHint != rHint)
                    return lHint;
                return (l.idA != r.idA) ? (l.idA < r.idA) : (l.idB < r.idB);
            });

            FrameClearanceSample frameBest;
            frameBest.frameIndex = fIdx;
            frameBest.timeSec = tSec;
            frameBest.minDistanceMm = std::numeric_limits<double>::infinity();
            frameBest.bvhLowerBoundMm = pairs.empty() ? 0.0 : pairs.front().obbLowerMm;

            const int triCap = buildPreview
                ? std::max(300, options.maxHighlightTriangles)
                : std::clamp(options.maxHighlightTriangles, 60, 240);
            QVector<QVector3D> mergedHighlightTris;
            double totalInterferenceVolMm3 = 0.0;
            bool anyInterference = false;

            for (const auto& pr : pairs)
            {
                if (!anyInterference && pr.obbLowerMm > frameBest.minDistanceMm)
                    continue;
                if (anyInterference && pr.obbLowerMm > 1e-3)
                    continue;

                const bool doExact = allowExactCad
                                  && engineForEval != nullptr
                                  && (pr.obbLowerMm <= refineDistanceCutoff);
                const double distUpperMm = anyInterference ? 0.0 : frameBest.minDistanceMm;

                FrameClearanceSample cand = evaluateFramePairWithPrune(
                    fIdx,
                    tSec,
                    meshOf(pr.idA),
                    framePoses.at(pr.idA),
                    meshOf(pr.idB),
                    framePoses.at(pr.idB),
                    engineForEval,
                    doExact,
                    buildPreview,
                    options.maxHighlightTriangles,
                    distUpperMm,
                    allowSaturation,
                    voxelRes);

                if (cand.hasInterference)
                {
                    anyInterference = true;
                    totalInterferenceVolMm3 += cand.interferenceVolumeMm3;
                    if (mergedHighlightTris.size() < triCap * 3 && !cand.highlightTriangles.isEmpty())
                    {
                        const int remain = triCap * 3 - mergedHighlightTris.size();
                        for (int k = 0; k < std::min(remain, cand.highlightTriangles.size()); ++k)
                            mergedHighlightTris.append(cand.highlightTriangles[k]);
                    }
                    if (!frameBest.hasInterference || cand.minDistanceMm < frameBest.minDistanceMm)
                    {
                        frameBest = std::move(cand);
                    }
                    else
                    {
                        frameBest.refinedByExactProximity =
                            frameBest.refinedByExactProximity || cand.refinedByExactProximity;
                        frameBest.usedBooleanPreview =
                            frameBest.usedBooleanPreview || cand.usedBooleanPreview;
                    }
                }
                else if (!anyInterference && cand.minDistanceMm < frameBest.minDistanceMm)
                {
                    frameBest = std::move(cand);
                }
            }

            if (anyInterference)
            {
                frameBest.hasInterference = true;
                frameBest.interferenceVolumeMm3 = totalInterferenceVolMm3;
                frameBest.highlightTriangles = std::move(mergedHighlightTris);
            }
            if (!std::isfinite(frameBest.minDistanceMm))
                frameBest.minDistanceMm = 0.0;

            if (frameBest.closestBodyAId >= 0 && frameBest.closestBodyBId >= 0)
            {
                ioHintA = frameBest.closestBodyAId;
                ioHintB = frameBest.closestBodyBId;
            }

            frameBest.isWarning = frameBest.hasInterference
                               || (frameBest.minDistanceMm <= options.safetyThresholdMm);
            return frameBest;
        };

        auto isCancelled = [&]() -> bool {
            return options.cancelFlag && options.cancelFlag->load(std::memory_order_relaxed);
        };

        std::map<int, NeutralSurfaceMesh> mainFlexMeshes = cloneFlexMeshes();
        std::map<int, Eigen::Isometry3d> mainPoses;
        int mainHintA = -1;
        int mainHintB = -1;

        // 2) 全行程扫掠：少帧工况单线程直通；多帧工况启动多线程无锁双层 BVH 并行扫掠 + 主线程关键极值帧精确 B-Rep 精化
        if (nSamples < 24)
        {
            for (std::size_t sIdx = 0; sIdx < nSamples; ++sIdx)
            {
                if (isCancelled())
                {
                    outError = QStringLiteral("已取消干涉与间隙检查。");
                    return false;
                }
                if (progressCallback)
                    progressCallback(static_cast<int>(sIdx), static_cast<int>(nSamples));
                outReport.samples[sIdx] = evaluateSampleAt(
                    sIdx, mainFlexMeshes, mainPoses, geoEngine,
                    options.refineCloseFramesWithExactCad, false, false, 7, mainHintA, mainHintB);
            }
        }
        else
        {
            const int hwConcurrency = static_cast<int>(std::thread::hardware_concurrency());
            const int totalThreads = std::clamp(hwConcurrency > 0 ? hwConcurrency : 4, 2, 12);
            const int numWorkers = std::min<int>(totalThreads - 1, static_cast<int>((nSamples + 7) / 8));

            std::atomic<std::size_t> nextSample{0};
            std::atomic<int> completedSamples{0};

            std::vector<std::thread> workers;
            workers.reserve(static_cast<std::size_t>(std::max(0, numWorkers)));
            for (int w = 0; w < numWorkers; ++w)
            {
                workers.emplace_back([&, localFlex = cloneFlexMeshes()]() mutable {
                    std::map<int, Eigen::Isometry3d> localPoses;
                    int hintA = -1;
                    int hintB = -1;
                    constexpr std::size_t kWorkerChunk = 4;
                    while (!isCancelled())
                    {
                        const std::size_t start = nextSample.fetch_add(kWorkerChunk, std::memory_order_relaxed);
                        if (start >= nSamples)
                            break;
                        const std::size_t stop = std::min(nSamples, start + kWorkerChunk);
                        for (std::size_t idx = start; idx < stop; ++idx)
                        {
                            if (isCancelled())
                                break;
                            outReport.samples[idx] = evaluateSampleAt(
                                idx, localFlex, localPoses, nullptr,
                                false, false, useSweepSaturation, fastSweepVoxelRes, hintA, hintB);
                            completedSamples.fetch_add(1, std::memory_order_relaxed);
                        }
                    }
                });
            }

            // 主线程协同分担计算并安全触发 UI 进度回调（绝不跨线程访问 Qt 控件或几何内核句柄）
            constexpr std::size_t kMainChunk = 2;
            while (!isCancelled())
            {
                if (progressCallback)
                    progressCallback(completedSamples.load(std::memory_order_relaxed), static_cast<int>(nSamples));
                const std::size_t start = nextSample.fetch_add(kMainChunk, std::memory_order_relaxed);
                if (start >= nSamples)
                    break;
                const std::size_t stop = std::min(nSamples, start + kMainChunk);
                for (std::size_t idx = start; idx < stop; ++idx)
                {
                    if (isCancelled())
                        break;
                    outReport.samples[idx] = evaluateSampleAt(
                        idx, mainFlexMeshes, mainPoses, nullptr,
                        false, false, useSweepSaturation, fastSweepVoxelRes, mainHintA, mainHintB);
                    completedSamples.fetch_add(1, std::memory_order_relaxed);
                }
            }

            while (!isCancelled() && completedSamples.load(std::memory_order_relaxed) < static_cast<int>(nSamples))
            {
                if (progressCallback)
                    progressCallback(completedSamples.load(std::memory_order_relaxed), static_cast<int>(nSamples));
                std::this_thread::sleep_for(std::chrono::milliseconds(8));
            }

            for (auto& th : workers)
            {
                if (th.joinable())
                    th.join();
            }

            if (isCancelled())
            {
                outError = QStringLiteral("已取消干涉与间隙检查。");
                return false;
            }

            // 2b) 主线程对全局极小值与局部波谷/最深穿透与峰值体积关键帧执行无截断精细复核及精确 B-Rep 邻近度精化
            {
                double bestSafeDist = std::numeric_limits<double>::infinity();
                for (const auto& s : outReport.samples)
                {
                    if (!s.hasInterference && s.minDistanceMm < bestSafeDist)
                        bestSafeDist = s.minDistanceMm;
                }

                std::vector<std::size_t> safeCandidates;
                std::vector<std::size_t> penCandidates;
                std::vector<std::size_t> volCandidates;
                const double safeWindow = std::isfinite(bestSafeDist)
                    ? std::min(refineDistanceCutoff, bestSafeDist + std::max(2.0, 0.25 * std::abs(bestSafeDist)))
                    : refineDistanceCutoff;

                for (std::size_t i = 0; i < nSamples; ++i)
                {
                    const auto& s = outReport.samples[i];
                    const bool isLocalMin =
                        (i == 0 || s.minDistanceMm <= outReport.samples[i - 1].minDistanceMm + 1e-6)
                        && (i + 1 == nSamples || s.minDistanceMm <= outReport.samples[i + 1].minDistanceMm + 1e-6);
                    if (!s.hasInterference)
                    {
                        if (options.refineCloseFramesWithExactCad && geoEngine != nullptr
                            && s.minDistanceMm <= safeWindow && (isLocalMin || s.minDistanceMm <= bestSafeDist + 0.5))
                        {
                            safeCandidates.push_back(i);
                        }
                    }
                    else
                    {
                        if (isLocalMin)
                            penCandidates.push_back(i);
                        const bool isLocalVolMax =
                            (i == 0 || s.interferenceVolumeMm3 >= outReport.samples[i - 1].interferenceVolumeMm3 - 1e-6)
                            && (i + 1 == nSamples || s.interferenceVolumeMm3 >= outReport.samples[i + 1].interferenceVolumeMm3 - 1e-6);
                        if (isLocalVolMax)
                            volCandidates.push_back(i);
                    }
                }

                std::sort(safeCandidates.begin(), safeCandidates.end(), [&](std::size_t a, std::size_t b) {
                    return outReport.samples[a].minDistanceMm < outReport.samples[b].minDistanceMm;
                });
                if (safeCandidates.size() > 16)
                    safeCandidates.resize(16);

                std::sort(penCandidates.begin(), penCandidates.end(), [&](std::size_t a, std::size_t b) {
                    return outReport.samples[a].minDistanceMm < outReport.samples[b].minDistanceMm;
                });
                if (penCandidates.size() > 8)
                    penCandidates.resize(8);

                std::sort(volCandidates.begin(), volCandidates.end(), [&](std::size_t a, std::size_t b) {
                    return outReport.samples[a].interferenceVolumeMm3 > outReport.samples[b].interferenceVolumeMm3;
                });
                if (volCandidates.size() > 6)
                    volCandidates.resize(6);

                std::vector<std::size_t> criticalIndices;
                auto appendUnique = [&](const std::vector<std::size_t>& src) {
                    for (std::size_t v : src)
                    {
                        if (std::find(criticalIndices.begin(), criticalIndices.end(), v) == criticalIndices.end())
                            criticalIndices.push_back(v);
                    }
                };
                appendUnique(safeCandidates);
                if (useSweepSaturation || (options.refineCloseFramesWithExactCad && geoEngine != nullptr))
                {
                    appendUnique(penCandidates);
                    if (useSweepSaturation)
                        appendUnique(volCandidates);
                }

                GeoServer::mGeoEngineHandle* refineEng =
                    options.refineCloseFramesWithExactCad ? geoEngine : nullptr;
                const int criticalVoxelRes = (nSamples > 400) ? 12 : fastSweepVoxelRes;
                for (std::size_t cIdx : criticalIndices)
                {
                    if (isCancelled())
                    {
                        outError = QStringLiteral("已取消干涉与间隙检查。");
                        return false;
                    }
                    FrameClearanceSample refined = evaluateSampleAt(
                        cIdx, mainFlexMeshes, mainPoses, refineEng,
                        options.refineCloseFramesWithExactCad, false, false, criticalVoxelRes, mainHintA, mainHintB);
                    if (!useSweepSaturation && outReport.samples[cIdx].hasInterference && refined.hasInterference)
                    {
                        refined.interferenceVolumeMm3 =
                            std::max(outReport.samples[cIdx].interferenceVolumeMm3, refined.interferenceVolumeMm3);
                    }
                    outReport.samples[cIdx] = std::move(refined);
                }
            }
        }

        // 汇总全行程统计指标（按采样时间顺序严格确定性归约）
        for (std::size_t sIdx = 0; sIdx < nSamples; ++sIdx)
        {
            const auto& s = outReport.samples[sIdx];
            if (s.hasInterference)
                ++outReport.interferenceFrameCount;
            if (s.isWarning)
                ++outReport.warningFrameCount;
            if (s.minDistanceMm < outReport.globalMinClearanceMm)
            {
                outReport.globalMinClearanceMm = s.minDistanceMm;
                outReport.worstFrameIndex = s.frameIndex;
                outReport.worstSampleIndex = static_cast<int>(sIdx);
                outReport.worstTimeSec = s.timeSec;
            }
            outReport.maxPenetrationDepthMm = std::max(outReport.maxPenetrationDepthMm, s.penetrationDepthMm);
            outReport.maxInterferenceVolumeMm3 = std::max(outReport.maxInterferenceVolumeMm3, s.interferenceVolumeMm3);
        }

        // 3) 对最危险干涉帧执行一次精确交集体裁剪，补齐全多体对高精度相交体预览网格并校准 12^3 峰值体积
        if (options.computeInterferencePreview
            && outReport.worstSampleIndex >= 0
            && static_cast<std::size_t>(outReport.worstSampleIndex) < outReport.samples.size())
        {
            auto& worstSample = outReport.samples[static_cast<std::size_t>(outReport.worstSampleIndex)];
            if (worstSample.hasInterference)
            {
                const FrameClearanceSample refinedWorst = evaluateSampleAt(
                    static_cast<std::size_t>(outReport.worstSampleIndex),
                    mainFlexMeshes,
                    mainPoses,
                    geoEngine,
                    options.refineCloseFramesWithExactCad,
                    true,
                    false,
                    12,
                    mainHintA,
                    mainHintB);
                if (!refinedWorst.highlightTriangles.isEmpty())
                    worstSample.highlightTriangles = refinedWorst.highlightTriangles;
                if (refinedWorst.minDistanceMm < worstSample.minDistanceMm)
                {
                    worstSample.minDistanceMm = refinedWorst.minDistanceMm;
                    worstSample.penetrationDepthMm = refinedWorst.penetrationDepthMm;
                    worstSample.witnessPointA = refinedWorst.witnessPointA;
                    worstSample.witnessPointB = refinedWorst.witnessPointB;
                    outReport.globalMinClearanceMm =
                        std::min(outReport.globalMinClearanceMm, worstSample.minDistanceMm);
                    outReport.maxPenetrationDepthMm =
                        std::max(outReport.maxPenetrationDepthMm, worstSample.penetrationDepthMm);
                }
                if (refinedWorst.interferenceVolumeMm3 > worstSample.interferenceVolumeMm3)
                {
                    worstSample.interferenceVolumeMm3 = refinedWorst.interferenceVolumeMm3;
                    outReport.maxInterferenceVolumeMm3 =
                        std::max(outReport.maxInterferenceVolumeMm3, worstSample.interferenceVolumeMm3);
                }
                worstSample.usedBooleanPreview = worstSample.usedBooleanPreview || refinedWorst.usedBooleanPreview;
            }
        }

        if (progressCallback)
            progressCallback(static_cast<int>(frameIndices.size()), static_cast<int>(frameIndices.size()));

        return outReport.isValid();
    }

    bool MotionClearanceInspector::exportReportCsv(
        const QString& filePath,
        const DynamicClearanceReport& report,
        QString& outError)
    {
        outError.clear();
        if (report.samples.empty())
        {
            outError = QStringLiteral("当前没有可导出的间隙检查结果。");
            return false;
        }

        QDir().mkpath(QFileInfo(filePath).absolutePath());
        QFile file(filePath);
        if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
        {
            outError = QStringLiteral("无法写入文件：%1").arg(filePath);
            return false;
        }

        // 写入 UTF-8 BOM 以兼容电子表格软件直接打开中文表头
        file.write("\xEF\xBB\xBF");
        QTextStream ts(&file);
        ts.setCodec("UTF-8");
        ts << QStringLiteral("帧号,时间(s),最小间隙(mm),穿透深度(mm),干涉体积(mm³),状态,最近构件A,最近构件B,最近点A_X(mm),最近点A_Y(mm),最近点A_Z(mm),最近点B_X(mm),最近点B_Y(mm),最近点B_Z(mm)\n");

        auto quoteCsv = [](QString s) {
            if (s.contains(QLatin1Char(',')) || s.contains(QLatin1Char('"')))
                return QLatin1Char('"') + s.replace(QLatin1Char('"'), QStringLiteral("\"\"")) + QLatin1Char('"');
            return s;
        };

        for (const auto& s : report.samples)
        {
            const QString stateStr = s.hasInterference
                ? QStringLiteral("干涉")
                : (s.isWarning ? QStringLiteral("预警") : QStringLiteral("安全"));
            ts << s.frameIndex << ','
               << QString::number(s.timeSec, 'f', 6) << ','
               << QString::number(s.minDistanceMm, 'f', 6) << ','
               << QString::number(s.penetrationDepthMm, 'f', 6) << ','
               << QString::number(s.interferenceVolumeMm3, 'f', 6) << ','
               << stateStr << ','
               << quoteCsv(s.closestBodyAName) << ','
               << quoteCsv(s.closestBodyBName) << ','
               << QString::number(s.witnessPointA.x(), 'f', 4) << ','
               << QString::number(s.witnessPointA.y(), 'f', 4) << ','
               << QString::number(s.witnessPointA.z(), 'f', 4) << ','
               << QString::number(s.witnessPointB.x(), 'f', 4) << ','
               << QString::number(s.witnessPointB.y(), 'f', 4) << ','
               << QString::number(s.witnessPointB.z(), 'f', 4) << '\n';
        }
        file.close();
        return true;
    }

    bool MotionClearanceInspector::runHeadlessSelfTest(QString& outSummary)
    {
        outSummary.clear();

        auto makeBoxSurfaceMesh = [](int bodyId, const QString& name,
                                     const Eigen::Vector3d& lo, const Eigen::Vector3d& hi,
                                     int kSub = 5) {
            NeutralSurfaceMesh m;
            m.bodyId = bodyId;
            m.bodyName = name;

            std::map<std::array<long long, 3>, int> vMap;
            auto getVert = [&](double x, double y, double z) -> int {
                const std::array<long long, 3> key{
                    std::llround(x * 1e5),
                    std::llround(y * 1e5),
                    std::llround(z * 1e5)
                };
                const auto ins = vMap.emplace(key, static_cast<int>(m.vertices.size()));
                if (ins.second)
                    m.vertices.emplace_back(x, y, z);
                return ins.first->second;
            };

            auto emitQuad = [&](const Eigen::Vector3d& p00,
                                const Eigen::Vector3d& p10,
                                const Eigen::Vector3d& p11,
                                const Eigen::Vector3d& p01,
                                bool flip) {
                const int i00 = getVert(p00.x(), p00.y(), p00.z());
                const int i10 = getVert(p10.x(), p10.y(), p10.z());
                const int i11 = getVert(p11.x(), p11.y(), p11.z());
                const int i01 = getVert(p01.x(), p01.y(), p01.z());
                if (!flip)
                {
                    m.triangles.push_back({i00, i10, i11});
                    m.triangles.push_back({i00, i11, i01});
                }
                else
                {
                    m.triangles.push_back({i00, i01, i11});
                    m.triangles.push_back({i00, i11, i10});
                }
            };

            const Eigen::Vector3d span = hi - lo;
            for (int i = 0; i < kSub; ++i)
            {
                const double u0 = static_cast<double>(i) / kSub;
                const double u1 = static_cast<double>(i + 1) / kSub;
                for (int j = 0; j < kSub; ++j)
                {
                    const double v0 = static_cast<double>(j) / kSub;
                    const double v1 = static_cast<double>(j + 1) / kSub;

                    // -Z / +Z
                    emitQuad({lo.x() + u0 * span.x(), lo.y() + v0 * span.y(), lo.z()},
                             {lo.x() + u1 * span.x(), lo.y() + v0 * span.y(), lo.z()},
                             {lo.x() + u1 * span.x(), lo.y() + v1 * span.y(), lo.z()},
                             {lo.x() + u0 * span.x(), lo.y() + v1 * span.y(), lo.z()},
                             true);
                    emitQuad({lo.x() + u0 * span.x(), lo.y() + v0 * span.y(), hi.z()},
                             {lo.x() + u1 * span.x(), lo.y() + v0 * span.y(), hi.z()},
                             {lo.x() + u1 * span.x(), lo.y() + v1 * span.y(), hi.z()},
                             {lo.x() + u0 * span.x(), lo.y() + v1 * span.y(), hi.z()},
                             false);

                    // -Y / +Y
                    emitQuad({lo.x() + u0 * span.x(), lo.y(), lo.z() + v0 * span.z()},
                             {lo.x() + u1 * span.x(), lo.y(), lo.z() + v0 * span.z()},
                             {lo.x() + u1 * span.x(), lo.y(), lo.z() + v1 * span.z()},
                             {lo.x() + u0 * span.x(), lo.y(), lo.z() + v1 * span.z()},
                             false);
                    emitQuad({lo.x() + u0 * span.x(), hi.y(), lo.z() + v0 * span.z()},
                             {lo.x() + u1 * span.x(), hi.y(), lo.z() + v0 * span.z()},
                             {lo.x() + u1 * span.x(), hi.y(), lo.z() + v1 * span.z()},
                             {lo.x() + u0 * span.x(), hi.y(), lo.z() + v1 * span.z()},
                             true);

                    // -X / +X
                    emitQuad({lo.x(), lo.y() + u0 * span.y(), lo.z() + v0 * span.z()},
                             {lo.x(), lo.y() + u1 * span.y(), lo.z() + v0 * span.z()},
                             {lo.x(), lo.y() + u1 * span.y(), lo.z() + v1 * span.z()},
                             {lo.x(), lo.y() + u0 * span.y(), lo.z() + v1 * span.z()},
                             true);
                    emitQuad({hi.x(), lo.y() + u0 * span.y(), lo.z() + v0 * span.z()},
                             {hi.x(), lo.y() + u1 * span.y(), lo.z() + v0 * span.z()},
                             {hi.x(), lo.y() + u1 * span.y(), lo.z() + v1 * span.z()},
                             {hi.x(), lo.y() + u0 * span.y(), lo.z() + v1 * span.z()},
                             false);
                }
            }

            m.triangleFaceIds.assign(m.triangles.size(), -1);
            m.triangleSolidIds.assign(m.triangles.size(), -1);
            m.buildSpatialAcceleration();
            return m;
        };

        // 1) 独立自研几何引擎句柄实测：双盒体布尔求交预览 + 精确曲面邻近度接口核验
        bool cadEnginePreviewOk = false;
        double cadPreviewVolMm3 = 0.0;
        GeoServer::mGeoEngineHandle scratchEngine;
        NeutralSurfaceMesh cadMeshA = makeBoxSurfaceMesh(
            1, QStringLiteral("检查体A"), {0.0, 0.0, 0.0}, {20.0, 20.0, 20.0}, 5);
        NeutralSurfaceMesh cadMeshB = makeBoxSurfaceMesh(
            2, QStringLiteral("基准框梁B"), {0.0, -2.0, -2.0}, {20.0, 22.0, 22.0}, 6);

        try
        {
            EventDispatcher::mGeoBoxRequest req1;
            req1.way = EventDispatcher::createBoxWay::CornerAndDimensions;
            req1.corner[0] = 0.0f; req1.corner[1] = 0.0f; req1.corner[2] = 0.0f;
            req1.dx = 20.0f; req1.dy = 20.0f; req1.dz = 20.0f;
            req1.name = QStringLiteral("SelfTestSolidA");

            EventDispatcher::mGeoBoxRequest req2;
            req2.way = EventDispatcher::createBoxWay::CornerAndDimensions;
            req2.corner[0] = 14.0f; req2.corner[1] = 0.0f; req2.corner[2] = 0.0f;
            req2.dx = 20.0f; req2.dy = 20.0f; req2.dz = 20.0f;
            req2.name = QStringLiteral("SelfTestSolidB");

            const auto r1 = scratchEngine.createBox(req1);
            const auto r2 = scratchEngine.createBox(req2);
            const auto allSolids = scratchEngine.geoCalculate().getAllGeoID(3);
            if (r1.succeeded() && r2.succeeded() && allSolids.size() >= 2)
            {
                auto it = allSolids.begin();
                const int sA = *it++;
                const int sB = *it;
                QVector<QVector3D> prevTris;
                cadEnginePreviewOk = computeStaticBooleanCommonPreview(
                    scratchEngine, {sA}, {sB}, prevTris, cadPreviewVolMm3)
                    && !prevTris.isEmpty();

                const auto facesA = scratchEngine.subShapes(
                    EventDispatcher::mGeoObjectRef(GeoNeutralData::GN_ShapeType::Solid, sA),
                    GeoNeutralData::GN_ShapeType::Face);
                for (const auto& fr : facesA)
                {
                    if (fr.isValid())
                        cadMeshA.geoFaceIds.push_back(fr.id.id);
                }
                cadMeshA.geoSolidIds = {sA};
                cadMeshA.triangleSolidIds.assign(cadMeshA.triangles.size(), sA);
                if (!cadMeshA.geoFaceIds.empty())
                {
                    // 将每个网格三角片按质心精确匹配到所属中性面 ID，避免跨面误投影
                    for (std::size_t ti = 0; ti < cadMeshA.triangles.size(); ++ti)
                    {
                        const auto& tri = cadMeshA.triangles[ti];
                        const Eigen::Vector3d ctr = (cadMeshA.vertices[static_cast<std::size_t>(tri[0])]
                                                   + cadMeshA.vertices[static_cast<std::size_t>(tri[1])]
                                                   + cadMeshA.vertices[static_cast<std::size_t>(tri[2])]) / 3.0;
                        int matchedFace = -1;
                        double bestFaceDist = 1e-2;
                        for (int fid : cadMeshA.geoFaceIds)
                        {
                            Eigen::Vector3d np;
                            double nd = 0.0;
                            if (projectPointOntoTrimmedFace(&scratchEngine, fid, ctr, np, nd, false)
                                && nd < bestFaceDist)
                            {
                                bestFaceDist = nd;
                                matchedFace = fid;
                            }
                        }
                        cadMeshA.triangleFaceIds[ti] = matchedFace;
                    }
                }
                cadMeshA.updateBounds();
            }
        }
        catch (...)
        {
        }

        // 2) 多帧运动姿态扫掠：+15 mm 安全间隙 -> +4 mm 阈值预警 -> -5 mm 穿透干涉（理论交集 5*20*20 = 2000 mm³）
        Eigen::Isometry3d poseA = Eigen::Isometry3d::Identity();
        Eigen::Isometry3d poseBSafe = Eigen::Isometry3d::Identity();
        poseBSafe.translation() = Eigen::Vector3d(35.0, 0.0, 0.0); // 间隙 = 35 - 20 = 15 mm

        Eigen::Isometry3d poseBWarn = Eigen::Isometry3d::Identity();
        poseBWarn.translation() = Eigen::Vector3d(24.0, 0.0, 0.0); // 间隙 = 24 - 20 = 4 mm

        Eigen::Isometry3d poseBPen = Eigen::Isometry3d::Identity();
        poseBPen.translation() = Eigen::Vector3d(15.0, 0.0, 0.0);  // 穿透 = 5 mm, 体积 = 2000 mm³

        const FrameClearanceSample sSafe = evaluateFramePair(
            0, 0.0, cadMeshA, poseA, cadMeshB, poseBSafe, &scratchEngine, true, true);
        const FrameClearanceSample sWarn = evaluateFramePair(
            1, 0.5, cadMeshA, poseA, cadMeshB, poseBWarn, &scratchEngine, true, true);
        const FrameClearanceSample sPen = evaluateFramePair(
            2, 1.0, cadMeshA, poseA, cadMeshB, poseBPen, &scratchEngine, true, true);

        const bool safeOk = !sSafe.hasInterference
                         && std::abs(sSafe.minDistanceMm - 15.0) < 0.05
                         && std::abs((sSafe.witnessPointA - sSafe.witnessPointB).length() - 15.0f) < 0.05f;
        const bool warnOk = !sWarn.hasInterference
                         && std::abs(sWarn.minDistanceMm - 4.0) < 0.05;
        const bool penOk = sPen.hasInterference
                        && sPen.minDistanceMm < -4.5
                        && sPen.minDistanceMm > -5.5
                        && sPen.interferenceVolumeMm3 > 1500.0
                        && sPen.interferenceVolumeMm3 < 2500.0
                        && sPen.highlightTriangles.size() >= 18;

        DynamicClearanceReport rep;
        rep.scenarioId = 1;
        rep.safetyThresholdMm = 6.0;
        rep.frameStride = 1;
        rep.totalSampledFrames = 3;
        rep.interferenceFrameCount = 1;
        rep.warningFrameCount = 2;
        rep.globalMinClearanceMm = sPen.minDistanceMm;
        rep.maxPenetrationDepthMm = sPen.penetrationDepthMm;
        rep.maxInterferenceVolumeMm3 = sPen.interferenceVolumeMm3;
        rep.worstFrameIndex = 2;
        rep.worstSampleIndex = 2;
        rep.worstTimeSec = 1.0;
        rep.samples = {sSafe, sWarn, sPen};

        const QString csvPath = QDir::temp().filePath(
            QStringLiteral("mxmotion_clearance_selftest_%1.csv").arg(QCoreApplication::applicationPid()));
        QString csvErr;
        const bool csvOk = exportReportCsv(csvPath, rep, csvErr) && QFileInfo(csvPath).size() > 80;
        QFile::remove(csvPath);

        // 3) 柔性体逐帧弹性变形与运动包络干涉核验（验证 m_flexBodies + m_nodePositions 动态 BVH 重拟合）
        bool flexClearanceOk = false;
        {
            MotionModelRecord flexRec;
            MechMotionData::mMotionResultData flexRes;
            flexRes.m_frames.resize(3);
            for (int fi = 0; fi < 3; ++fi)
            {
                flexRes.m_frames[static_cast<std::size_t>(fi)].m_time = 0.5 * fi;
                QMatrix4x4 rigidObsTf;
                rigidObsTf.translate(30.0f, 0.0f, 0.0f);
                flexRes.m_frames[static_cast<std::size_t>(fi)].m_bodyTransforms[2] = rigidObsTf;
            }

            auto packFlexBox = [](const NeutralSurfaceMesh& src, int bid, const QString& nm) {
                MechMotionData::mMotionFlexBodyData fb;
                fb.m_bodyId = bid;
                fb.m_name = nm;
                fb.m_nodeX0.reserve(static_cast<int>(src.vertices.size() * 3));
                for (const auto& v : src.vertices)
                {
                    fb.m_nodeX0.push_back(v.x());
                    fb.m_nodeX0.push_back(v.y());
                    fb.m_nodeX0.push_back(v.z());
                }
                fb.m_surfaceTris.reserve(static_cast<int>(src.triangles.size() * 3));
                for (const auto& t : src.triangles)
                {
                    fb.m_surfaceTris.push_back(t[0]);
                    fb.m_surfaceTris.push_back(t[1]);
                    fb.m_surfaceTris.push_back(t[2]);
                }
                return fb;
            };

            // 柔体 1 初始在 [0,20]^3，刚性止挡体 2 位于 [30,50]x[-2,22]x[-2,22]（初始间隙 10 mm）
            // 第 1 帧柔体端部伸长 +7 mm（间隙缩至 3 mm 触发预警）；第 2 帧伸长 +14 mm（侵入止挡 4 mm 触发干涉）
            const NeutralSurfaceMesh baseBox1 = makeBoxSurfaceMesh(1, QStringLiteral("弹性悬臂梁"), {0.0, 0.0, 0.0}, {20.0, 20.0, 20.0}, 4);
            const NeutralSurfaceMesh baseBox2 = makeBoxSurfaceMesh(2, QStringLiteral("固定框止挡"), {30.0, -2.0, -2.0}, {50.0, 22.0, 22.0}, 4);
            MechMotionData::mMotionFlexBodyData fb1 = packFlexBox(baseBox1, 1, QStringLiteral("弹性悬臂梁"));
            MechMotionData::mMotionFlexBodyData fb2 = packFlexBox(baseBox2, 2, QStringLiteral("固定框止挡"));

            const double stretchMm[3] = {0.0, 7.0, 14.0};
            for (int fi = 0; fi < 3; ++fi)
            {
                MechMotionData::mMotionFlexFrame ff1;
                ff1.m_time = 0.5 * fi;
                ff1.m_nodePositions.reserve(fb1.m_nodeX0.size());
                for (int ni = 0; ni + 2 < fb1.m_nodeX0.size(); ni += 3)
                {
                    const double x0 = fb1.m_nodeX0[ni];
                    const double tipScale = std::clamp(x0 / 20.0, 0.0, 1.0);
                    ff1.m_nodePositions.push_back(x0 + stretchMm[fi] * tipScale);
                    ff1.m_nodePositions.push_back(fb1.m_nodeX0[ni + 1]);
                    ff1.m_nodePositions.push_back(fb1.m_nodeX0[ni + 2]);
                }
                fb1.m_frames.push_back(std::move(ff1));

                MechMotionData::mMotionFlexFrame ff2;
                ff2.m_time = 0.5 * fi;
                ff2.m_nodePositions = fb2.m_nodeX0;
                fb2.m_frames.push_back(std::move(ff2));
            }
            flexRes.m_flexBodies.push_back(std::move(fb1));
            flexRes.m_flexBodies.push_back(std::move(fb2));

            ClearanceCheckOptions flexOpts;
            flexOpts.groupABodyIds = {1};
            flexOpts.groupBBodyIds = {2};
            flexOpts.safetyThresholdMm = 5.0;
            flexOpts.frameStride = 1;
            flexOpts.refineCloseFramesWithExactCad = false;
            flexOpts.computeInterferencePreview = true;

            DynamicClearanceReport flexRep;
            QString flexErr;
            if (runDynamicCheck(nullptr, flexRec, 1, &flexRes, flexOpts, flexRep, flexErr)
                && flexRep.samples.size() == 3)
            {
                flexClearanceOk = !flexRep.samples[0].hasInterference
                               && std::abs(flexRep.samples[0].minDistanceMm - 10.0) < 0.1
                               && flexRep.samples[1].isWarning
                               && !flexRep.samples[1].hasInterference
                               && std::abs(flexRep.samples[1].minDistanceMm - 3.0) < 0.1
                               && flexRep.samples[2].hasInterference
                               && flexRep.samples[2].minDistanceMm < -3.5
                               && flexRep.interferenceFrameCount == 1
                               && flexRep.warningFrameCount == 2;
            }
        }

        outSummary = QStringLiteral("safeGap=%1mm, warnGap=%2mm, penGap=%3mm, penVol=%4mm3, boolPreview=%5(%6mm3), flexCheck=%7, csv=%8")
                         .arg(sSafe.minDistanceMm, 0, 'f', 2)
                         .arg(sWarn.minDistanceMm, 0, 'f', 2)
                         .arg(sPen.minDistanceMm, 0, 'f', 2)
                         .arg(sPen.interferenceVolumeMm3, 0, 'f', 1)
                         .arg(cadEnginePreviewOk)
                         .arg(cadPreviewVolMm3, 0, 'f', 1)
                         .arg(flexClearanceOk)
                         .arg(csvOk);

        return safeOk && warnOk && penOk && flexClearanceOk && csvOk;
    }
} // namespace MxMotionExt
