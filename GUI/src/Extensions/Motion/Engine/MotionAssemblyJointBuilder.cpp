#pragma execution_character_set("utf-8")

#include "MotionAssemblyJointBuilder.h"

#include "MotionJsonBridge.h"
#include "MotionModelStore.h"
#include "MotionWorkbenchSignals.h"
#include "mMotionBodyBatchPanel.h"
#include "mMotionJointSymbolHelper.h"
#include "mMotionRefMap.h"
#include "mMotionSurfaceAxisResolver.h"

#include "mGeoEngineData.h"
#include "mGeoEngineHandle.h"
#include "mGeoNPDPart.h"
#include "mGeoPartManager.h"
#include "mGlobalSignals.h"
#include "mMapRelationManager.h"
#include "mMeshData.h"
#include "mModelData.h"
#include "mViewportModel.h"
#include "mViewportModelManager.h"

#include "mMotionBody.h"
#include "mMotionBodyManager.h"
#include "mMotionJointBasic.h"
#include "mMotionJointManager.h"

#include <Eigen/Dense>

#include <QJsonArray>
#include <QJsonObject>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <numeric>
#include <set>
#include <unordered_map>

using namespace MxFunctions;
using namespace MechMotionData;

namespace MxMotionExt
{
    namespace
    {
        constexpr double kPi = 3.14159265358979323846;
        constexpr double kDegToRad = kPi / 180.0;
        constexpr double kRadToDeg = 180.0 / kPi;

        inline Eigen::Vector3d toEig(const QVector3D& v)
        {
            return Eigen::Vector3d(v.x(), v.y(), v.z());
        }

        inline QVector3D toQVec(const Eigen::Vector3d& v)
        {
            return QVector3D(static_cast<float>(v.x()),
                             static_cast<float>(v.y()),
                             static_cast<float>(v.z()));
        }

        inline Eigen::Vector3d canonicalizeAxis(const Eigen::Vector3d& raw)
        {
            if (raw.squaredNorm() <= 1e-18)
                return Eigen::Vector3d(0.0, 0.0, 1.0);
            Eigen::Vector3d a = raw.normalized();
            // 统一主轴正向指向（+Z > +Y > +X），使同轴候选方向确定可复现
            if (std::abs(a.z()) >= 0.25)
            {
                if (a.z() < 0.0) a = -a;
            }
            else if (std::abs(a.y()) >= 0.25)
            {
                if (a.y() < 0.0) a = -a;
            }
            else if (a.x() < 0.0)
            {
                a = -a;
            }
            return a;
        }

        double aabbGapDistance(const Eigen::Vector3d& lo1,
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
            return std::sqrt(d2);
        }

        int countBits36(std::uint64_t mask)
        {
            int c = 0;
            for (int i = 0; i < 36; ++i)
            {
                if ((mask >> i) & 1ULL)
                    ++c;
            }
            return c;
        }

        std::uint64_t computeAngularMask36(const std::vector<Eigen::Vector3d>& pts,
                                           const Eigen::Vector3d& axisOrigin,
                                           const Eigen::Vector3d& axisUnit)
        {
            Eigen::Vector3d u, v;
            MechMainWindow::detail::buildPlaneBasis(axisUnit, u, v);
            std::uint64_t mask = 0ULL;
            for (const auto& p : pts)
            {
                const Eigen::Vector3d d = p - axisOrigin;
                const double x = d.dot(u);
                const double y = d.dot(v);
                if (x * x + y * y <= 1e-10)
                    continue;
                double ang = std::atan2(y, x) * kRadToDeg;
                if (ang < 0.0)
                    ang += 360.0;
                const int bin = std::clamp(static_cast<int>(ang / 10.0), 0, 35);
                mask |= (1ULL << bin);
            }
            return mask;
        }

        // 两条近似平行空间直线（共用参考方向 refAxis）在重叠中点处的垂直偏心距
        double linePerpendicularOffset(const Eigen::Vector3d& p1,
                                       const Eigen::Vector3d& a1,
                                       const Eigen::Vector3d& p2,
                                       const Eigen::Vector3d& a2)
        {
            Eigen::Vector3d avgAxis = a1 + ((a1.dot(a2) >= 0.0) ? a2 : -a2);
            if (avgAxis.squaredNorm() <= 1e-18)
                avgAxis = a1;
            avgAxis.normalize();
            const Eigen::Vector3d dp = p2 - p1;
            const Eigen::Vector3d perp = dp - avgAxis * dp.dot(avgAxis);
            return perp.norm();
        }

        struct RawFaceMeshPatch
        {
            int faceId = -1;
            int partId = -1;
            Eigen::Vector3d aabbMin{1e300, 1e300, 1e300};
            Eigen::Vector3d aabbMax{-1e300, -1e300, -1e300};
            std::vector<Eigen::Vector3d> samplePts;
            std::vector<Eigen::Vector3d> triWeightedNormals;
            std::vector<Eigen::Vector3d> triCentroids;
            Eigen::Vector3d areaCentroid{0.0, 0.0, 0.0};
            Eigen::Vector3d sumNormal{0.0, 0.0, 0.0};
            double areaMm2 = 0.0;

            bool validBounds() const
            {
                return aabbMin.x() <= aabbMax.x()
                    && aabbMin.y() <= aabbMax.y()
                    && aabbMin.z() <= aabbMax.z();
            }
        };

        struct RevoluteFeatureCluster
        {
            Eigen::Vector3d origin{0.0, 0.0, 0.0}; // 轴线上参考点
            Eigen::Vector3d axis{0.0, 0.0, 1.0};   // 规范化正向单位向量
            double radius = 0.0;
            double sMin = 0.0;                     // 相对 origin 沿 axis 的下界
            double sMax = 0.0;                     // 相对 origin 沿 axis 的上界
            std::uint64_t angleMask = 0ULL;
            int radialPolarity = 0;                // +1 凸外轴面，-1 凹内孔面，0 未定
            bool hasIntrinsicAxialStop = false;    // 圆锥/圆环面自带轴向止推
            bool isCone = false;
            double areaMm2 = 0.0;
            Eigen::Vector3d aabbMin{1e300, 1e300, 1e300};
            Eigen::Vector3d aabbMax{-1e300, -1e300, -1e300};
            std::vector<int> faceIds;

            double axialLength() const { return std::max(0.0, sMax - sMin); }
            double arcSpanDeg() const { return static_cast<double>(countBits36(angleMask)) * 10.0; }
            Eigen::Vector3d axialMidpoint() const { return origin + axis * (0.5 * (sMin + sMax)); }
        };

        struct SphereFeatureCluster
        {
            Eigen::Vector3d center{0.0, 0.0, 0.0};
            double radius = 0.0;
            int radialPolarity = 0; // +1 球头，-1 球窝
            double areaMm2 = 0.0;
            double maxChordMm = 0.0;
            Eigen::Vector3d aabbMin{1e300, 1e300, 1e300};
            Eigen::Vector3d aabbMax{-1e300, -1e300, -1e300};
            std::vector<int> faceIds;
        };

        struct PlaneFeatureFace
        {
            int faceId = -1;
            Eigen::Vector3d centroid{0.0, 0.0, 0.0};
            Eigen::Vector3d normal{0.0, 0.0, 1.0}; // 外法向单位矢量
            double areaMm2 = 0.0;
            Eigen::Vector3d aabbMin{1e300, 1e300, 1e300};
            Eigen::Vector3d aabbMax{-1e300, -1e300, -1e300};
            std::vector<Eigen::Vector3d> samplePts;
        };

        struct BodyMateTopology
        {
            int bodyId = -1;
            QString bodyName;
            bool isFixed = false;
            double volumeOrMassScore = 0.0;
            std::vector<int> partIds;
            Eigen::Vector3d aabbMin{1e300, 1e300, 1e300};
            Eigen::Vector3d aabbMax{-1e300, -1e300, -1e300};
            std::unordered_map<int, RawFaceMeshPatch> faceMeshes;
            std::vector<RevoluteFeatureCluster> revolutes;
            std::vector<SphereFeatureCluster> spheres;
            std::vector<PlaneFeatureFace> planes;

            bool validBounds() const
            {
                return aabbMin.x() <= aabbMax.x()
                    && aabbMin.y() <= aabbMax.y()
                    && aabbMin.z() <= aabbMax.z();
            }
        };

