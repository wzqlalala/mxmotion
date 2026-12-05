#pragma once
#pragma execution_character_set("utf-8")

#include "mViewportModelManager.h"
#include "mViewportModel.h"
#include "mModelData.h"
#include "mMeshData.h"
#include "mGeoEngineData.h"
#include "mGeoEngineServices.h"
#include "mxr/view/CCSMRendWidget.h"
#include <mGeoPartManager.h>

#include <Eigen/Dense>
#include <QVector>
#include <QVector3D>
#include <algorithm>
#include <cmath>
#include <vector>

namespace MechMainWindow
{
    struct WorldRevoluteFaceResult
    {
        bool valid = false;
        bool isRevoluteAxis = false; ///< Cylinder / Cone / Torus / Revolution 为 true，Sphere / Plane 为 false
        EventDispatcher::mGeoSurfaceType surfaceType = EventDispatcher::mGeoSurfaceType::Other;
        QVector3D origin;            ///< 世界坐标系下的轴心投影点 / 球心 / 面形心
        QVector3D axis;              ///< 世界坐标系下的单位回转轴向或平面法向
        double radius = 0.0;
    };

    namespace detail
    {
        inline bool isFiniteVec3(const QVector3D& v)
        {
            return std::isfinite(v.x()) && std::isfinite(v.y()) && std::isfinite(v.z());
        }

        inline void buildPlaneBasis(const Eigen::Vector3d& axisUnit, Eigen::Vector3d& u, Eigen::Vector3d& v)
        {
            const Eigen::Vector3d ref = (std::abs(axisUnit.z()) < 0.9)
                ? Eigen::Vector3d(0.0, 0.0, 1.0)
                : Eigen::Vector3d(1.0, 0.0, 0.0);
            u = axisUnit.cross(ref).normalized();
            v = axisUnit.cross(u).normalized();
        }

        inline double maxCylinderRadialResidual(
            const std::vector<Eigen::Vector3d>& pts,
            const Eigen::Vector3d& axisLoc,
            const Eigen::Vector3d& axisUnit,
            double radius)
        {
            if (pts.empty())
                return 1e30;
            double maxErr = 0.0;
            for (const auto& p : pts)
            {
                const Eigen::Vector3d d = p - axisLoc;
                const Eigen::Vector3d radial = d - axisUnit * d.dot(axisUnit);
                maxErr = std::max(maxErr, std::abs(radial.norm() - radius));
            }
            return maxErr;
        }