        bool collectBodyRawFacePatches(ModelData::mModelData* model,
                                       const MotionModelRecord& rec,
                                       GeoServer::mGeoEngineHandle* geoEngine,
                                       mMotionBody* body,
                                       BodyMateTopology& out)
        {
            if (!body || !geoEngine)
                return false;

            out = BodyMateTopology{};
            out.bodyId = body->getId();
            out.bodyName = body->getName().trimmed();
            if (out.bodyName.isEmpty())
                out.bodyName = QStringLiteral("运动体_%1").arg(out.bodyId);
            out.isFixed = body->getIsFixed();
            out.volumeOrMassScore = std::max(0.0, body->getMass());

            std::set<int> partSet;
            if (model)
            {
                auto proxy = mxMotionModel(model);
                const auto mapped = proxy->getMapRelationManager().getMapRelation<std::set<int>>(
                    {Physical_MotionBody, out.bodyId}, Physical_Part, MapRelation_None);
                partSet.insert(mapped.begin(), mapped.end());
            }
            const auto refParts = MechMainWindow::mMotionRefMap::getSet(Physical_MotionBody, out.bodyId, Physical_Part);
            partSet.insert(refParts.begin(), refParts.end());
            for (int pid : rec.extDoc.bodyPartBindings.value(out.bodyId))
            {
                if (pid > 0)
                    partSet.insert(pid);
            }
            out.partIds.assign(partSet.begin(), partSet.end());
            if (out.partIds.empty())
                return false;

            auto& partMgr = geoEngine->context().PartManager();
            for (int pid : out.partIds)
            {
                if (pid <= 0)
                    continue;

                GeoNeutralData::GN_TessellationMesh disc;
                bool hasDisc = false;
                try
                {
                    GeoNeutralData::GN_Part gnPart = partMgr.getPartById(pid);
                    disc = gnPart.getGeoDiscreteData();
                    hasDisc = !disc.facePoints.empty() || !disc.isolatedFaces.empty();
                }
                catch (...)
                {
                }

                if (!hasDisc)
                {
                    try
                    {
                        EventDispatcher::mGeoTessellationRequest req;
                        req.partID = static_cast<std::uint64_t>(pid);
                        req.linearDeflection = 0.10;
                        const auto res = geoEngine->partTessellation(req);
                        if (res.succeeded())
                        {
                            disc = res.mesh;
                            hasDisc = !disc.facePoints.empty() || !disc.isolatedFaces.empty();
                        }
                    }
                    catch (...)
                    {
                    }
                }

                auto ingestFaceMap = [&](const std::map<int, std::vector<int>>& fmap) {
                    for (const auto& kv : fmap)
                    {
                        const int fid = kv.first;
                        const auto& idx = kv.second;
                        if (fid <= 0 || idx.size() < 3)
                            continue;

                        RawFaceMeshPatch& patch = out.faceMeshes[fid];
                        patch.faceId = fid;
                        patch.partId = pid;

                        const std::size_t triCount = idx.size() / 3;
                        const std::size_t triStride = std::max<std::size_t>(1, triCount / 96);
                        Eigen::Vector3d weightedC = Eigen::Vector3d::Zero();

                        for (std::size_t t = 0; t < triCount; ++t)
                        {
                            const std::size_t base = t * 3;
                            const auto g0 = disc.globalPoints.find(idx[base]);
                            const auto g1 = disc.globalPoints.find(idx[base + 1]);
                            const auto g2 = disc.globalPoints.find(idx[base + 2]);
                            if (g0 == disc.globalPoints.end() || g1 == disc.globalPoints.end() || g2 == disc.globalPoints.end())
                                continue;

                            const Eigen::Vector3d p0(g0->second.x(), g0->second.y(), g0->second.z());
                            const Eigen::Vector3d p1(g1->second.x(), g1->second.y(), g1->second.z());
                            const Eigen::Vector3d p2(g2->second.x(), g2->second.y(), g2->second.z());
                            if (!p0.allFinite() || !p1.allFinite() || !p2.allFinite())
                                continue;

                            patch.aabbMin = patch.aabbMin.cwiseMin(p0).cwiseMin(p1).cwiseMin(p2);
                            patch.aabbMax = patch.aabbMax.cwiseMax(p0).cwiseMax(p1).cwiseMax(p2);

                            const Eigen::Vector3d n2 = (p1 - p0).cross(p2 - p0);
                            const double nLen = n2.norm();
                            if (nLen > 1e-12)
                            {
                                const double triArea = 0.5 * nLen;
                                const Eigen::Vector3d ctr = (p0 + p1 + p2) / 3.0;
                                patch.areaMm2 += triArea;
                                weightedC += triArea * ctr;
                                patch.sumNormal += 0.5 * n2;
                                if (t % triStride == 0)
                                {
                                    patch.triWeightedNormals.push_back(n2);
                                    patch.triCentroids.push_back(ctr);
                                    patch.samplePts.push_back(p0);
                                    patch.samplePts.push_back(p1);
                                    patch.samplePts.push_back(p2);
                                }
                            }
                        }

                        if (patch.areaMm2 > 1e-12)
                            patch.areaCentroid = weightedC / patch.areaMm2;
                        else if (patch.validBounds())
                            patch.areaCentroid = 0.5 * (patch.aabbMin + patch.aabbMax);

                        if (patch.validBounds())
                        {
                            out.aabbMin = out.aabbMin.cwiseMin(patch.aabbMin);
                            out.aabbMax = out.aabbMax.cwiseMax(patch.aabbMax);
                        }
                    }
                };

                if (hasDisc)
                {
                    ingestFaceMap(disc.facePoints);
                    ingestFaceMap(disc.isolatedFaces);
                }

                // 若某部件尚未生成整体离散缓存，按单面离散兜底
                if (out.faceMeshes.empty())
                {
                    try
                    {
                        for (int fid : geoEngine->geoCalculate().getAllGeoIDByPart(pid, 2))
                        {
                            if (fid <= 0)
                                continue;
                            const EventDispatcher::mGeoObjectRef faceRef(GeoNeutralData::GN_ShapeType::Face, fid);
                            const auto ft = geoEngine->faceTessellation(faceRef, 0.10);
                            if (!ft.ok || ft.points.empty() || ft.triangles.size() < 3)
                                continue;

                            RawFaceMeshPatch& patch = out.faceMeshes[fid];
                            patch.faceId = fid;
                            patch.partId = pid;
                            const std::size_t triCount = ft.triangles.size() / 3;
                            const std::size_t triStride = std::max<std::size_t>(1, triCount / 96);
                            Eigen::Vector3d weightedC = Eigen::Vector3d::Zero();
                            for (std::size_t t = 0; t < triCount; ++t)
                            {
                                const int i0 = ft.triangles[t * 3];
                                const int i1 = ft.triangles[t * 3 + 1];
                                const int i2 = ft.triangles[t * 3 + 2];
                                if (i0 < 0 || i1 < 0 || i2 < 0
                                    || static_cast<std::size_t>(i0) >= ft.points.size()
                                    || static_cast<std::size_t>(i1) >= ft.points.size()
                                    || static_cast<std::size_t>(i2) >= ft.points.size())
                                    continue;
                                const auto& gp0 = ft.points[static_cast<std::size_t>(i0)];
                                const auto& gp1 = ft.points[static_cast<std::size_t>(i1)];
                                const auto& gp2 = ft.points[static_cast<std::size_t>(i2)];
                                const Eigen::Vector3d p0(gp0.x(), gp0.y(), gp0.z());
                                const Eigen::Vector3d p1(gp1.x(), gp1.y(), gp1.z());
                                const Eigen::Vector3d p2(gp2.x(), gp2.y(), gp2.z());
                                patch.aabbMin = patch.aabbMin.cwiseMin(p0).cwiseMin(p1).cwiseMin(p2);
                                patch.aabbMax = patch.aabbMax.cwiseMax(p0).cwiseMax(p1).cwiseMax(p2);
                                const Eigen::Vector3d n2 = (p1 - p0).cross(p2 - p0);
                                const double nLen = n2.norm();
                                if (nLen > 1e-12)
                                {
                                    const double triArea = 0.5 * nLen;
                                    const Eigen::Vector3d ctr = (p0 + p1 + p2) / 3.0;
                                    patch.areaMm2 += triArea;
                                    weightedC += triArea * ctr;
                                    patch.sumNormal += 0.5 * n2;
                                    if (t % triStride == 0)
                                    {
                                        patch.triWeightedNormals.push_back(n2);
                                        patch.triCentroids.push_back(ctr);
                                        patch.samplePts.push_back(p0);
                                        patch.samplePts.push_back(p1);
                                        patch.samplePts.push_back(p2);
                                    }
                                }
                            }
                            if (patch.areaMm2 > 1e-12)
                                patch.areaCentroid = weightedC / patch.areaMm2;
                            if (patch.validBounds())
                            {
                                out.aabbMin = out.aabbMin.cwiseMin(patch.aabbMin);
                                out.aabbMax = out.aabbMax.cwiseMax(patch.aabbMax);
                            }
                        }
                    }
                    catch (...)
                    {
                    }
                }
            }

            if (out.volumeOrMassScore <= 0.0 && out.validBounds())
            {
                const Eigen::Vector3d sp = (out.aabbMax - out.aabbMin).cwiseMax(Eigen::Vector3d::Constant(1.0));
                out.volumeOrMassScore = sp.x() * sp.y() * sp.z() * 1e-6;
            }
            return out.validBounds() && !out.faceMeshes.empty();
        }