        // 在固定轴向 axisInit 下利用已知精确半径 R 解算 2D 圆心，再用 4-DOF Gauss-Newton 联合精化 (axis, center)
        inline bool fitKnownRadiusCylinderWorld(
            const std::vector<Eigen::Vector3d>& pts,
            const Eigen::Vector3d& seedAxis,
            double radius,
            Eigen::Vector3d& outAxisLoc,
            Eigen::Vector3d& outAxisUnit,
            double& outMaxErr)
        {
            if (pts.size() < 3 || radius <= 1e-9 || seedAxis.squaredNorm() <= 1e-18)
                return false;

            Eigen::Vector3d meanPt = Eigen::Vector3d::Zero();
            for (const auto& p : pts)
                meanPt += p;
            meanPt /= static_cast<double>(pts.size());

            Eigen::Vector3d a = seedAxis.normalized();
            Eigen::Vector3d u, v;
            buildPlaneBasis(a, u, v);

            // 1) 在垂直于 a 的 2D 平面中找相距最远的两点，按已知半径 R 求两个解析候选圆心（兼容任意小圆弧 1°~360°）
            std::vector<Eigen::Vector2d> q2d(pts.size());
            for (std::size_t i = 0; i < pts.size(); ++i)
            {
                const Eigen::Vector3d d = pts[i] - meanPt;
                q2d[i] = Eigen::Vector2d(d.dot(u), d.dot(v));
            }

            std::size_t ia = 0, ib = 1;
            double maxChord2 = -1.0;
            // 若点数较多做均匀抽样加速最远弦搜索，保证 O(1) 耗时
            const std::size_t stride = std::max<std::size_t>(1, pts.size() / 64);
            for (std::size_t i = 0; i < pts.size(); i += stride)
            {
                for (std::size_t j = i + 1; j < pts.size(); j += stride)
                {
                    const double c2 = (q2d[j] - q2d[i]).squaredNorm();
                    if (c2 > maxChord2)
                    {
                        maxChord2 = c2;
                        ia = i;
                        ib = j;
                    }
                }
            }
            if (maxChord2 <= 1e-14)
                return false;

            const Eigen::Vector2d chord = q2d[ib] - q2d[ia];
            const double dChord = std::sqrt(maxChord2);
            const Eigen::Vector2d mid = 0.5 * (q2d[ia] + q2d[ib]);
            const Eigen::Vector2d perp(-chord.y() / dChord, chord.x() / dChord);
            const double h = std::sqrt(std::max(0.0, radius * radius - 0.25 * maxChord2));

            const Eigen::Vector2d candC[2] = { mid + h * perp, mid - h * perp };
            auto eval2DCenterCost = [&](const Eigen::Vector2d& c) -> double {
                double s2 = 0.0;
                for (const auto& q : q2d)
                {
                    const double err = (q - c).norm() - radius;
                    s2 += err * err;
                }
                return s2;
            };
            Eigen::Vector2d c2 = (eval2DCenterCost(candC[0]) <= eval2DCenterCost(candC[1])) ? candC[0] : candC[1];

            // 先在固定轴向下做 4 步 2D 已知半径圆心精化
            for (int iter2 = 0; iter2 < 4; ++iter2)
            {
                Eigen::Matrix2d H2 = Eigen::Matrix2d::Identity() * 1e-12;
                Eigen::Vector2d g2 = Eigen::Vector2d::Zero();
                for (const auto& q : q2d)
                {
                    const Eigen::Vector2d diff = q - c2;
                    const double rho = diff.norm();
                    if (rho <= 1e-12)
                        continue;
                    const Eigen::Vector2d jRow = -diff / rho;
                    const double res = rho - radius;
                    H2 += jRow * jRow.transpose();
                    g2 += jRow * res;
                }
                c2 -= H2.ldlt().solve(g2);
            }

            // 2) 4-DOF Damped Gauss-Newton 联合优化轴向微倾角 (da, db) 与圆心 (cu, cv)
            double cu = c2.x();
            double cv = c2.y();
            double bestCost = 1e300;
            for (int iter = 0; iter < 12; ++iter)
            {
                buildPlaneBasis(a, u, v);
                double cost = 0.0;
                Eigen::Matrix4d H = Eigen::Matrix4d::Zero();
                Eigen::Vector4d g = Eigen::Vector4d::Zero();

                for (const auto& p : pts)
                {
                    const Eigen::Vector3d d = p - meanPt;
                    const double x = d.dot(u);
                    const double y = d.dot(v);
                    const double z = d.dot(a);
                    const double dx = x - cu;
                    const double dy = y - cv;
                    const double rho = std::hypot(dx, dy);
                    if (rho <= 1e-12)
                        continue;
                    const double res = rho - radius;
                    cost += res * res;

                    const double ux = dx / rho;
                    const double uy = dy / rho;
                    Eigen::Vector4d jRow(-ux * z, -uy * z, -ux, -uy);
                    H.noalias() += jRow * jRow.transpose();
                    g.noalias() += jRow * res;
                }

                if (cost < bestCost)
                    bestCost = cost;
                if (g.lpNorm<Eigen::Infinity>() < 1e-10)
                    break;

                H.diagonal().array() += 1e-9;
                const Eigen::Vector4d step = -H.ldlt().solve(g);
                if (!step.allFinite())
                    break;

                const Eigen::Vector3d aNext = (a + step(0) * u + step(1) * v).normalized();
                Eigen::Vector3d uNext, vNext;
                buildPlaneBasis(aNext, uNext, vNext);
                const Eigen::Vector3d centerWorldNext = meanPt + (cu + step(2)) * u + (cv + step(3)) * v;
                const double cuNext = (centerWorldNext - meanPt).dot(uNext);
                const double cvNext = (centerWorldNext - meanPt).dot(vNext);

                double nextCost = 0.0;
                for (const auto& p : pts)
                {
                    const Eigen::Vector3d d = p - meanPt;
                    const double rho = std::hypot(d.dot(uNext) - cuNext, d.dot(vNext) - cvNext);
                    const double err = rho - radius;
                    nextCost += err * err;
                }
                if (nextCost <= cost + 1e-12)
                {
                    a = aNext;
                    cu = cuNext;
                    cv = cvNext;
                    if (step.norm() < 1e-9)
                        break;
                }
                else
                {
                    break;
                }
            }

            buildPlaneBasis(a, u, v);
            outAxisUnit = a;
            outAxisLoc = meanPt + cu * u + cv * v;
            outMaxErr = maxCylinderRadialResidual(pts, outAxisLoc, outAxisUnit, radius);
            return std::isfinite(outMaxErr);
        }