        // 仅对处于近邻交叠包络内的几何面提取解析曲面参数并在同体内部做分裂面聚类
        void extractAndClusterAnalyticFeatures(BodyMateTopology& body,
                                               const std::vector<std::pair<Eigen::Vector3d, Eigen::Vector3d>>& neighborBands,
                                               GeoServer::mGeoEngineHandle& geo,
                                               GeoServer::mGeoCalcServiceView& calc,
                                               mxr::CCSMRendWidget* rendWidget,
                                               const AssemblyJointSearchOptions& options)
        {
            std::vector<RevoluteFeatureCluster> rawRevs;
            std::vector<SphereFeatureCluster> rawSpheres;

            auto overlapsAnyBand = [&](const Eigen::Vector3d& fLo, const Eigen::Vector3d& fHi) {
                for (const auto& band : neighborBands)
                {
                    if ((fHi.array() >= band.first.array()).all()
                        && (fLo.array() <= band.second.array()).all())
                    {
                        return true;
                    }
                }
                return false;
            };

            for (const auto& kv : body.faceMeshes)
            {
                const int fid = kv.first;
                const RawFaceMeshPatch& patch = kv.second;
                if (!patch.validBounds() || patch.areaMm2 < 0.25)
                    continue;
                if (!overlapsAnyBand(patch.aabbMin, patch.aabbMax))
                    continue;

                const EventDispatcher::mGeoObjectRef faceRef(GeoNeutralData::GN_ShapeType::Face, fid);
                EventDispatcher::mGeoSurfaceType surfType = EventDispatcher::mGeoSurfaceType::Other;
                try
                {
                    surfType = geo.surfaceType(faceRef);
                }
                catch (...)
                {
                    continue;
                }

                // -------------------- 1. 圆柱 / 圆锥 / 圆环 / 回转面 --------------------
                if (surfType == EventDispatcher::mGeoSurfaceType::Cylinder
                    || surfType == EventDispatcher::mGeoSurfaceType::Cone
                    || surfType == EventDispatcher::mGeoSurfaceType::Torus
                    || surfType == EventDispatcher::mGeoSurfaceType::Revolution)
                {
                    Eigen::Vector3d axisLoc = patch.areaCentroid;
                    Eigen::Vector3d axisDir(0.0, 0.0, 1.0);
                    double radius = 0.0;
                    bool resolved = false;

                    if (surfType == EventDispatcher::mGeoSurfaceType::Cylinder)
                    {
                        try
                        {
                            const auto cyl = geo.cylinderParams(faceRef);
                            if (cyl.ok && cyl.radius > 1e-6)
                            {
                                radius = cyl.radius;
                                Eigen::Vector3d a0(cyl.axisDirection.dx(), cyl.axisDirection.dy(), cyl.axisDirection.dz());
                                Eigen::Vector3d loc0(cyl.axisLocation.x(), cyl.axisLocation.y(), cyl.axisLocation.z());
                                const double radialTol = std::max(0.04, radius * 0.012);
                                if (a0.squaredNorm() > 1e-18 && loc0.allFinite() && !patch.samplePts.empty())
                                {
                                    a0.normalize();
                                    if (MechMainWindow::detail::maxCylinderRadialResidual(patch.samplePts, loc0, a0, radius) <= radialTol)
                                    {
                                        axisLoc = loc0 + a0 * (patch.areaCentroid - loc0).dot(a0);
                                        axisDir = a0;
                                        resolved = true;
                                    }
                                }

                                // 存在装配实例位姿偏移时，用已提取的面离散点与法向协方差高斯牛顿恢复世界轴线（无视口时同样精确）
                                if (!resolved && patch.samplePts.size() >= 4)
                                {
                                    std::vector<Eigen::Vector3d> seeds;
                                    if (!patch.triWeightedNormals.empty())
                                    {
                                        Eigen::Matrix3d Ncov = Eigen::Matrix3d::Zero();
                                        for (const auto& n : patch.triWeightedNormals)
                                        {
                                            const double len = n.norm();
                                            if (len > 1e-12)
                                            {
                                                const Eigen::Vector3d nu = n / len;
                                                Ncov.noalias() += len * (nu * nu.transpose());
                                            }
                                        }
                                        Eigen::SelfAdjointEigenSolver<Eigen::Matrix3d> eigN(Ncov);
                                        if (eigN.info() == Eigen::Success)
                                        {
                                            seeds.push_back(eigN.eigenvectors().col(0));
                                            seeds.push_back(eigN.eigenvectors().col(1));
                                            seeds.push_back(eigN.eigenvectors().col(2));
                                        }
                                    }
                                    try
                                    {
                                        const auto rel = calc.getShapeRelated(fid, 2);
                                        for (const auto& ea : calc.CalculateEdgeAttr(rel.Edges))
                                        {
                                            const Eigen::Vector3d ed(ea.m_dir.x(), ea.m_dir.y(), ea.m_dir.z());
                                            if (ed.squaredNorm() > 1e-12)
                                                seeds.insert(seeds.begin(), ed.normalized());
                                        }
                                    }
                                    catch (...)
                                    {
                                    }

                                    double bestErr = 1e30;
                                    for (const auto& sd : seeds)
                                    {
                                        Eigen::Vector3d fLoc, fAxis;
                                        double fErr = 1e30;
                                        if (MechMainWindow::detail::fitKnownRadiusCylinderWorld(
                                                patch.samplePts, sd, radius, fLoc, fAxis, fErr))
                                        {
                                            if (fErr < bestErr)
                                            {
                                                bestErr = fErr;
                                                axisLoc = fLoc + fAxis * (patch.areaCentroid - fLoc).dot(fAxis);
                                                axisDir = fAxis;
                                                if (bestErr < 1e-4)
                                                    break;
                                            }
                                        }
                                    }
                                    if (bestErr <= std::max(0.15, radius * 0.03))
                                        resolved = true;
                                }
                            }
                        }
                        catch (...)
                        {
                        }
                    }

                    if (!resolved)
                    {
                        const auto rev = MechMainWindow::resolveWorldRevoluteFace(fid, geo, calc, rendWidget);
                        if (rev.valid && rev.isRevoluteAxis && rev.axis.lengthSquared() > 1e-12f)
                        {
                            axisLoc = toEig(rev.origin);
                            axisDir = toEig(rev.axis);
                            radius = rev.radius;
                            resolved = true;
                        }
                    }

                    if (!resolved || !axisLoc.allFinite() || axisDir.squaredNorm() <= 1e-12)
                        continue;

                    RevoluteFeatureCluster feat;
                    feat.axis = canonicalizeAxis(axisDir);
                    feat.origin = axisLoc;
                    feat.radius = std::max(0.0, radius);
                    feat.isCone = (surfType == EventDispatcher::mGeoSurfaceType::Cone);
                    feat.hasIntrinsicAxialStop = (surfType == EventDispatcher::mGeoSurfaceType::Cone
                                                  || surfType == EventDispatcher::mGeoSurfaceType::Torus);
                    feat.areaMm2 = patch.areaMm2;
                    feat.aabbMin = patch.aabbMin;
                    feat.aabbMax = patch.aabbMax;
                    feat.faceIds.push_back(fid);

                    double sLo = 1e300, sHi = -1e300;
                    for (const auto& p : patch.samplePts)
                    {
                        const double s = (p - feat.origin).dot(feat.axis);
                        sLo = std::min(sLo, s);
                        sHi = std::max(sHi, s);
                    }
                    if (sLo <= sHi)
                    {
                        feat.sMin = sLo;
                        feat.sMax = sHi;
                    }
                    feat.angleMask = computeAngularMask36(patch.samplePts, feat.origin, feat.axis);

                    // 利用三角片外法向与径向矢量点积识别凸外轴 (+1) 与凹内孔 (-1)
                    double radialVote = 0.0;
                    for (std::size_t ti = 0; ti < patch.triWeightedNormals.size() && ti < patch.triCentroids.size(); ++ti)
                    {
                        const Eigen::Vector3d d = patch.triCentroids[ti] - feat.origin;
                        const Eigen::Vector3d rVec = d - feat.axis * d.dot(feat.axis);
                        const double rLen = rVec.norm();
                        if (rLen > 1e-6)
                            radialVote += patch.triWeightedNormals[ti].dot(rVec / rLen);
                    }
                    if (std::abs(radialVote) > 1e-3 * patch.areaMm2)
                        feat.radialPolarity = (radialVote > 0.0) ? +1 : -1;

                    rawRevs.push_back(std::move(feat));
                }
                // -------------------- 2. 球面 (球头 / 球窝) --------------------
                else if (surfType == EventDispatcher::mGeoSurfaceType::Sphere)
                {
                    Eigen::Vector3d sphCenter = patch.areaCentroid;
                    double sphR = 0.0;
                    bool okSph = false;
                    try
                    {
                        const auto sp = geo.sphereParams(faceRef);
                        if (sp.ok && sp.radius > 1e-6)
                        {
                            sphR = sp.radius;
                            const Eigen::Vector3d c0(sp.center.x(), sp.center.y(), sp.center.z());
                            bool directOk = c0.allFinite() && !patch.samplePts.empty();
                            if (directOk)
                            {
                                for (const auto& p : patch.samplePts)
                                {
                                    if (std::abs((p - c0).norm() - sphR) > std::max(0.05, sphR * 0.015))
                                    {
                                        directOk = false;
                                        break;
                                    }
                                }
                            }
                            if (directOk)
                            {
                                sphCenter = c0;
                                okSph = true;
                            }
                            else if (patch.samplePts.size() >= 4)
                            {
                                Eigen::Vector3d nSeed = patch.sumNormal.squaredNorm() > 1e-12
                                                            ? patch.sumNormal.normalized()
                                                            : Eigen::Vector3d(0.0, 0.0, 1.0);
                                const Eigen::Vector3d seeds[2] = {
                                    patch.areaCentroid - sphR * nSeed,
                                    patch.areaCentroid + sphR * nSeed
                                };
                                double bestErr = 1e30;
                                for (const auto& s0 : seeds)
                                {
                                    Eigen::Vector3d c = s0;
                                    for (int it = 0; it < 10; ++it)
                                    {
                                        Eigen::Matrix3d H = Eigen::Matrix3d::Identity() * 1e-9;
                                        Eigen::Vector3d g = Eigen::Vector3d::Zero();
                                        for (const auto& p : patch.samplePts)
                                        {
                                            const Eigen::Vector3d dp = p - c;
                                            const double rho = dp.norm();
                                            if (rho <= 1e-12)
                                                continue;
                                            const Eigen::Vector3d jRow = -dp / rho;
                                            H.noalias() += jRow * jRow.transpose();
                                            g.noalias() += jRow * (rho - sphR);
                                        }
                                        const Eigen::Vector3d step = -H.ldlt().solve(g);
                                        c += step;
                                        if (step.norm() < 1e-9)
                                            break;
                                    }
                                    double maxE = 0.0;
                                    for (const auto& p : patch.samplePts)
                                        maxE = std::max(maxE, std::abs((p - c).norm() - sphR));
                                    if (maxE < bestErr)
                                    {
                                        bestErr = maxE;
                                        sphCenter = c;
                                    }
                                }
                                if (bestErr <= std::max(0.12, sphR * 0.025))
                                    okSph = true;
                            }
                        }
                    }
                    catch (...)
                    {
                    }

                    if (!okSph)
                    {
                        const auto rev = MechMainWindow::resolveWorldRevoluteFace(fid, geo, calc, rendWidget);
                        if (rev.valid && rev.radius > 1e-6)
                        {
                            sphCenter = toEig(rev.origin);
                            sphR = rev.radius;
                            okSph = true;
                        }
                    }

                    if (okSph && sphR > 0.5)
                    {
                        SphereFeatureCluster sf;
                        sf.center = sphCenter;
                        sf.radius = sphR;
                        sf.areaMm2 = patch.areaMm2;
                        sf.aabbMin = patch.aabbMin;
                        sf.aabbMax = patch.aabbMax;
                        sf.faceIds.push_back(fid);
                        sf.maxChordMm = (patch.aabbMax - patch.aabbMin).norm();

                        double vote = 0.0;
                        for (std::size_t ti = 0; ti < patch.triWeightedNormals.size() && ti < patch.triCentroids.size(); ++ti)
                        {
                            const Eigen::Vector3d rVec = patch.triCentroids[ti] - sphCenter;
                            const double rLen = rVec.norm();
                            if (rLen > 1e-6)
                                vote += patch.triWeightedNormals[ti].dot(rVec / rLen);
                        }
                        if (std::abs(vote) > 1e-3 * patch.areaMm2)
                            sf.radialPolarity = (vote > 0.0) ? +1 : -1;

                        rawSpheres.push_back(std::move(sf));
                    }
                }
                // -------------------- 3. 平面 (止推端面 / 导槽面 / 贴合面) --------------------
                else if (surfType == EventDispatcher::mGeoSurfaceType::Plane)
                {
                    if (patch.areaMm2 < 1.0)
                        continue;

                    Eigen::Vector3d nrm = Eigen::Vector3d::Zero();
                    if (patch.sumNormal.squaredNorm() > 1e-16)
                        nrm = patch.sumNormal.normalized();
                    else
                    {
                        const auto rev = MechMainWindow::resolveWorldRevoluteFace(fid, geo, calc, rendWidget);
                        if (rev.valid && rev.axis.lengthSquared() > 1e-12f)
                            nrm = toEig(rev.axis).normalized();
                    }
                    if (nrm.squaredNorm() <= 1e-12)
                        continue;

                    PlaneFeatureFace pf;
                    pf.faceId = fid;
                    pf.centroid = patch.areaCentroid;
                    pf.normal = nrm;
                    pf.areaMm2 = patch.areaMm2;
                    pf.aabbMin = patch.aabbMin;
                    pf.aabbMax = patch.aabbMax;
                    pf.samplePts = patch.samplePts;
                    body.planes.push_back(std::move(pf));
                }
            }

            // ============ 同运动体内部分裂圆柱/回转面聚类（合并 STEP 常见的两半圆 180°+180° 孔轴面与双耳同轴孔） ============
            const double intraCosTol = std::cos(1.5 * kDegToRad);
            std::vector<bool> revMerged(rawRevs.size(), false);
            for (std::size_t i = 0; i < rawRevs.size(); ++i)
            {
                if (revMerged[i])
                    continue;
                RevoluteFeatureCluster cur = rawRevs[i];
                revMerged[i] = true;

                bool expanded = true;
                while (expanded)
                {
                    expanded = false;
                    for (std::size_t j = i + 1; j < rawRevs.size(); ++j)
                    {
                        if (revMerged[j])
                            continue;
                        const auto& oth = rawRevs[j];
                        if (cur.isCone != oth.isCone)
                            continue;
                        if (std::abs(cur.axis.dot(oth.axis)) < intraCosTol)
                            continue;
                        if (linePerpendicularOffset(cur.origin, cur.axis, oth.origin, oth.axis) > 0.18)
                            continue;
                        const double rDiff = std::abs(cur.radius - oth.radius);
                        if (!cur.hasIntrinsicAxialStop && rDiff > std::max(0.10, 0.02 * std::max(cur.radius, oth.radius)))
                            continue;
                        if (cur.radialPolarity != 0 && oth.radialPolarity != 0 && cur.radialPolarity != oth.radialPolarity)
                            continue;

                        // 合并同一构件上的分裂半圆孔或双耳同轴销孔（保留完整跨度，避免同一零件双耳生成重复副）
                        const double othShift = (oth.origin - cur.origin).dot(cur.axis);
                        const double othSign = (cur.axis.dot(oth.axis) >= 0.0) ? 1.0 : -1.0;
                        const double oMin = othShift + std::min(othSign * oth.sMin, othSign * oth.sMax);
                        const double oMax = othShift + std::max(othSign * oth.sMin, othSign * oth.sMax);

                        cur.sMin = std::min(cur.sMin, oMin);
                        cur.sMax = std::max(cur.sMax, oMax);
                        cur.angleMask |= oth.angleMask;
                        cur.hasIntrinsicAxialStop = cur.hasIntrinsicAxialStop || oth.hasIntrinsicAxialStop;
                        cur.radius = (cur.areaMm2 * cur.radius + oth.areaMm2 * oth.radius)
                                     / std::max(1e-9, cur.areaMm2 + oth.areaMm2);
                        cur.areaMm2 += oth.areaMm2;
                        cur.aabbMin = cur.aabbMin.cwiseMin(oth.aabbMin);
                        cur.aabbMax = cur.aabbMax.cwiseMax(oth.aabbMax);
                        if (cur.radialPolarity == 0)
                            cur.radialPolarity = oth.radialPolarity;
                        cur.faceIds.insert(cur.faceIds.end(), oth.faceIds.begin(), oth.faceIds.end());

                        revMerged[j] = true;
                        expanded = true;
                    }
                }

                // 过滤边缘小倒圆角（包角不足阈值且非圆锥/圆环定位面）
                const double minArc = std::clamp(options.minCylinderArcDeg, 45.0, 300.0);
                if (!cur.hasIntrinsicAxialStop && cur.arcSpanDeg() < minArc && cur.radius < 12.0)
                    continue;
                if (cur.axialLength() < 0.15 && !cur.hasIntrinsicAxialStop)
                    continue;

                body.revolutes.push_back(std::move(cur));
            }

            // ============ 同运动体内部分裂半球面聚类与球角过渡圆角过滤 ============
            std::vector<bool> sphMerged(rawSpheres.size(), false);
            for (std::size_t i = 0; i < rawSpheres.size(); ++i)
            {
                if (sphMerged[i])
                    continue;
                SphereFeatureCluster cur = rawSpheres[i];
                sphMerged[i] = true;
                for (std::size_t j = i + 1; j < rawSpheres.size(); ++j)
                {
                    if (sphMerged[j])
                        continue;
                    const auto& oth = rawSpheres[j];
                    if ((cur.center - oth.center).norm() <= 0.18
                        && std::abs(cur.radius - oth.radius) <= std::max(0.10, 0.02 * cur.radius))
                    {
                        cur.areaMm2 += oth.areaMm2;
                        cur.aabbMin = cur.aabbMin.cwiseMin(oth.aabbMin);
                        cur.aabbMax = cur.aabbMax.cwiseMax(oth.aabbMax);
                        cur.maxChordMm = (cur.aabbMax - cur.aabbMin).norm();
                        if (cur.radialPolarity == 0)
                            cur.radialPolarity = oth.radialPolarity;
                        cur.faceIds.insert(cur.faceIds.end(), oth.faceIds.begin(), oth.faceIds.end());
                        sphMerged[j] = true;
                    }
                }
                // 剔除八分之一球角小圆角（面积远小于半球且半径很小的拐角球过渡）
                const double sphereFullArea = 4.0 * kPi * cur.radius * cur.radius;
                if (cur.radius < 4.0 && cur.areaMm2 < 0.12 * sphereFullArea)
                    continue;
                if (cur.maxChordMm < 0.75 * cur.radius)
                    continue;
                body.spheres.push_back(std::move(cur));
            }
        }