        inline void collectWorldFaceGeometry(
            int faceId,
            GeoServer::mGeoEngineHandle& geo,
            GeoServer::mGeoCalcServiceView& calc,
            mxr::CCSMRendWidget* rendWidget,
            std::vector<Eigen::Vector3d>& outUniquePts,
            std::vector<Eigen::Vector3d>& outWeightedNormals,
            Eigen::Vector3d& outAreaCentroid,
            bool& outHasAreaCentroid)
        {
            outUniquePts.clear();
            outWeightedNormals.clear();
            outAreaCentroid = Eigen::Vector3d::Zero();
            outHasAreaCentroid = false;

            auto appendUniquePts = [&](const std::vector<Eigen::Vector3d>& rawPts) {
                for (const auto& p : rawPts)
                {
                    if (!p.allFinite())
                        continue;
                    bool dup = false;
                    // 小集合直接去重，大集合限制比较窗口以保持 O(N)
                    const std::size_t checkStart = outUniquePts.size() > 48 ? (outUniquePts.size() - 48) : 0;
                    for (std::size_t k = checkStart; k < outUniquePts.size(); ++k)
                    {
                        if ((outUniquePts[k] - p).squaredNorm() < 1e-12)
                        {
                            dup = true;
                            break;
                        }
                    }
                    if (!dup)
                        outUniquePts.push_back(p);
                }
            };

            // 1) 从视口 GN_Part 世界坐标离散网格提取该面的三角片顶点与面积加权法向
            if (rendWidget)
            {
                if (auto* partMgr = rendWidget->getModelData().getGeoPartMgr())
                {
                    for (int pid : partMgr->getPartList())
                    {
                        const auto gnPart = partMgr->getPartById(pid);
                        const auto& disc = gnPart.getGeoDiscreteData();
                        auto fIt = disc.facePoints.find(faceId);
                        if (fIt == disc.facePoints.end() || fIt->second.empty())
                            continue;

                        const auto& idxVec = fIt->second;
                        std::vector<Eigen::Vector3d> triVerts;
                        triVerts.reserve(idxVec.size());
                        for (int ptId : idxVec)
                        {
                            auto gIt = disc.globalPoints.find(ptId);
                            if (gIt != disc.globalPoints.end())
                                triVerts.emplace_back(gIt->second.x(), gIt->second.y(), gIt->second.z());
                        }
                        appendUniquePts(triVerts);

                        double areaSum = 0.0;
                        Eigen::Vector3d weightedC = Eigen::Vector3d::Zero();
                        for (std::size_t t = 0; t + 2 < idxVec.size(); t += 3)
                        {
                            auto g0 = disc.globalPoints.find(idxVec[t]);
                            auto g1 = disc.globalPoints.find(idxVec[t + 1]);
                            auto g2 = disc.globalPoints.find(idxVec[t + 2]);
                            if (g0 == disc.globalPoints.end() || g1 == disc.globalPoints.end() || g2 == disc.globalPoints.end())
                                continue;
                            const Eigen::Vector3d p0(g0->second.x(), g0->second.y(), g0->second.z());
                            const Eigen::Vector3d p1(g1->second.x(), g1->second.y(), g1->second.z());
                            const Eigen::Vector3d p2(g2->second.x(), g2->second.y(), g2->second.z());
                            const Eigen::Vector3d n2 = (p1 - p0).cross(p2 - p0);
                            const double nLen = n2.norm();
                            if (nLen > 1e-12)
                            {
                                outWeightedNormals.push_back(n2);
                                areaSum += 0.5 * nLen;
                                weightedC += (0.5 * nLen) * ((p0 + p1 + p2) / 3.0);
                            }
                        }
                        if (areaSum > 1e-12)
                        {
                            outAreaCentroid = weightedC / areaSum;
                            outHasAreaCentroid = true;
                        }
                        break;
                    }
                }
            }

            // 2) 若渲染缓存中无该面离散点（例如极小倒角锥面），走引擎世界坐标离散点查询兜底
            if (outUniquePts.empty())
            {
                try
                {
                    const QVector<QVector3D> coords = calc.getAllPointCoordinateByID(2, QVector<int>{ faceId });
                    std::vector<Eigen::Vector3d> raw;
                    raw.reserve(static_cast<std::size_t>(coords.size()));
                    for (const auto& c : coords)
                    {
                        if (isFiniteVec3(c))
                            raw.emplace_back(c.x(), c.y(), c.z());
                    }
                    appendUniquePts(raw);
                }
                catch (...)
                {
                }
            }

            if (outUniquePts.empty())
            {
                try
                {
                    const auto rel = calc.getShapeRelated(faceId, 2);
                    if (!rel.Vertices.empty())
                    {
                        std::vector<Eigen::Vector3d> vPts;
                        for (const auto& va : calc.CalculateVertexAttr(rel.Vertices))
                        {
                            if (isFiniteVec3(va.m_coor))
                                vPts.emplace_back(va.m_coor.x(), va.m_coor.y(), va.m_coor.z());
                        }
                        appendUniquePts(vPts);
                    }
                }
                catch (...)
                {
                }
            }
            Q_UNUSED(geo);
        }
    } // namespace detail