        struct MatchedCoaxialLine
        {
            Eigen::Vector3d origin{0.0, 0.0, 0.0};
            Eigen::Vector3d axis{0.0, 0.0, 1.0};
            double avgRadius = 0.0;
            double radialClearance = 0.0;
            double coaxialErr = 0.0;
            double angleErrDeg = 0.0;
            double overlapLen = 0.0;
            double lenAct = 0.0;
            double lenBas = 0.0;
            bool hasIntrinsicStop = false;
            bool isPinlessBoreToBore = false;
            bool isShaftInBore = false;
            std::vector<int> actFaces;
            std::vector<int> basFaces;
        };

        struct MatchedPlaneDirectionGroup
        {
            Eigen::Vector3d normal{0.0, 0.0, 1.0}; // 从基本体指向动作体或规范化法向
            Eigen::Vector3d contactCenter{0.0, 0.0, 0.0};
            double minGap = 1e30;
            double minAngleErrDeg = 1e30;
            double overlapAreaEst = 0.0;
            bool hasOppositeClamping = false;      // 槽两侧对向夹持平面
            std::vector<int> actFaces;
            std::vector<int> basFaces;
        };

        // 估算两贴合平面在切平面上的二维投影包围盒交叠面积
        double estimatePlanarOverlapArea(const PlaneFeatureFace& fA,
                                         const PlaneFeatureFace& fB,
                                         const Eigen::Vector3d& unitNormal)
        {
            Eigen::Vector3d u, v;
            MechMainWindow::detail::buildPlaneBasis(unitNormal, u, v);
            const Eigen::Vector3d ref = 0.5 * (fA.centroid + fB.centroid);

            auto projBounds = [&](const PlaneFeatureFace& f, Eigen::Vector2d& lo, Eigen::Vector2d& hi) {
                lo = Eigen::Vector2d(1e30, 1e30);
                hi = Eigen::Vector2d(-1e30, -1e30);
                if (!f.samplePts.empty())
                {
                    for (const auto& p : f.samplePts)
                    {
                        const Eigen::Vector3d d = p - ref;
                        const Eigen::Vector2d q(d.dot(u), d.dot(v));
                        lo = lo.cwiseMin(q);
                        hi = hi.cwiseMax(q);
                    }
                }
                else
                {
                    for (int mask = 0; mask < 8; ++mask)
                    {
                        const Eigen::Vector3d corner(
                            (mask & 1) ? f.aabbMax.x() : f.aabbMin.x(),
                            (mask & 2) ? f.aabbMax.y() : f.aabbMin.y(),
                            (mask & 4) ? f.aabbMax.z() : f.aabbMin.z());
                        const Eigen::Vector3d d = corner - ref;
                        const Eigen::Vector2d q(d.dot(u), d.dot(v));
                        lo = lo.cwiseMin(q);
                        hi = hi.cwiseMax(q);
                    }
                }
            };

            Eigen::Vector2d loA, hiA, loB, hiB;
            projBounds(fA, loA, hiA);
            projBounds(fB, loB, hiB);

            const double dx = std::min(hiA.x(), hiB.x()) - std::max(loA.x(), loB.x());
            const double dy = std::min(hiA.y(), hiB.y()) - std::max(loA.y(), loB.y());
            if (dx <= 0.1 || dy <= 0.1)
                return 0.0;
            return std::min({dx * dy, fA.areaMm2, fB.areaMm2});
        }

        void appendUniqueFaceIds(std::vector<int>& dst, const std::vector<int>& src)
        {
            for (int fid : src)
            {
                if (fid > 0 && std::find(dst.begin(), dst.end(), fid) == dst.end())
                    dst.push_back(fid);
            }
        }
    } // namespace

    QString MotionAssemblyJointBuilder::jointTypeDisplayName(MxFunctions::JointType type)
    {
        return mMotionJointBase::getTypeName(type);
    }

    bool MotionAssemblyJointBuilder::discoverAssemblyJoints(ModelData::mModelData* model,
                                                            const AssemblyJointSearchOptions& options,
                                                            std::vector<AssemblyJointCandidate>& outCandidates,
                                                            QString* outSummary,
                                                            QString* outError)
    {
        outCandidates.clear();
        if (outSummary)
            outSummary->clear();

        if (!model)
        {
            if (outError)
                *outError = QStringLiteral("当前未打开有效模型，无法识别装配运动副。");
            return false;
        }

        auto proxy = mxMotionModel(model);
        auto& rec = MotionModelStore::instance().ensure(model);
        auto& bodyMgr = proxy->getManager<mMotionBodyManager>(Physical_MotionBody);

        // 0. 若尚未建立运动体且开启了自动建体，先对有效几何部件按属性继承批量生成运动体
        int autoCreatedBodyCount = 0;
        if (bodyMgr.getAllIDs().size() < 2 && options.autoCreateBodiesIfMissing)
        {
            const std::vector<int> validPartIds = MechMainWindow::mMotionBodyBatchPanel::collectAllValidCadPartIds(model);
            if (validPartIds.size() >= 2)
            {
                MechMainWindow::BodyBatchInheritOptions inhOpts;
                inhOpts.groupMode = MechMainWindow::BodyBatchInheritOptions::GroupMode::PerPart;
                inhOpts.inheritCadMaterial = true;
                inhOpts.inheritAssemblyTag = true;
                inhOpts.skipEmptyAssemblyShell = true;
                inhOpts.autoFixBaseFrame = options.autoFixBaseWhenCreatingBodies;

                std::vector<int> newBodyIds;
                MechMainWindow::mMotionBodyBatchPanel::batchCreateMotionBodiesEx(
                    model, validPartIds, inhOpts, nullptr, &newBodyIds);
                autoCreatedBodyCount = static_cast<int>(newBodyIds.size());

                // 若名称规则未命中基座/机架，且当前无任何固定体，自动将质量/体积最大的基准体设为固定机架
                if (options.autoFixBaseWhenCreatingBodies && !bodyMgr.getAllIDs().empty())
                {
                    bool hasAnyFixed = false;
                    int heaviestId = -1;
                    double maxMass = -1.0;
                    for (int bid : bodyMgr.getAllIDs())
                    {
                        if (auto* b = bodyMgr.getData(bid))
                        {
                            if (b->getIsFixed())
                            {
                                hasAnyFixed = true;
                                break;
                            }
                            if (b->getMass() > maxMass)
                            {
                                maxMass = b->getMass();
                                heaviestId = bid;
                            }
                        }
                    }
                    if (!hasAnyFixed && heaviestId >= 0)
                    {
                        if (auto* baseBody = bodyMgr.getData(heaviestId))
                        {
                            baseBody->setIsFixed(true);
                            emit MotionWorkbenchSignals::instance()->createUpdateMotionBodySig(false, heaviestId);
                        }
                    }
                }
            }
        }

        syncRecordToDocument(model, rec);

        const std::vector<int> allBodyIds = bodyMgr.getAllIDs();
        if (allBodyIds.size() < 2)
        {
            if (outError)
                *outError = QStringLiteral("当前模型运动体数量少于 2 个（且未检测到足够的多部件 CAD 几何），请先导入多零件装配模型。");
            return false;
        }

        GeoServer::mGeoEngineHandle* geoEngine =
            (model->getGeoEngineDataMgr()) ? &model->getGeoEngineDataMgr()->engine() : nullptr;
        if (!geoEngine)
        {
            if (outError)
                *outError = QStringLiteral("当前模型几何引擎未就绪，无法解析 B-Rep 装配配合曲面。");
            return false;
        }

        const std::set<int> selectedSet(options.selectedBodyIds.begin(), options.selectedBodyIds.end());
        const bool hasFilter = !selectedSet.empty();

        // 收集已存在的运动副以便标记去重
        struct ExistingJointRecord
        {
            int bodyA = -1;
            int bodyB = -1;
            JointType type = JointType::Revolute;
            Eigen::Vector3d origin{0.0, 0.0, 0.0};
            Eigen::Vector3d axis{0.0, 0.0, 1.0};
        };
        std::vector<ExistingJointRecord> existingJoints;
        auto& jointMgr = proxy->getManager<mMotionJointManager>(Physical_MotionJoint);
        for (int jid : jointMgr.getAllIDs())
        {
            auto* jb = jointMgr.getData(jid);
            if (!jb)
                continue;
            const int a = MechMainWindow::mMotionRefMap::get(Physical_MotionJoint, jid, Physical_MotionBody, MapRelation_MotionActionBody);
            const int b = MechMainWindow::mMotionRefMap::get(Physical_MotionJoint, jid, Physical_MotionBody, MapRelation_MotionBaseBody);
            if (a < 0 || b < 0 || a == b)
                continue;
            ExistingJointRecord ej;
            ej.bodyA = std::min(a, b);
            ej.bodyB = std::max(a, b);
            ej.type = jb->getType();
            if (auto* basic = dynamic_cast<mMotionJointBasic*>(jb))
            {
                ej.origin = toEig(basic->getOrigin());
                ej.axis = canonicalizeAxis(toEig(basic->getAxis()));
            }
            existingJoints.push_back(ej);
        }

        // 1. 提取各运动体的世界坐标面离散缓存与包围盒
        std::vector<BodyMateTopology> bodies;
        bodies.reserve(allBodyIds.size());
        for (int bid : allBodyIds)
        {
            if (hasFilter && !options.selectedAgainstAll && selectedSet.find(bid) == selectedSet.end())
                continue;
            auto* body = bodyMgr.getData(bid);
            if (!body)
                continue;
            BodyMateTopology topo;
            if (collectBodyRawFacePatches(model, rec, geoEngine, body, topo))
                bodies.push_back(std::move(topo));
        }

        if (bodies.size() < 2)
        {
            if (outError)
                *outError = QStringLiteral("绑定了有效三维 CAD 几何面的运动体不足 2 个，无法识别装配配合关系。");
            return false;
        }

        // 2. 体级包围盒宽相筛选，并为每个参与配对的体构建近邻交叠带
        const double radialTol = std::max(0.02, options.radialClearanceTolMm);
        const double coaxialTol = std::max(0.02, options.coaxialOffsetTolMm);
        const double faceGapTol = std::max(0.02, options.faceGapTolMm);
        const double angleTolRad = std::clamp(options.angleTolDeg, 0.1, 15.0) * kDegToRad;
        const double cosParallelTol = std::cos(angleTolRad);
        const double broadPad = std::max({radialTol, coaxialTol, faceGapTol}) + 3.5;

        std::vector<std::pair<std::size_t, std::size_t>> closeBodyPairs;
        std::vector<std::vector<std::pair<Eigen::Vector3d, Eigen::Vector3d>>> bodyNeighborBands(bodies.size());

        for (std::size_t i = 0; i < bodies.size(); ++i)
        {
            for (std::size_t j = i + 1; j < bodies.size(); ++j)
            {
                const auto& b1 = bodies[i];
                const auto& b2 = bodies[j];
                if (b1.isFixed && b2.isFixed)
                    continue;
                if (hasFilter && options.selectedAgainstAll)
                {
                    if (selectedSet.find(b1.bodyId) == selectedSet.end()
                        && selectedSet.find(b2.bodyId) == selectedSet.end())
                        continue;
                }
                const double boxGap = aabbGapDistance(b1.aabbMin, b1.aabbMax, b2.aabbMin, b2.aabbMax);
                if (boxGap > broadPad)
                    continue;

                closeBodyPairs.emplace_back(i, j);
                const Eigen::Vector3d bandLo = b1.aabbMin.cwiseMax(b2.aabbMin) - Eigen::Vector3d::Constant(broadPad + 4.0);
                const Eigen::Vector3d bandHi = b1.aabbMax.cwiseMin(b2.aabbMax) + Eigen::Vector3d::Constant(broadPad + 4.0);
                bodyNeighborBands[i].emplace_back(bandLo, bandHi);
                bodyNeighborBands[j].emplace_back(bandLo, bandHi);
            }
        }

        if (closeBodyPairs.empty())
        {
            if (outSummary)
                *outSummary = QStringLiteral("各运动体间距均超出配合容差范围，未检出装配配合副。");
            return true;
        }

        // 3. 仅对存在近邻交叠带的体提取解析曲面并做内部聚类
        mxr::CCSMRendWidget* rendWidget = nullptr;
        if (auto* cvm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel())
        {
            if (cvm->getModelData() == model)
                rendWidget = cvm->getPreRenderWidget();
        }
        auto calcView = geoEngine->geoCalculate();
        for (std::size_t i = 0; i < bodies.size(); ++i)
        {
            if (!bodyNeighborBands[i].empty())
            {
                extractAndClusterAnalyticFeatures(
                    bodies[i], bodyNeighborBands[i], *geoEngine, calcView, rendWidget, options);
            }
        }

        // 4. 对每一对近邻运动体执行解析几何配合匹配与运动学自由度交集推导
        struct RawPairSynthesis
        {
            AssemblyJointCandidate cand;
            bool isPinlessBorePair = false;
            bool isShaftInBore = false;
        };
        std::vector<RawPairSynthesis> rawCandidates;

        for (const auto& bp : closeBodyPairs)
        {
            // 确定动作体与基本体顺序：固定体始终作为基本体；两活动体时质量/体积较大者优先作为基本体
            bool swapOrder = false;
            if (bodies[bp.first].isFixed && !bodies[bp.second].isFixed)
                swapOrder = true;
            else if (!bodies[bp.first].isFixed && !bodies[bp.second].isFixed
                     && bodies[bp.first].volumeOrMassScore > bodies[bp.second].volumeOrMassScore * 1.15)
                swapOrder = true;

            const BodyMateTopology& act = swapOrder ? bodies[bp.second] : bodies[bp.first];
            const BodyMateTopology& bas = swapOrder ? bodies[bp.first] : bodies[bp.second];

            // ---- (A) 匹配贴合平面方向组 ----
            std::vector<MatchedPlaneDirectionGroup> planeGroups;
            for (const auto& pA : act.planes)
            {
                for (const auto& pB : bas.planes)
                {
                    if (aabbGapDistance(pA.aabbMin, pA.aabbMax, pB.aabbMin, pB.aabbMax) > faceGapTol + 1.0)
                        continue;
                    const double ndot = pA.normal.dot(pB.normal);
                    // 实体外法向相对贴合时反向（ndot <= -cosTol），薄壳中面可能同向（|ndot| >= cosTol）
                    if (std::abs(ndot) < cosParallelTol)
                        continue;

                    const double normalGap = std::abs((pB.centroid - pA.centroid).dot(pA.normal));
                    if (normalGap > faceGapTol)
                        continue;

                    const double overlapArea = estimatePlanarOverlapArea(pA, pB, pA.normal);
                    if (overlapArea < 2.0)
                        continue;

                    const double angErr = std::acos(std::clamp(std::abs(ndot), 0.0, 1.0)) * kRadToDeg;
                    const Eigen::Vector3d canonN = canonicalizeAxis(pA.normal);
                    const Eigen::Vector3d midC = 0.5 * (pA.centroid + pB.centroid);

                    bool grouped = false;
                    for (auto& pg : planeGroups)
                    {
                        if (std::abs(pg.normal.dot(canonN)) >= std::cos(8.0 * kDegToRad))
                        {
                            // 检测是否为导槽两侧平行相隔的夹持面
                            if (std::abs((midC - pg.contactCenter).dot(pg.normal)) > 1.5)
                                pg.hasOppositeClamping = true;
                            pg.contactCenter = (pg.overlapAreaEst * pg.contactCenter + overlapArea * midC)
                                               / std::max(1e-9, pg.overlapAreaEst + overlapArea);
                            pg.overlapAreaEst += overlapArea;
                            pg.minGap = std::min(pg.minGap, normalGap);
                            pg.minAngleErrDeg = std::min(pg.minAngleErrDeg, angErr);
                            appendUniqueFaceIds(pg.actFaces, {pA.faceId});
                            appendUniqueFaceIds(pg.basFaces, {pB.faceId});
                            grouped = true;
                            break;
                        }
                    }
                    if (!grouped)
                    {
                        MatchedPlaneDirectionGroup pg;
                        pg.normal = canonN;
                        pg.contactCenter = midC;
                        pg.minGap = normalGap;
                        pg.minAngleErrDeg = angErr;
                        pg.overlapAreaEst = overlapArea;
                        pg.actFaces = {pA.faceId};
                        pg.basFaces = {pB.faceId};
                        planeGroups.push_back(std::move(pg));
                    }
                }
            }

            // ---- (B) 匹配同轴回转面（圆柱/圆锥/圆环）轴线组 ----
            std::vector<MatchedCoaxialLine> coaxialLines;
            for (const auto& rA : act.revolutes)
            {
                for (const auto& rB : bas.revolutes)
                {
                    const double adot = std::abs(rA.axis.dot(rB.axis));
                    if (adot < cosParallelTol)
                        continue;

                    // 排除两外凸圆柱外部并排相切（如齿轮外啮合或滚轮外接触）：二者均为凸外柱面时不能形成同轴轴孔配合
                    if (rA.radialPolarity > 0 && rB.radialPolarity > 0 && !rA.hasIntrinsicAxialStop && !rB.hasIntrinsicAxialStop)
                        continue;

                    const double perpErr = linePerpendicularOffset(rA.origin, rA.axis, rB.origin, rB.axis);
                    if (perpErr > coaxialTol)
                        continue;

                    const double rDiff = std::abs(rA.radius - rB.radius);
                    const bool bothConesOrTori = (rA.hasIntrinsicAxialStop || rB.hasIntrinsicAxialStop);
                    if (!bothConesOrTori && rDiff > radialTol)
                        continue;

                    const Eigen::Vector3d sharedAxis = canonicalizeAxis(
                        rA.axis + ((rA.axis.dot(rB.axis) >= 0.0) ? rB.axis : -rB.axis));
                    const Eigen::Vector3d refPt = 0.5 * (rA.axialMidpoint() + rB.axialMidpoint());

                    auto projectInterval = [&](const RevoluteFeatureCluster& rf, double& lo, double& hi) {
                        const double shift = (rf.origin - refPt).dot(sharedAxis);
                        const double sgn = (rf.axis.dot(sharedAxis) >= 0.0) ? 1.0 : -1.0;
                        const double a = shift + sgn * rf.sMin;
                        const double b = shift + sgn * rf.sMax;
                        lo = std::min(a, b);
                        hi = std::max(a, b);
                    };

                    double loA = 0.0, hiA = 0.0, loB = 0.0, hiB = 0.0;
                    projectInterval(rA, loA, hiA);
                    projectInterval(rB, loB, hiB);

                    const double overlap = std::min(hiA, hiB) - std::max(loA, loB);
                    const bool bothHoles = (rA.radialPolarity <= 0 && rB.radialPolarity <= 0);
                    const bool oneShaftOneHole = (rA.radialPolarity * rB.radialPolarity < 0)
                                                 || (overlap > 0.25 && !(rA.radialPolarity < 0 && rB.radialPolarity < 0));

                    // 轴孔插接要求存在真实轴向交叠；省去销钉模型的双耳对孔配合允许相邻耳面微间隙贴合
                    const double maxPinlessAxialGap = std::max(4.0, 1.25 * std::max(rA.radius, rB.radius));
                    if (overlap < -maxPinlessAxialGap)
                        continue;
                    if (!bothHoles && overlap < -0.5)
                        continue;

                    // 若为无重叠对孔（省去销钉），需存在轴向邻近的耳片贴合平面或微小间隙加以佐证，避免远处巧合同轴孔误连
                    const bool pinlessBore = (overlap <= 0.15 && bothHoles);
                    if (pinlessBore)
                    {
                        bool hasEarProximity = (-overlap <= 1.5);
                        for (const auto& pg : planeGroups)
                        {
                            if (std::abs(pg.normal.dot(sharedAxis)) >= std::cos(10.0 * kDegToRad))
                            {
                                hasEarProximity = true;
                                break;
                            }
                        }
                        if (!hasEarProximity)
                            continue;
                    }

                    const double midS = (overlap >= 0.0)
                                            ? 0.5 * (std::max(loA, loB) + std::min(hiA, hiB))
                                            : 0.5 * (std::min(hiA, hiB) + std::max(loA, loB));
                    const Eigen::Vector3d jointOrg = refPt + sharedAxis * midS;
                    const double angErrDeg = std::acos(std::clamp(adot, 0.0, 1.0)) * kRadToDeg;
                    const double avgR = 0.5 * (rA.radius + rB.radius);

                    bool mergedLine = false;
                    for (auto& cl : coaxialLines)
                    {
                        if (std::abs(cl.axis.dot(sharedAxis)) >= cosParallelTol
                            && linePerpendicularOffset(cl.origin, cl.axis, jointOrg, sharedAxis) <= coaxialTol * 1.5)
                        {
                            cl.origin = 0.5 * (cl.origin + jointOrg);
                            cl.avgRadius = 0.5 * (cl.avgRadius + avgR);
                            cl.radialClearance = std::min(cl.radialClearance, rDiff);
                            cl.coaxialErr = std::min(cl.coaxialErr, perpErr);
                            cl.angleErrDeg = std::min(cl.angleErrDeg, angErrDeg);
                            cl.overlapLen = std::max(cl.overlapLen, std::max(0.0, overlap));
                            cl.lenAct = std::max(cl.lenAct, hiA - loA);
                            cl.lenBas = std::max(cl.lenBas, hiB - loB);
                            cl.hasIntrinsicStop = cl.hasIntrinsicStop || bothConesOrTori;
                            cl.isShaftInBore = cl.isShaftInBore || oneShaftOneHole;
                            cl.isPinlessBoreToBore = cl.isPinlessBoreToBore && pinlessBore;
                            appendUniqueFaceIds(cl.actFaces, rA.faceIds);
                            appendUniqueFaceIds(cl.basFaces, rB.faceIds);
                            mergedLine = true;
                            break;
                        }
                    }
                    if (!mergedLine)
                    {
                        MatchedCoaxialLine cl;
                        cl.origin = jointOrg;
                        cl.axis = sharedAxis;
                        cl.avgRadius = avgR;
                        cl.radialClearance = rDiff;
                        cl.coaxialErr = perpErr;
                        cl.angleErrDeg = angErrDeg;
                        cl.overlapLen = std::max(0.0, overlap);
                        cl.lenAct = hiA - loA;
                        cl.lenBas = hiB - loB;
                        cl.hasIntrinsicStop = bothConesOrTori;
                        cl.isShaftInBore = oneShaftOneHole;
                        cl.isPinlessBoreToBore = pinlessBore;
                        cl.actFaces = rA.faceIds;
                        cl.basFaces = rB.faceIds;
                        coaxialLines.push_back(std::move(cl));
                    }
                }
            }

            // ---- (C) 匹配同心球头-球窝 ----
            struct MatchedConcentricSphere
            {
                Eigen::Vector3d center{0.0, 0.0, 0.0};
                double avgRadius = 0.0;
                double clearance = 0.0;
                double centerErr = 0.0;
                std::vector<int> actFaces;
                std::vector<int> basFaces;
            };
            std::vector<MatchedConcentricSphere> sphereMates;
            for (const auto& sA : act.spheres)
            {
                for (const auto& sB : bas.spheres)
                {
                    if (sA.radialPolarity > 0 && sB.radialPolarity > 0)
                        continue;
                    const double cErr = (sA.center - sB.center).norm();
                    const double rErr = std::abs(sA.radius - sB.radius);
                    if (cErr > coaxialTol * 1.5 || rErr > radialTol)
                        continue;

                    const Eigen::Vector3d midC = 0.5 * (sA.center + sB.center);
                    bool merged = false;
                    for (auto& sm : sphereMates)
                    {
                        if ((sm.center - midC).norm() <= coaxialTol * 2.0)
                        {
                            sm.center = 0.5 * (sm.center + midC);
                            sm.centerErr = std::min(sm.centerErr, cErr);
                            sm.clearance = std::min(sm.clearance, rErr);
                            appendUniqueFaceIds(sm.actFaces, sA.faceIds);
                            appendUniqueFaceIds(sm.basFaces, sB.faceIds);
                            merged = true;
                            break;
                        }
                    }
                    if (!merged)
                    {
                        MatchedConcentricSphere sm;
                        sm.center = midC;
                        sm.avgRadius = 0.5 * (sA.radius + sB.radius);
                        sm.clearance = rErr;
                        sm.centerErr = cErr;
                        sm.actFaces = sA.faceIds;
                        sm.basFaces = sB.faceIds;
                        sphereMates.push_back(std::move(sm));
                    }
                }
            }

            // ---- (D) 运动学自由度交集综合判别 ----
            AssemblyJointCandidate cand;
            cand.actionBodyId = act.bodyId;
            cand.baseBodyId = bas.bodyId;
            cand.actionBodyName = act.bodyName;
            cand.baseBodyName = bas.bodyName;
            cand.actionIsFixed = act.isFixed;
            cand.baseIsFixed = bas.isFixed;
            bool recognized = false;
            bool pairIsPinlessBore = false;
            bool pairIsShaftInBore = false;

            if (coaxialLines.size() >= 2)
            {
                // 检查前两条主同轴线是否平行非共线（双导柱或双螺栓法兰）
                std::sort(coaxialLines.begin(), coaxialLines.end(), [](const MatchedCoaxialLine& a, const MatchedCoaxialLine& b) {
                    return a.overlapLen > b.overlapLen;
                });
                const auto& L1 = coaxialLines[0];
                const auto& L2 = coaxialLines[1];
                const bool axesParallel = std::abs(L1.axis.dot(L2.axis)) >= cosParallelTol;
                const double lineSep = linePerpendicularOffset(L1.origin, L1.axis, L2.origin, L2.axis);

                bool hasThrustPlane = false;
                std::vector<int> thrustActF, thrustBasF;
                for (const auto& pg : planeGroups)
                {
                    if (std::abs(pg.normal.dot(L1.axis)) >= cosParallelTol)
                    {
                        hasThrustPlane = true;
                        appendUniqueFaceIds(thrustActF, pg.actFaces);
                        appendUniqueFaceIds(thrustBasF, pg.basFaces);
                    }
                }

                cand.origin = toQVec(0.5 * (L1.origin + L2.origin));
                cand.axis = toQVec(L1.axis);
                cand.detectedRadiusMm = 0.5 * (L1.avgRadius + L2.avgRadius);
                cand.clearanceMm = 0.5 * (L1.radialClearance + L2.radialClearance);
                cand.coaxialErrorMm = std::max(L1.coaxialErr, L2.coaxialErr);
                cand.angleErrorDeg = std::max(L1.angleErrDeg, L2.angleErrDeg);
                appendUniqueFaceIds(cand.actionFaceIds, L1.actFaces);
                appendUniqueFaceIds(cand.actionFaceIds, L2.actFaces);
                appendUniqueFaceIds(cand.baseFaceIds, L1.basFaces);
                appendUniqueFaceIds(cand.baseFaceIds, L2.basFaces);

                if (axesParallel && lineSep > std::max(2.0, 0.5 * (L1.avgRadius + L2.avgRadius)))
                {
                    if (hasThrustPlane || L1.hasIntrinsicStop || L2.hasIntrinsicStop)
                    {
                        cand.jointType = JointType::Fixed;
                        cand.matePattern = QStringLiteral("双销法兰固连");
                        cand.detailReason = QStringLiteral("检出 2 组平行非共线同轴孔轴 (轴距 %1 mm) 且带轴向贴合端面，6 自由度全锁死 → 固定副")
                                                .arg(lineSep, 0, 'f', 1);
                        appendUniqueFaceIds(cand.actionFaceIds, thrustActF);
                        appendUniqueFaceIds(cand.baseFaceIds, thrustBasF);
                    }
                    else
                    {
                        cand.jointType = JointType::Translational;
                        cand.matePattern = QStringLiteral("双平行导柱滑移");
                        cand.detailReason = QStringLiteral("检出 2 根平行非共线同轴导柱 (轴距 %1 mm) 限制绕轴自转，保留轴向滑移 → 移动副")
                                                .arg(lineSep, 0, 'f', 1);
                    }
                    cand.confidenceScore = 94.0;
                    recognized = true;
                }
                else
                {
                    // 非平行相交多轴孔联接 → 固定副
                    cand.jointType = JointType::Fixed;
                    cand.matePattern = QStringLiteral("多向交叉销轴固连");
                    cand.detailReason = QStringLiteral("检出非平行交叉同轴销孔配合，全部相对运动锁死 → 固定副");
                    cand.confidenceScore = 90.0;
                    recognized = true;
                }
            }
            else if (coaxialLines.size() == 1)
            {
                const auto& L = coaxialLines.front();
                bool hasThrustPlane = L.hasIntrinsicStop;
                bool hasAntiRotKeyPlane = false;
                double thrustGap = 0.0;
                std::vector<int> planeActF, planeBasF;

                for (const auto& pg : planeGroups)
                {
                    const double cosToAxis = std::abs(pg.normal.dot(L.axis));
                    if (cosToAxis >= cosParallelTol)
                    {
                        hasThrustPlane = true;
                        thrustGap = pg.minGap;
                        appendUniqueFaceIds(planeActF, pg.actFaces);
                        appendUniqueFaceIds(planeBasF, pg.basFaces);
                    }
                    else if (cosToAxis <= std::sin(8.0 * kDegToRad) && pg.overlapAreaEst >= 8.0)
                    {
                        hasAntiRotKeyPlane = true;
                        appendUniqueFaceIds(planeActF, pg.actFaces);
                        appendUniqueFaceIds(planeBasF, pg.basFaces);
                    }
                }

                cand.origin = toQVec(L.origin);
                cand.axis = toQVec(L.axis);
                cand.detectedRadiusMm = L.avgRadius;
                cand.axialOverlapMm = L.overlapLen;
                cand.clearanceMm = L.radialClearance;
                cand.coaxialErrorMm = L.coaxialErr;
                cand.angleErrorDeg = L.angleErrDeg;
                cand.actionFaceIds = L.actFaces;
                cand.baseFaceIds = L.basFaces;
                appendUniqueFaceIds(cand.actionFaceIds, planeActF);
                appendUniqueFaceIds(cand.baseFaceIds, planeBasF);
                pairIsPinlessBore = L.isPinlessBoreToBore;
                pairIsShaftInBore = L.isShaftInBore;

                const double minLen = std::max(0.5, std::min(L.lenAct, L.lenBas));
                const double maxLen = std::max(L.lenAct, L.lenBas);
                const bool isLongSlidingSleeve = (!hasThrustPlane && !L.isPinlessBoreToBore
                                                  && maxLen >= 1.8 * minLen && (maxLen - minLen) >= 5.0);

                if (hasAntiRotKeyPlane && !hasThrustPlane)
                {
                    cand.jointType = JointType::Translational;
                    cand.matePattern = QStringLiteral("同轴导向+防转键面");
                    cand.detailReason = QStringLiteral("同轴圆柱 (R=%1 mm) 配合正交防转导平面，锁死回转仅留轴向滑移 → 移动副")
                                            .arg(L.avgRadius, 0, 'f', 2);
                    cand.confidenceScore = 92.0;
                }
                else if (options.coaxialMode == CoaxialDefaultMode::PreferCylindrical && !hasThrustPlane)
                {
                    cand.jointType = JointType::Cylindrical;
                    cand.matePattern = QStringLiteral("同轴圆柱配合");
                    cand.detailReason = QStringLiteral("同轴圆柱配合 (R=%1 mm，偏心 %2 mm)，按策略生成柱面副")
                                            .arg(L.avgRadius, 0, 'f', 2)
                                            .arg(L.coaxialErr, 0, 'f', 3);
                    cand.confidenceScore = 88.0;
                }
                else if (options.coaxialMode == CoaxialDefaultMode::AutoShoulderOrLength && isLongSlidingSleeve)
                {
                    cand.jointType = JointType::Cylindrical;
                    cand.matePattern = QStringLiteral("同轴长滑套/缸筒");
                    cand.detailReason = QStringLiteral("同轴内外圆柱滑套 (R=%1 mm，长径行程 %2/%3 mm) 且无轴向止推端面 → 柱面副")
                                            .arg(L.avgRadius, 0, 'f', 2)
                                            .arg(maxLen, 0, 'f', 1)
                                            .arg(minLen, 0, 'f', 1);
                    cand.confidenceScore = 91.0;
                }
                else
                {
                    cand.jointType = JointType::Revolute;
                    if (hasThrustPlane)
                    {
                        cand.matePattern = L.hasIntrinsicStop
                                               ? QStringLiteral("同轴锥面/圆环铰接")
                                               : QStringLiteral("同轴销孔+止推端面");
                        cand.detailReason = QStringLiteral("同轴回转面 (R=%1 mm，偏心 %2 mm) + 轴向止推定位端面 (间隙 %3 mm) → 旋转副")
                                                .arg(L.avgRadius, 0, 'f', 2)
                                                .arg(L.coaxialErr, 0, 'f', 3)
                                                .arg(thrustGap, 0, 'f', 3);
                        cand.confidenceScore = 97.0;
                    }
                    else if (L.isPinlessBoreToBore)
                    {
                        cand.matePattern = QStringLiteral("同轴对孔铰接");
                        cand.detailReason = QStringLiteral("两构件同轴销孔对齐 (R=%1 mm，偏心 %2 mm，无显式销钉实体) → 旋转副")
                                                .arg(L.avgRadius, 0, 'f', 2)
                                                .arg(L.coaxialErr, 0, 'f', 3);
                        cand.confidenceScore = 90.0;
                    }
                    else
                    {
                        cand.matePattern = QStringLiteral("同轴销孔配合");
                        cand.detailReason = QStringLiteral("同轴轴孔配合 (R=%1 mm，轴向重叠 %2 mm，径向间隙 %3 mm) → 旋转副")
                                                .arg(L.avgRadius, 0, 'f', 2)
                                                .arg(L.overlapLen, 0, 'f', 1)
                                                .arg(L.radialClearance, 0, 'f', 3);
                        cand.confidenceScore = 93.0;
                    }
                }
                recognized = true;
            }
            else if (sphereMates.size() >= 2)
            {
                const Eigen::Vector3d lineDir = canonicalizeAxis(sphereMates[1].center - sphereMates[0].center);
                cand.jointType = JointType::Revolute;
                cand.origin = toQVec(0.5 * (sphereMates[0].center + sphereMates[1].center));
                cand.axis = toQVec(lineDir);
                cand.detectedRadiusMm = 0.5 * (sphereMates[0].avgRadius + sphereMates[1].avgRadius);
                cand.clearanceMm = 0.5 * (sphereMates[0].clearance + sphereMates[1].clearance);
                cand.coaxialErrorMm = std::max(sphereMates[0].centerErr, sphereMates[1].centerErr);
                cand.matePattern = QStringLiteral("双同心球头连心铰");
                cand.detailReason = QStringLiteral("检出 2 处同心球头球窝配合，连心轴唯一保留回转自由度 → 旋转副");
                cand.confidenceScore = 93.0;
                appendUniqueFaceIds(cand.actionFaceIds, sphereMates[0].actFaces);
                appendUniqueFaceIds(cand.actionFaceIds, sphereMates[1].actFaces);
                appendUniqueFaceIds(cand.baseFaceIds, sphereMates[0].basFaces);
                appendUniqueFaceIds(cand.baseFaceIds, sphereMates[1].basFaces);
                recognized = true;
            }
            else if (sphereMates.size() == 1)
            {
                const auto& S = sphereMates.front();
                cand.jointType = JointType::Spherical;
                cand.origin = toQVec(S.center);
                cand.axis = QVector3D(0.0f, 0.0f, 1.0f);
                cand.detectedRadiusMm = S.avgRadius;
                cand.clearanceMm = S.clearance;
                cand.coaxialErrorMm = S.centerErr;
                cand.matePattern = QStringLiteral("同心球头球窝");
                cand.detailReason = QStringLiteral("同心球头与球窝配合 (R=%1 mm，球心偏差 %2 mm，径向间隙 %3 mm) → 球面副")
                                        .arg(S.avgRadius, 0, 'f', 2)
                                        .arg(S.centerErr, 0, 'f', 3)
                                        .arg(S.clearance, 0, 'f', 3);
                cand.confidenceScore = 96.0;
                cand.actionFaceIds = S.actFaces;
                cand.baseFaceIds = S.basFaces;
                recognized = true;
            }
            else if (planeGroups.size() >= 2)
            {
                std::sort(planeGroups.begin(), planeGroups.end(), [](const MatchedPlaneDirectionGroup& a, const MatchedPlaneDirectionGroup& b) {
                    return a.overlapAreaEst > b.overlapAreaEst;
                });
                const auto& P1 = planeGroups[0];
                int idx2 = -1;
                for (std::size_t k = 1; k < planeGroups.size(); ++k)
                {
                    if (P1.normal.cross(planeGroups[k].normal).norm() > std::sin(15.0 * kDegToRad))
                    {
                        idx2 = static_cast<int>(k);
                        break;
                    }
                }
                if (idx2 >= 0)
                {
                    const auto& P2 = planeGroups[static_cast<std::size_t>(idx2)];
                    const Eigen::Vector3d slideDir = canonicalizeAxis(P1.normal.cross(P2.normal));
                    bool lockedThirdDir = false;
                    for (std::size_t k = 0; k < planeGroups.size(); ++k)
                    {
                        if (k == 0 || static_cast<int>(k) == idx2)
                            continue;
                        if (std::abs(planeGroups[k].normal.dot(slideDir)) > std::sin(20.0 * kDegToRad))
                        {
                            lockedThirdDir = true;
                            break;
                        }
                    }

                    const double w1 = P1.overlapAreaEst, w2 = P2.overlapAreaEst;
                    cand.origin = toQVec((w1 * P1.contactCenter + w2 * P2.contactCenter) / std::max(1e-9, w1 + w2));
                    cand.axis = toQVec(slideDir);
                    cand.clearanceMm = std::max(P1.minGap, P2.minGap);
                    cand.angleErrorDeg = std::max(P1.minAngleErrDeg, P2.minAngleErrDeg);
                    appendUniqueFaceIds(cand.actionFaceIds, P1.actFaces);
                    appendUniqueFaceIds(cand.actionFaceIds, P2.actFaces);
                    appendUniqueFaceIds(cand.baseFaceIds, P1.basFaces);
                    appendUniqueFaceIds(cand.baseFaceIds, P2.basFaces);

                    if (lockedThirdDir && options.detectMultiPlaneAsFixed)
                    {
                        cand.jointType = JointType::Fixed;
                        cand.matePattern = QStringLiteral("三向正交平面定位");
                        cand.detailReason = QStringLiteral("检出三个线性无关方向的贴合基准平面，全部平动与转动受限 → 固定副");
                        cand.confidenceScore = 82.0;
                        recognized = true;
                    }
                    else if (!lockedThirdDir || P1.hasOppositeClamping || P2.hasOppositeClamping)
                    {
                        cand.jointType = JointType::Translational;
                        cand.matePattern = QStringLiteral("多平面导槽滑轨");
                        cand.detailReason = QStringLiteral("检出两正交/交叉导向贴合平面组，沿两面交线方向自由滑移 → 移动副");
                        cand.confidenceScore = (P1.hasOppositeClamping || P2.hasOppositeClamping) ? 90.0 : 84.0;
                        recognized = true;
                    }
                }
            }
            else if (planeGroups.size() == 1 && options.detectSinglePlaneAsPlanar)
            {
                const auto& P = planeGroups.front();
                if (P.overlapAreaEst >= 20.0)
                {
                    cand.jointType = JointType::Planar;
                    cand.origin = toQVec(P.contactCenter);
                    cand.axis = toQVec(P.normal);
                    cand.clearanceMm = P.minGap;
                    cand.angleErrorDeg = P.minAngleErrDeg;
                    cand.matePattern = QStringLiteral("单平面贴合导向");
                    cand.detailReason = QStringLiteral("单向平面贴合 (交叠面积约 %1 mm²，间隙 %2 mm) → 平面副")
                                            .arg(P.overlapAreaEst, 0, 'f', 1)
                                            .arg(P.minGap, 0, 'f', 3);
                    cand.confidenceScore = 76.0;
                    cand.actionFaceIds = P.actFaces;
                    cand.baseFaceIds = P.basFaces;
                    recognized = true;
                }
            }

            if (recognized)
            {
                cand.suggestedType = cand.jointType;
                rawCandidates.push_back({std::move(cand), pairIsPinlessBore, pairIsShaftInBore});
            }
        }

        // 5. 显式中介销钉三角冗余消解：
        // 若存在显式销钉零件 P，同时与构件 A、构件 B 在同一空间轴线上形成“轴孔插接 (isShaftInBore)”，
        // 则自动剔除 A 与 B 之间因销孔共线额外识别出的“无销对孔 (isPinlessBorePair)”第三条闭合三角冗余边！
        std::vector<bool> dropRedundantPinless(rawCandidates.size(), false);
        for (std::size_t idx = 0; idx < rawCandidates.size(); ++idx)
        {
            if (!rawCandidates[idx].isPinlessBorePair)
                continue;
            const auto& ab = rawCandidates[idx].cand;
            const Eigen::Vector3d orgAB = toEig(ab.origin);
            const Eigen::Vector3d axAB = toEig(ab.axis);

            for (std::size_t m1 = 0; m1 < rawCandidates.size(); ++m1)
            {
                if (m1 == idx || !rawCandidates[m1].isShaftInBore)
                    continue;
                const auto& c1 = rawCandidates[m1].cand;
                int pinBody = -1;
                if (c1.actionBodyId == ab.actionBodyId || c1.baseBodyId == ab.actionBodyId)
                    pinBody = (c1.actionBodyId == ab.actionBodyId) ? c1.baseBodyId : c1.actionBodyId;
                else
                    continue;
                if (pinBody == ab.baseBodyId)
                    continue;
                if (std::abs(toEig(c1.axis).dot(axAB)) < cosParallelTol
                    || linePerpendicularOffset(toEig(c1.origin), toEig(c1.axis), orgAB, axAB) > coaxialTol * 2.0)
                    continue;

                // 检查同一 pinBody 是否也与 ab.baseBodyId 在同轴线上形成轴孔插接
                for (std::size_t m2 = 0; m2 < rawCandidates.size(); ++m2)
                {
                    if (m2 == idx || m2 == m1 || !rawCandidates[m2].isShaftInBore)
                        continue;
                    const auto& c2 = rawCandidates[m2].cand;
                    const bool linksPinAndBase =
                        (c2.actionBodyId == pinBody && c2.baseBodyId == ab.baseBodyId)
                        || (c2.baseBodyId == pinBody && c2.actionBodyId == ab.baseBodyId);
                    if (!linksPinAndBase)
                        continue;
                    if (std::abs(toEig(c2.axis).dot(axAB)) >= cosParallelTol
                        && linePerpendicularOffset(toEig(c2.origin), toEig(c2.axis), orgAB, axAB) <= coaxialTol * 2.0)
                    {
                        dropRedundantPinless[idx] = true;
                        if (options.lockIdleMediatorPin)
                        {
                            // 可选：将显式销钉与基本体一端锁为固定副，消除纯圆柱销钉绕自身轴线的局部空转自由度
                            rawCandidates[m2].cand.jointType = JointType::Fixed;
                            rawCandidates[m2].cand.matePattern += QStringLiteral("(销固连防空转)");
                        }
                        break;
                    }
                }
                if (dropRedundantPinless[idx])
                    break;
            }
        }

        for (std::size_t i = 0; i < rawCandidates.size(); ++i)
        {
            if (!dropRedundantPinless[i])
                outCandidates.push_back(std::move(rawCandidates[i].cand));
        }

        // 6. 标注已存在运动副，并对同一转轴多支点轴承执行“一端定位旋转副 + 一端游动柱面副”防过约束优化 (MBD-KIN-06)
        for (auto& c : outCandidates)
        {
            const int loB = std::min(c.actionBodyId, c.baseBodyId);
            const int hiB = std::max(c.actionBodyId, c.baseBodyId);
            for (const auto& ej : existingJoints)
            {
                if (ej.bodyA == loB && ej.bodyB == hiB)
                {
                    c.alreadyExists = true;
                    c.checked = false;
                    break;
                }
            }
        }

        std::sort(outCandidates.begin(), outCandidates.end(), [](const AssemblyJointCandidate& a, const AssemblyJointCandidate& b) {
            if (a.alreadyExists != b.alreadyExists)
                return !a.alreadyExists;
            if (std::abs(a.confidenceScore - b.confidenceScore) > 0.5)
                return a.confidenceScore > b.confidenceScore;
            if (a.actionBodyId != b.actionBodyId)
                return a.actionBodyId < b.actionBodyId;
            return a.baseBodyId < b.baseBodyId;
        });

        if (options.floatSecondaryCoaxialBearing)
        {
            // 构建连通分量（所有固定机架视为同一大地节点 0）：
            // 若两个候选旋转副落在同一条三维转轴直线上，且形成并联闭环（如舱门左合页座与右合页座共同支承同一扇门），
            // 自动将次支座由“旋转副(锁5)”降阶为“柱面副(锁4，游动端轴承)”，彻底消除轴向热胀/装配过约束！
            std::map<int, int> parent;
            for (const auto& b : bodies)
                parent[b.bodyId] = b.isFixed ? 0 : b.bodyId;
            parent[0] = 0;

            auto findRoot = [&](int x) {
                int r = x;
                while (parent[r] != r) r = parent[r];
                while (x != r) { int nxt = parent[x]; parent[x] = r; x = nxt; }
                return r;
            };
            auto unite = [&](int a, int b) {
                const int ra = findRoot(a), rb = findRoot(b);
                if (ra != rb) parent[ra] = rb;
            };

            struct ActiveHingeAxis
            {
                int movingBodyA = -1;
                int movingBodyB = -1;
                Eigen::Vector3d origin;
                Eigen::Vector3d axis;
            };
            std::vector<ActiveHingeAxis> placedAxes;

            for (const auto& ej : existingJoints)
            {
                if (parent.count(ej.bodyA) && parent.count(ej.bodyB))
                    unite(ej.bodyA, ej.bodyB);
                if (ej.type == JointType::Revolute)
                    placedAxes.push_back({ej.bodyA, ej.bodyB, ej.origin, ej.axis});
            }

            for (auto& c : outCandidates)
            {
                if (c.alreadyExists)
                    continue;
                const int nA = c.actionIsFixed ? 0 : c.actionBodyId;
                const int nB = c.baseIsFixed ? 0 : c.baseBodyId;
                const bool formsClosedLoop = (findRoot(nA) == findRoot(nB));

                if (formsClosedLoop && c.jointType == JointType::Revolute)
                {
                    const Eigen::Vector3d org = toEig(c.origin);
                    const Eigen::Vector3d ax = toEig(c.axis);
                    for (const auto& pa : placedAxes)
                    {
                        const bool sharesBody = (pa.movingBodyA == c.actionBodyId || pa.movingBodyB == c.actionBodyId
                                                 || pa.movingBodyA == c.baseBodyId || pa.movingBodyB == c.baseBodyId);
                        if (sharesBody
                            && std::abs(pa.axis.dot(ax)) >= cosParallelTol
                            && linePerpendicularOffset(pa.origin, pa.axis, org, ax) <= coaxialTol * 2.0)
                        {
                            c.jointType = JointType::Cylindrical;
                            c.downgradedForRedundancy = true;
                            c.matePattern += QStringLiteral("(游动轴承降阶)");
                            c.detailReason += QStringLiteral("\n[防过约束优化] 与同轴定位旋转副构成多支点闭环支承，自动按“一固一游”降阶为柱面副（可在下方下拉框随时改回旋转副）。");
                            break;
                        }
                    }
                }

                if (c.jointType == JointType::Revolute)
                    placedAxes.push_back({c.actionBodyId, c.baseBodyId, toEig(c.origin), toEig(c.axis)});
                unite(nA, nB);
            }
        }

        if (outSummary)
        {
            int newCnt = 0;
            for (const auto& c : outCandidates)
            {
                if (!c.alreadyExists)
                    ++newCnt;
            }
            QString prefix = (autoCreatedBodyCount > 0)
                                 ? QStringLiteral("已自动建体 %1 个；").arg(autoCreatedBodyCount)
                                 : QString();
            *outSummary = outCandidates.empty()
                              ? (prefix + QStringLiteral("当前容差内未检出几何配合运动副"))
                              : (prefix + QStringLiteral("识别 %1 处装配配合，待新建 %2 个运动副")
                                              .arg(outCandidates.size())
                                              .arg(newCnt));
        }
        return true;
    }