    /// 解析任意 CAD 面在全局世界坐标系下的回转轴心与轴向（自动处理带 TopLoc_Location 装配位姿变换的部件实例）
    inline WorldRevoluteFaceResult resolveWorldRevoluteFace(
        int faceId,
        GeoServer::mGeoEngineHandle& geo,
        GeoServer::mGeoCalcServiceView& calc,
        mxr::CCSMRendWidget* rendWidget = nullptr)
    {
        WorldRevoluteFaceResult res;
        if (faceId <= 0)
            return res;

        if (!rendWidget)
        {
            if (auto* cvm = MechPreData::mViewportModelManager::getInstance()->getCurrentViewportModel())
                rendWidget = cvm->getPreRenderWidget();
        }

        QVector3D faceCentroid(0.0f, 0.0f, 0.0f);
        QVector3D faceAttrDir(0.0f, 0.0f, 0.0f);
        double faceAttrRadius = 0.0;
        bool hasCentroid = false;
        try
        {
            const auto faceAttrs = calc.CalculateFaceAttr({ faceId });
            if (!faceAttrs.empty() && detail::isFiniteVec3(faceAttrs.front().m_coor))
            {
                faceCentroid = faceAttrs.front().m_coor;
                faceAttrDir = faceAttrs.front().m_dir;
                faceAttrRadius = faceAttrs.front().m_radius;
                hasCentroid = true;
            }
        }
        catch (...)
        {
        }

        std::vector<Eigen::Vector3d> worldPts;
        std::vector<Eigen::Vector3d> triNormals;
        Eigen::Vector3d meshAreaCentroid = Eigen::Vector3d::Zero();
        bool hasMeshCentroid = false;
        detail::collectWorldFaceGeometry(
            faceId, geo, calc, rendWidget, worldPts, triNormals, meshAreaCentroid, hasMeshCentroid);

        if (!hasCentroid && hasMeshCentroid)
        {
            faceCentroid = QVector3D(static_cast<float>(meshAreaCentroid.x()),
                                     static_cast<float>(meshAreaCentroid.y()),
                                     static_cast<float>(meshAreaCentroid.z()));
            hasCentroid = true;
        }
        else if (!hasCentroid && !worldPts.empty())
        {
            Eigen::Vector3d s = Eigen::Vector3d::Zero();
            for (const auto& p : worldPts)
                s += p;
            s /= static_cast<double>(worldPts.size());
            faceCentroid = QVector3D(static_cast<float>(s.x()), static_cast<float>(s.y()), static_cast<float>(s.z()));
            hasCentroid = true;
        }

        const Eigen::Vector3d cVec(faceCentroid.x(), faceCentroid.y(), faceCentroid.z());
        const EventDispatcher::mGeoObjectRef faceRef(GeoNeutralData::GN_ShapeType::Face, faceId);

        auto projectPointToAxis = [&](const Eigen::Vector3d& axisLoc, const Eigen::Vector3d& axisUnit) -> QVector3D {
            Eigen::Vector3d proj = axisLoc;
            if (hasCentroid)
                proj = axisLoc + axisUnit * (cVec - axisLoc).dot(axisUnit);
            return QVector3D(static_cast<float>(proj.x()),
                             static_cast<float>(proj.y()),
                             static_cast<float>(proj.z()));
        };

        try
        {
            res.surfaceType = geo.surfaceType(faceRef);

            // =========================================================================
            // 1. 圆柱面 (Cylinder)
            // =========================================================================
            if (res.surfaceType == EventDispatcher::mGeoSurfaceType::Cylinder)
            {
                const auto cyl = geo.cylinderParams(faceRef);
                const double R = (cyl.ok && cyl.radius > 1e-9) ? cyl.radius : faceAttrRadius;
                if (R > 1e-9)
                {
                    res.radius = R;
                    const double radialTol = std::max(0.03, R * 0.008);

                    // (a) 先检验 cylinderParams 是否已处于全局世界坐标系（无装配位姿偏移的常规部件直通）
                    if (cyl.ok)
                    {
                        Eigen::Vector3d a0(cyl.axisDirection.dx(), cyl.axisDirection.dy(), cyl.axisDirection.dz());
                        Eigen::Vector3d loc0(cyl.axisLocation.x(), cyl.axisLocation.y(), cyl.axisLocation.z());
                        if (a0.squaredNorm() > 1e-18 && loc0.allFinite())
                        {
                            a0.normalize();
                            const bool okByVerts = !worldPts.empty()
                                && detail::maxCylinderRadialResidual(worldPts, loc0, a0, R) <= radialTol;
                            const Eigen::Vector3d proj0 = loc0 + a0 * (cVec - loc0).dot(a0);
                            const bool okWhenNoVerts = worldPts.empty() && hasCentroid
                                && (proj0 - cVec).norm() <= R + radialTol;
                            if (okByVerts || okWhenNoVerts)
                            {
                                res.origin = projectPointToAxis(loc0, a0);
                                res.axis = QVector3D(static_cast<float>(a0.x()),
                                                     static_cast<float>(a0.y()),
                                                     static_cast<float>(a0.z()));
                                res.isRevoluteAxis = true;
                                res.valid = true;
                                return res;
                            }
                        }
                    }

                    // (b) 部件存在 TopLoc_Location 装配位姿变换：利用边界圆弧边 + 法向张量特征向量 + 已知半径 R 高斯牛顿解算精确世界轴线
                    Eigen::Vector3d bestLoc = Eigen::Vector3d::Zero();
                    Eigen::Vector3d bestAxis(0.0, 0.0, 1.0);
                    double bestErr = 1e30;

                    std::vector<Eigen::Vector3d> seedAxes;
                    // 候选种子 1：面的关联边界圆弧法向与直母线方向（CalculateEdgeAttr 为世界坐标）
                    try
                    {
                        const auto rel = calc.getShapeRelated(faceId, 2);
                        if (!rel.Edges.empty())
                        {
                            std::vector<Eigen::Vector3d> arcCenters;
                            for (const auto& ea : calc.CalculateEdgeAttr(rel.Edges))
                            {
                                const Eigen::Vector3d edir(ea.m_dir.x(), ea.m_dir.y(), ea.m_dir.z());
                                if (ea.m_curveType == GeoNeutralData::GeoCurveType::Circle
                                    || std::abs(ea.m_radius - R) <= std::max(0.1, R * 0.03))
                                {
                                    if (detail::isFiniteVec3(ea.m_center))
                                    {
                                        const Eigen::Vector3d ec(ea.m_center.x(), ea.m_center.y(), ea.m_center.z());
                                        arcCenters.push_back(ec);
                                        if (edir.squaredNorm() > 1e-12)
                                        {
                                            const Eigen::Vector3d eUnit = edir.normalized();
                                            seedAxes.push_back(eUnit);
                                            if (!worldPts.empty())
                                            {
                                                const double err = detail::maxCylinderRadialResidual(worldPts, ec, eUnit, R);
                                                if (err < bestErr)
                                                {
                                                    bestErr = err;
                                                    bestLoc = ec;
                                                    bestAxis = eUnit;
                                                }
                                            }
                                            else if (hasCentroid && (ec + eUnit * (cVec - ec).dot(eUnit) - cVec).norm() <= R + radialTol)
                                            {
                                                bestErr = 0.0;
                                                bestLoc = ec;
                                                bestAxis = eUnit;
                                            }
                                        }
                                    }
                                }
                                else if (ea.m_curveType == GeoNeutralData::GeoCurveType::Line && edir.squaredNorm() > 1e-12)
                                {
                                    seedAxes.push_back(edir.normalized());
                                }
                            }
                            if (arcCenters.size() >= 2)
                            {
                                for (std::size_t i = 1; i < arcCenters.size(); ++i)
                                {
                                    const Eigen::Vector3d dc = arcCenters[i] - arcCenters[0];
                                    if (dc.squaredNorm() > 1e-6)
                                    {
                                        const Eigen::Vector3d cAxis = dc.normalized();
                                        seedAxes.push_back(cAxis);
                                        if (!worldPts.empty())
                                        {
                                            const double err = detail::maxCylinderRadialResidual(worldPts, arcCenters[0], cAxis, R);
                                            if (err < bestErr)
                                            {
                                                bestErr = err;
                                                bestLoc = arcCenters[0];
                                                bestAxis = cAxis;
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                    catch (...)
                    {
                    }

                    // 候选种子 2：三角片法向协方差矩阵最小特征值对应的特征向量（圆柱面所有法向严格正交于圆柱轴线）
                    if (!triNormals.empty())
                    {
                        Eigen::Matrix3d Ncov = Eigen::Matrix3d::Zero();
                        for (const auto& n : triNormals)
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
                            seedAxes.push_back(eigN.eigenvectors().col(0));
                            seedAxes.push_back(eigN.eigenvectors().col(1));
                            seedAxes.push_back(eigN.eigenvectors().col(2));
                        }
                    }

                    // 候选种子 3：世界离散点协方差主轴
                    if (worldPts.size() >= 3)
                    {
                        Eigen::Vector3d meanP = Eigen::Vector3d::Zero();
                        for (const auto& p : worldPts)
                            meanP += p;
                        meanP /= static_cast<double>(worldPts.size());
                        Eigen::Matrix3d Pcov = Eigen::Matrix3d::Zero();
                        for (const auto& p : worldPts)
                        {
                            const Eigen::Vector3d dp = p - meanP;
                            Pcov.noalias() += dp * dp.transpose();
                        }
                        Eigen::SelfAdjointEigenSolver<Eigen::Matrix3d> eigP(Pcov);
                        if (eigP.info() == Eigen::Success)
                        {
                            seedAxes.push_back(eigP.eigenvectors().col(2));
                            seedAxes.push_back(eigP.eigenvectors().col(0));
                            seedAxes.push_back(eigP.eigenvectors().col(1));
                        }
                    }

                    if (!worldPts.empty() && bestErr > 1e-4)
                    {
                        for (const auto& seed : seedAxes)
                        {
                            if (seed.squaredNorm() <= 1e-12)
                                continue;
                            Eigen::Vector3d fitLoc, fitAxis;
                            double fitErr = 1e30;
                            if (detail::fitKnownRadiusCylinderWorld(worldPts, seed, R, fitLoc, fitAxis, fitErr))
                            {
                                if (fitErr < bestErr)
                                {
                                    bestErr = fitErr;
                                    bestLoc = fitLoc;
                                    bestAxis = fitAxis;
                                    if (bestErr < 1e-5)
                                        break;
                                }
                            }
                        }
                    }

                    if (bestErr <= std::max(0.15, R * 0.03))
                    {
                        res.origin = projectPointToAxis(bestLoc, bestAxis);
                        res.axis = QVector3D(static_cast<float>(bestAxis.x()),
                                             static_cast<float>(bestAxis.y()),
                                             static_cast<float>(bestAxis.z()));
                        res.isRevoluteAxis = true;
                        res.valid = true;
                        return res;
                    }
                }
            }
            // =========================================================================
            // 2. 圆锥面 (Cone)
            // =========================================================================
            else if (res.surfaceType == EventDispatcher::mGeoSurfaceType::Cone)
            {
                const auto cone = geo.coneParams(faceRef);
                if (cone.ok)
                {
                    Eigen::Vector3d a0(cone.axisDirection.dx(), cone.axisDirection.dy(), cone.axisDirection.dz());
                    Eigen::Vector3d loc0(cone.axisLocation.x(), cone.axisLocation.y(), cone.axisLocation.z());
                    Eigen::Vector3d apex0(cone.apex.x(), cone.apex.y(), cone.apex.z());
                    const double cosAlpha = std::cos(cone.semiAngle);
                    res.radius = cone.refRadius > 0.0 ? cone.refRadius : faceAttrRadius;

                    bool coneWorldOk = false;
                    if (a0.squaredNorm() > 1e-18 && loc0.allFinite())
                    {
                        a0.normalize();
                        const Eigen::Vector3d proj0 = loc0 + a0 * (cVec - loc0).dot(a0);
                        const double maxRAllow = std::max({ 5.0, cone.refRadius * 2.5, faceAttrRadius * 2.5 });
                        if ((proj0 - cVec).norm() <= maxRAllow)
                        {
                            coneWorldOk = true;
                            if (!worldPts.empty() && apex0.allFinite())
                            {
                                for (const auto& p : worldPts)
                                {
                                    const Eigen::Vector3d dp = p - apex0;
                                    const double len = dp.norm();
                                    if (len > 1e-6)
                                    {
                                        const double err = std::abs(std::abs(dp.dot(a0)) - len * cosAlpha);
                                        if (err > std::max(0.05, len * 0.02))
                                        {
                                            coneWorldOk = false;
                                            break;
                                        }
                                    }
                                }
                            }
                        }
                    }

                    if (coneWorldOk)
                    {
                        res.origin = projectPointToAxis(loc0, a0);
                        res.axis = QVector3D(static_cast<float>(a0.x()),
                                             static_cast<float>(a0.y()),
                                             static_cast<float>(a0.z()));
                        res.isRevoluteAxis = true;
                        res.valid = true;
                        return res;
                    }

                    // 带 TopLoc_Location 的圆锥面：通过世界坐标圆弧边界边恢复精确锥轴
                    try
                    {
                        const auto rel = calc.getShapeRelated(faceId, 2);
                        std::vector<Eigen::Vector3d> arcCenters;
                        Eigen::Vector3d arcNormal = Eigen::Vector3d::Zero();
                        for (const auto& ea : calc.CalculateEdgeAttr(rel.Edges))
                        {
                            if ((ea.m_curveType == GeoNeutralData::GeoCurveType::Circle || ea.m_radius > 1e-6)
                                && detail::isFiniteVec3(ea.m_center))
                            {
                                arcCenters.emplace_back(ea.m_center.x(), ea.m_center.y(), ea.m_center.z());
                                if (arcNormal.squaredNorm() <= 1e-12 && ea.m_dir.lengthSquared() > 1e-12f)
                                    arcNormal = Eigen::Vector3d(ea.m_dir.x(), ea.m_dir.y(), ea.m_dir.z()).normalized();
                            }
                        }
                        if (arcCenters.size() >= 2 && (arcCenters.back() - arcCenters.front()).squaredNorm() > 1e-8)
                        {
                            const Eigen::Vector3d cAxis = (arcCenters.back() - arcCenters.front()).normalized();
                            res.origin = projectPointToAxis(arcCenters.front(), cAxis);
                            res.axis = QVector3D(static_cast<float>(cAxis.x()),
                                                 static_cast<float>(cAxis.y()),
                                                 static_cast<float>(cAxis.z()));
                            res.isRevoluteAxis = true;
                            res.valid = true;
                            return res;
                        }
                        if (!arcCenters.empty() && arcNormal.squaredNorm() > 1e-12)
                        {
                            res.origin = projectPointToAxis(arcCenters.front(), arcNormal);
                            res.axis = QVector3D(static_cast<float>(arcNormal.x()),
                                                 static_cast<float>(arcNormal.y()),
                                                 static_cast<float>(arcNormal.z()));
                            res.isRevoluteAxis = true;
                            res.valid = true;
                            return res;
                        }
                    }
                    catch (...)
                    {
                    }
                }
            }
            // =========================================================================
            // 3. 球面 (Sphere)
            // =========================================================================
            else if (res.surfaceType == EventDispatcher::mGeoSurfaceType::Sphere)
            {
                const auto sph = geo.sphereParams(faceRef);
                if (sph.ok && sph.radius > 1e-9)
                {
                    const double R = sph.radius;
                    res.radius = R;
                    const Eigen::Vector3d c0(sph.center.x(), sph.center.y(), sph.center.z());
                    bool sphWorldOk = c0.allFinite() && (!hasCentroid || (c0 - cVec).norm() <= R * 1.05 + 0.1);
                    if (sphWorldOk && !worldPts.empty())
                    {
                        for (const auto& p : worldPts)
                        {
                            if (std::abs((p - c0).norm() - R) > std::max(0.05, R * 0.01))
                            {
                                sphWorldOk = false;
                                break;
                            }
                        }
                    }
                    if (sphWorldOk)
                    {
                        res.origin = QVector3D(static_cast<float>(c0.x()),
                                               static_cast<float>(c0.y()),
                                               static_cast<float>(c0.z()));
                        res.axis = faceAttrDir.lengthSquared() > 1e-12f
                            ? faceAttrDir.normalized()
                            : QVector3D(0.0f, 0.0f, 1.0f);
                        res.valid = true;
                        return res;
                    }

                    // 带 TopLoc_Location 的球面：由世界离散点与已知半径 R 高斯牛顿拟合球心
                    if (worldPts.size() >= 4)
                    {
                        Eigen::Vector3d nSeed(faceAttrDir.x(), faceAttrDir.y(), faceAttrDir.z());
                        if (nSeed.squaredNorm() > 1e-12)
                            nSeed.normalize();
                        else
                            nSeed = Eigen::Vector3d(0.0, 0.0, 1.0);

                        const Eigen::Vector3d seeds[2] = { cVec - R * nSeed, cVec + R * nSeed };
                        Eigen::Vector3d bestC = cVec;
                        double bestMaxErr = 1e30;
                        for (const auto& s0 : seeds)
                        {
                            Eigen::Vector3d c = s0;
                            for (int it = 0; it < 10; ++it)
                            {
                                Eigen::Matrix3d H = Eigen::Matrix3d::Identity() * 1e-9;
                                Eigen::Vector3d g = Eigen::Vector3d::Zero();
                                for (const auto& p : worldPts)
                                {
                                    const Eigen::Vector3d dp = p - c;
                                    const double rho = dp.norm();
                                    if (rho <= 1e-12)
                                        continue;
                                    const Eigen::Vector3d jRow = -dp / rho;
                                    H.noalias() += jRow * jRow.transpose();
                                    g.noalias() += jRow * (rho - R);
                                }
                                const Eigen::Vector3d step = -H.ldlt().solve(g);
                                c += step;
                                if (step.norm() < 1e-9)
                                    break;
                            }
                            double maxE = 0.0;
                            for (const auto& p : worldPts)
                                maxE = std::max(maxE, std::abs((p - c).norm() - R));
                            if (maxE < bestMaxErr)
                            {
                                bestMaxErr = maxE;
                                bestC = c;
                            }
                        }
                        if (bestMaxErr <= std::max(0.1, R * 0.02))
                        {
                            res.origin = QVector3D(static_cast<float>(bestC.x()),
                                                   static_cast<float>(bestC.y()),
                                                   static_cast<float>(bestC.z()));
                            res.axis = faceAttrDir.lengthSquared() > 1e-12f
                                ? faceAttrDir.normalized()
                                : QVector3D(0.0f, 0.0f, 1.0f);
                            res.valid = true;
                            return res;
                        }
                    }
                }
            }
            // =========================================================================
            // 3.5 圆环面 (Torus) 与回转面 (Revolution)
            // =========================================================================
            else if (res.surfaceType == EventDispatcher::mGeoSurfaceType::Torus
                     || res.surfaceType == EventDispatcher::mGeoSurfaceType::Revolution)
            {
                Eigen::Vector3d a0 = Eigen::Vector3d::Zero();
                Eigen::Vector3d loc0 = Eigen::Vector3d::Zero();
                bool hasRaw = false;
                double majorR = 0.0, minorR = 0.0;
                if (res.surfaceType == EventDispatcher::mGeoSurfaceType::Torus)
                {
                    const auto tor = geo.torusParams(faceRef);
                    if (tor.ok)
                    {
                        a0 = Eigen::Vector3d(tor.axisDirection.dx(), tor.axisDirection.dy(), tor.axisDirection.dz());
                        loc0 = Eigen::Vector3d(tor.axisLocation.x(), tor.axisLocation.y(), tor.axisLocation.z());
                        majorR = tor.majorRadius;
                        minorR = tor.minorRadius;
                        res.radius = majorR > 0.0 ? majorR : minorR;
                        hasRaw = a0.squaredNorm() > 1e-18 && loc0.allFinite();
                    }
                }
                else
                {
                    const auto revp = geo.revolutionParams(faceRef);
                    if (revp.ok)
                    {
                        a0 = Eigen::Vector3d(revp.axisDirection.dx(), revp.axisDirection.dy(), revp.axisDirection.dz());
                        loc0 = Eigen::Vector3d(revp.axisLocation.x(), revp.axisLocation.y(), revp.axisLocation.z());
                        res.radius = faceAttrRadius;
                        hasRaw = a0.squaredNorm() > 1e-18 && loc0.allFinite();
                    }
                }

                if (hasRaw)
                {
                    a0.normalize();
                    bool rawWorldOk = false;
                    if (res.surfaceType == EventDispatcher::mGeoSurfaceType::Torus && majorR > 1e-9 && !worldPts.empty())
                    {
                        rawWorldOk = true;
                        const double torTol = std::max(0.05, minorR * 0.03);
                        for (const auto& p : worldPts)
                        {
                            const Eigen::Vector3d dp = p - loc0;
                            const double z = dp.dot(a0);
                            const double rho = (dp - z * a0).norm();
                            if (std::abs(std::hypot(rho - majorR, z) - minorR) > torTol)
                            {
                                rawWorldOk = false;
                                break;
                            }
                        }
                    }
                    if (rawWorldOk)
                    {
                        res.origin = projectPointToAxis(loc0, a0);
                        res.axis = QVector3D(static_cast<float>(a0.x()),
                                             static_cast<float>(a0.y()),
                                             static_cast<float>(a0.z()));
                        res.isRevoluteAxis = true;
                        res.valid = true;
                        return res;
                    }
                }

                // 由世界坐标圆弧边界边恢复圆环面 / 回转面的同轴线
                try
                {
                    const auto rel = calc.getShapeRelated(faceId, 2);
                    struct CircleEdgeInfo { Eigen::Vector3d c; Eigen::Vector3d n; double r; };
                    std::vector<CircleEdgeInfo> circles;
                    for (const auto& ea : calc.CalculateEdgeAttr(rel.Edges))
                    {
                        if ((ea.m_curveType == GeoNeutralData::GeoCurveType::Circle || ea.m_radius > 1e-6)
                            && detail::isFiniteVec3(ea.m_center) && ea.m_dir.lengthSquared() > 1e-12f)
                        {
                            circles.push_back({
                                Eigen::Vector3d(ea.m_center.x(), ea.m_center.y(), ea.m_center.z()),
                                Eigen::Vector3d(ea.m_dir.x(), ea.m_dir.y(), ea.m_dir.z()).normalized(),
                                ea.m_radius
                            });
                        }
                    }
                    // 优先取两条同轴平行圆弧边连心轴
                    for (std::size_t i = 0; i < circles.size(); ++i)
                    {
                        for (std::size_t j = i + 1; j < circles.size(); ++j)
                        {
                            if (std::abs(circles[i].n.dot(circles[j].n)) > 0.999)
                            {
                                const Eigen::Vector3d dc = circles[j].c - circles[i].c;
                                const Eigen::Vector3d ax = dc.squaredNorm() > 1e-6 ? dc.normalized() : circles[i].n;
                                if ((dc - ax * dc.dot(ax)).norm() <= 0.1)
                                {
                                    res.origin = projectPointToAxis(circles[i].c, ax);
                                    res.axis = QVector3D(static_cast<float>(ax.x()),
                                                         static_cast<float>(ax.y()),
                                                         static_cast<float>(ax.z()));
                                    res.isRevoluteAxis = true;
                                    res.valid = true;
                                    return res;
                                }
                            }
                        }
                    }
                    // 单条平行圆弧边（排除圆环截面经线小圆 r == minorR）
                    for (const auto& ce : circles)
                    {
                        if (res.surfaceType == EventDispatcher::mGeoSurfaceType::Torus
                            && minorR > 1e-6 && std::abs(majorR - minorR) > 1e-3
                            && std::abs(ce.r - minorR) <= std::max(0.05, minorR * 0.03))
                        {
                            continue;
                        }
                        res.origin = projectPointToAxis(ce.c, ce.n);
                        res.axis = QVector3D(static_cast<float>(ce.n.x()),
                                             static_cast<float>(ce.n.y()),
                                             static_cast<float>(ce.n.z()));
                        res.isRevoluteAxis = true;
                        res.valid = true;
                        return res;
                    }
                }
                catch (...)
                {
                }
            }
            // =========================================================================
            // 4. 平面 (Plane) —— 使用世界坐标法向与形心
            // =========================================================================
            else if (res.surfaceType == EventDispatcher::mGeoSurfaceType::Plane)
            {
                QVector3D nrm = faceAttrDir;
                if (nrm.lengthSquared() <= 1e-12f && !triNormals.empty())
                {
                    Eigen::Vector3d ns = Eigen::Vector3d::Zero();
                    for (const auto& tn : triNormals)
                        ns += tn;
                    if (ns.squaredNorm() > 1e-18)
                    {
                        ns.normalize();
                        nrm = QVector3D(static_cast<float>(ns.x()), static_cast<float>(ns.y()), static_cast<float>(ns.z()));
                    }
                }
                if (nrm.lengthSquared() <= 1e-12f)
                {
                    const auto pln = geo.planeParams(faceRef);
                    if (pln.ok)
                        nrm = QVector3D(static_cast<float>(pln.normal.dx()),
                                        static_cast<float>(pln.normal.dy()),
                                        static_cast<float>(pln.normal.dz()));
                }
                if (nrm.lengthSquared() > 1e-12f)
                    nrm.normalize();
                else
                    nrm = QVector3D(0.0f, 0.0f, 1.0f);
                if (hasCentroid)
                {
                    res.origin = faceCentroid;
                    res.axis = nrm;
                    res.valid = true;
                    return res;
                }
            }
        }
        catch (...)
        {
        }

        if (hasCentroid)
        {
            res.origin = faceCentroid;
            res.axis = faceAttrDir.lengthSquared() > 1e-12f ? faceAttrDir.normalized() : QVector3D(0.0f, 0.0f, 1.0f);
            res.valid = true;
        }
        return res;
    }
} // namespace MechMainWindow