    int MotionAssemblyJointBuilder::createAssemblyJoints(ModelData::mModelData* model,
                                                         const std::vector<AssemblyJointCandidate>& candidates,
                                                         const AssemblyJointCreateParams& params,
                                                         std::vector<int>* outCreatedIds,
                                                         QString* outError)
    {
        if (outCreatedIds)
            outCreatedIds->clear();
        if (!model)
        {
            if (outError)
                *outError = QStringLiteral("当前没有活动模型，无法创建运动副。");
            return 0;
        }

        auto proxy = mxMotionModel(model);
        auto& jointMgr = proxy->getManager<mMotionJointManager>(Physical_MotionJoint);
        auto& rec = MotionModelStore::instance().ensure(model);
        syncRecordToDocument(model, rec);

        mxr::CCSMRendWidget* rendWidget = nullptr;
        if (auto* cvm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel())
        {
            if (cvm->getModelData() == model)
                rendWidget = cvm->getPreRenderWidget();
        }
        mxr::mSymbolController* symCtrl = rendWidget ? rendWidget->GetSymbolController() : nullptr;

        int createdCount = 0;
        for (const auto& cand : candidates)
        {
            if (!cand.checked || cand.alreadyExists)
                continue;
            if (cand.actionBodyId < 0 || cand.baseBodyId < 0 || cand.actionBodyId == cand.baseBodyId)
                continue;

            QVector3D axis = cand.axis;
            if (axis.lengthSquared() < 1e-12f)
                axis = QVector3D(0.0f, 0.0f, 1.0f);
            else
                axis.normalize();

            const int jid = jointMgr.createID();
            auto* joint = new mMotionJointBasic(jid, cand.jointType);
            const QString autoName = proxy->createNameByType(Physical_MotionJoint, joint->getTypeName());
            joint->setName(autoName, false);
            joint->setOrigin(cand.origin);
            joint->setAxis(axis);

            if ((params.prefillFrictionRadius && cand.detectedRadiusMm > 0.0) || params.enableJointFriction)
            {
                mMotionJointFrictionData fric = joint->getFrictionData();
                if (params.prefillFrictionRadius && cand.detectedRadiusMm > 0.0)
                    fric.effectiveRadius = cand.detectedRadiusMm;
                if (params.enableJointFriction && joint->supportsFriction())
                {
                    fric.enabled = true;
                    fric.staticCoefficient = std::max(0.0, params.staticFriction);
                    fric.kineticCoefficient = std::max(0.0, params.dynamicFriction);
                }
                joint->setFrictionData(fric);
            }

            proxy->addPhysicalField<mMotionJointBase>(joint);
            MechMainWindow::mMotionRefMap::set(
                Physical_MotionJoint, jid, Physical_MotionBody, MapRelation_MotionActionBody, cand.actionBodyId);
            MechMainWindow::mMotionRefMap::set(
                Physical_MotionJoint, jid, Physical_MotionBody, MapRelation_MotionBaseBody, cand.baseBodyId);

            QJsonObject extFields;
            extFields.insert(QStringLiteral("recognizedMatePattern"), cand.matePattern);
            if (cand.detectedRadiusMm > 0.0)
                extFields.insert(QStringLiteral("detectedRadiusMm"), cand.detectedRadiusMm);
            setRecordExtensionFields(model, rec, QStringLiteral("joints"), jid, extFields);

            if (symCtrl)
                MechMainWindow::mMotionJointSymbolHelper::ensureJointSymbolByData(symCtrl, joint, rendWidget);

            if (outCreatedIds)
                outCreatedIds->push_back(jid);
            ++createdCount;

            emit MotionWorkbenchSignals::instance()->createUpdateMotionJointSig(true, jid);
        }

        if (createdCount > 0)
        {
            syncRecordToDocument(model, rec);
            if (rendWidget)
            {
                MechMainWindow::mMotionJointSymbolHelper::syncVisibleMotionSymbolsToViewport(rendWidget);
                rendWidget->updatePaint();
            }
            MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(
                QStringLiteral("智能建立运动副完成：根据 CAD 装配几何配合关系新建 %1 个运动副。").arg(createdCount));
        }

        return createdCount;
    }

    int MotionAssemblyJointBuilder::undoCreatedJoints(ModelData::mModelData* model,
                                                      const std::vector<int>& createdJointIds)
    {
        if (!model || createdJointIds.empty())
            return 0;

        auto& rec = MotionModelStore::instance().ensure(model);
        mxr::CCSMRendWidget* rendWidget = nullptr;
        if (auto* cvm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel())
        {
            if (cvm->getModelData() == model)
                rendWidget = cvm->getPreRenderWidget();
        }
        mxr::mSymbolController* symCtrl = rendWidget ? rendWidget->GetSymbolController() : nullptr;

        int removed = 0;
        for (int jid : createdJointIds)
        {
            if (!rec.joints.getData(jid))
                continue;
            if (symCtrl)
                MechMainWindow::mMotionJointSymbolHelper::clearJointSymbol(symCtrl, jid);
            MechMainWindow::mMotionRefMap::set(
                Physical_MotionJoint, jid, Physical_MotionBody, MapRelation_MotionActionBody, -1);
            MechMainWindow::mMotionRefMap::set(
                Physical_MotionJoint, jid, Physical_MotionBody, MapRelation_MotionBaseBody, -1);
            rec.deleteMotionByID(Physical_MotionJoint, jid);
            ++removed;
        }

        if (removed > 0)
        {
            syncRecordToDocument(model, rec);
            emit MxFunctions::mGlobalSignals::getInstance()->updateModelTree();
            if (rendWidget)
            {
                MechMainWindow::mMotionJointSymbolHelper::syncVisibleMotionSymbolsToViewport(rendWidget);
                rendWidget->updatePaint();
            }
            MxFunctions::mGlobalSignals::getInstance()->outputMessageSig(
                QStringLiteral("已撤销上次智能生成的 %1 个运动副。").arg(removed));
        }
        return removed;
    }
} // namespace MxMotionExt
