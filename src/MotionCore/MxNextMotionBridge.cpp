#include "MotionCore/MxNativeParameterBinding.h"
#include "MotionCore/MxNextMotionBridge.h"
#include "MotionCore/MxMeasurementSurface.h"
#include "MotionCore/MxMotionCadLinks.h"
#include "Engine/NativeFlexInterfaces.h"
#include "Engine/NativeCableTargets.h"
#include "Engine/NativeCableEdge.h"
#include "Engine/NativeCableRoutingSnapshot.h"
#include "Engine/NativeDriveRestraints.h"
#include "FemMesh.h"
#include "motion/core/Matrix.h"
#include "motion/utils/Parsermnf.h"

#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRep_Tool.hxx>
#include <GCPnts_AbscissaPoint.hxx>
#include <GCPnts_UniformAbscissa.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <gp_Pnt.hxx>
#include <gp_Vec.hxx>

#include <QFileInfo>
#include <QQuaternion>
#include <QSet>
#include <QStringList>

#include <Eigen/Dense>
#include <Eigen/Eigenvalues>
#include <Eigen/Geometry>

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>

namespace MxMotionCore
{
    namespace
    {
        QJsonObject makeVec3Obj(double x, double y, double z)
        {
            return QJsonObject{{QStringLiteral("x"), x}, {QStringLiteral("y"), y}, {QStringLiteral("z"), z}};
        }

        MotionOcc::Vector3d readVec3(const QJsonValue& val, MotionOcc::Vector3d fallback = {0.0, 0.0, 0.0})
        {
            if (val.isArray())
            {
                const QJsonArray a = val.toArray();
                if (a.size() >= 3)
                    return {a[0].toDouble(fallback[0]), a[1].toDouble(fallback[1]), a[2].toDouble(fallback[2])};
            }
            else if (val.isObject())
            {
                const QJsonObject o = val.toObject();
                return {o.value(QStringLiteral("x")).toDouble(fallback[0]),
                        o.value(QStringLiteral("y")).toDouble(fallback[1]),
                        o.value(QStringLiteral("z")).toDouble(fallback[2])};
            }
            return fallback;
        }

        bool isValidInertiaTensor(double ixx, double iyy, double izz,
                                  double ixy, double ixz, double iyz,
                                  double triRelTol = 1.0e-8)
        {
            if (!std::isfinite(ixx) || !std::isfinite(iyy) || !std::isfinite(izz) ||
                !std::isfinite(ixy) || !std::isfinite(ixz) || !std::isfinite(iyz))
            {
                return false;
            }
            Eigen::Matrix3d tensor;
            tensor << ixx, ixy, ixz,
                      ixy, iyy, iyz,
                      ixz, iyz, izz;
            Eigen::SelfAdjointEigenSolver<Eigen::Matrix3d> eig(tensor, Eigen::EigenvaluesOnly);
            if (eig.info() != Eigen::Success)
                return false;
            const auto& moments = eig.eigenvalues();
            const double scale = std::max(1.0e-12, std::abs(moments[2]));
            return moments[0] > 1.0e-12 * scale && moments[2] <= moments[0] + moments[1] + triRelTol * scale;
        }

        bool isPositiveDefiniteInertia(const std::array<double, 6>& a)
        {
            return isValidInertiaTensor(a[0], a[1], a[2], a[3], a[4], a[5], 1.0e-6);
        }

        QString detectDocumentAutoInertiaConvention(const MotionOcc::NativeMotionDocument& doc)
        {
            const QString decl = doc.root.value(QStringLiteral("generatorNotes")).toObject()
                                     .value(QStringLiteral("coordinateAndInertiaConvention")).toObject()
                                     .value(QStringLiteral("inertia")).toString();
            QString compact;
            for (QChar c : decl)
            {
                if (!c.isSpace())
                    compact += c;
            }
            if (compact.contains(QStringLiteral("[Ixx,Iyy,Izz,-CAD_tensor_xy,-CAD_tensor_xz,-CAD_tensor_yz]"))
                || compact.contains(QStringLiteral("正定义惯性积")))
            {
                return QStringLiteral("products");
            }

            int productsOnly = 0;
            int tensorOnly = 0;
            for (const auto& entry : doc.collection(QStringLiteral("bodies")))
            {
                const auto b = entry.toObject();
                if (b.value(QStringLiteral("isFixed")).toBool(false))
                    continue;
                const QString rawConvVal = b.value(QStringLiteral("inertiaConvention")).toString(QStringLiteral("auto")).trimmed();
                if (!rawConvVal.isEmpty() && rawConvVal != QLatin1String("auto"))
                    continue;
                const auto arr = b.value(QStringLiteral("inertia")).toArray();
                if (arr.size() != 6)
                    continue;
                const double ixx = arr[0].toDouble(NAN), iyy = arr[1].toDouble(NAN), izz = arr[2].toDouble(NAN);
                const double ixy = arr[3].toDouble(NAN), ixz = arr[4].toDouble(NAN), iyz = arr[5].toDouble(NAN);
                if (!(ixx > 0.0 && iyy > 0.0 && izz > 0.0))
                    continue;
                if (std::abs(ixy) + std::abs(ixz) + std::abs(iyz) <= 0.0)
                    continue;
                const bool okTensor   = isValidInertiaTensor(ixx, iyy, izz,  ixy,  ixz,  iyz, 1.0e-8);
                const bool okProducts = isValidInertiaTensor(ixx, iyy, izz, -ixy, -ixz, -iyz, 1.0e-8);
                if (okProducts && !okTensor)
                    ++productsOnly;
                else if (okTensor && !okProducts)
                    ++tensorOnly;
            }
            if (productsOnly > 0 && tensorOnly == 0)
                return QStringLiteral("products");
            return QStringLiteral("tensor");
        }

        bool tryReadMnfBodyProperties(const MotionOcc::NativeMotionDocument& doc,
                                      int bodyId,
                                      MotionOcc::BodyProperties& outProps)
        {
            for (const auto& entry : doc.collection(QStringLiteral("importedMnfBodies")))
            {
                const auto def = entry.toObject();
                if (!def.value(QStringLiteral("enabled")).toBool(true) ||
                    def.value(QStringLiteral("targetBodyId")).toInt(-1) != bodyId)
                {
                    continue;
                }
                const QString mnfFile = def.value(QStringLiteral("mnfFile")).toString().trimmed();
                if (mnfFile.isEmpty())
                    continue;
                const QString mnfPath = doc.assetPath(mnfFile);
                if (!QFileInfo::exists(mnfPath))
                    continue;
                try
                {
                    motion::utils::MnfParseOptions opts;
                    opts.include_quadratic_invariants = false;
                    const auto data = motion::utils::MotionParserMnf().Parse(mnfPath.toUtf8().toStdString(), opts);
                    const double massScale = data.units.si_mass;
                    const double lenScaleM = data.units.si_length;
                    const double lenScaleMm = 1000.0 * lenScaleM;
                    const double mass = data.matrices.at("INVAR1").data(0, 0) * massScale;
                    if (!(mass > 0.0) || !std::isfinite(mass))
                        return false;
                    const Eigen::Vector3d centerLocalMm =
                        (data.matrices.at("INVAR2").data.transpose() * (massScale * lenScaleMm)) / mass;
                    const Eigen::Vector3d centerLocalM = centerLocalMm * 1.0e-3;
                    const Eigen::Matrix3d invar7KgM2 =
                        data.matrices.at("INVAR7").data * (massScale * lenScaleM * lenScaleM);
                    Eigen::Matrix3d icLocal =
                        invar7KgM2 - mass * (centerLocalM.squaredNorm() * Eigen::Matrix3d::Identity() - centerLocalM * centerLocalM.transpose());
                    icLocal = 0.5 * (icLocal + icLocal.transpose());

                    constexpr double d2r = 3.14159265358979323846 / 180.0;
                    const auto tr = readVec3(def.value(QStringLiteral("referenceTranslationMm")));
                    const auto eu = readVec3(def.value(QStringLiteral("referenceEuler321Deg")));
                    const Eigen::Matrix3d R =
                        (Eigen::AngleAxisd(eu[2] * d2r, Eigen::Vector3d::UnitZ()) *
                         Eigen::AngleAxisd(eu[1] * d2r, Eigen::Vector3d::UnitY()) *
                         Eigen::AngleAxisd(eu[0] * d2r, Eigen::Vector3d::UnitX())).toRotationMatrix();
                    const Eigen::Matrix3d icWorld = R * icLocal * R.transpose();
                    const Eigen::Vector3d cWorld = Eigen::Vector3d(tr[0], tr[1], tr[2]) + R * centerLocalMm;

                    outProps.massKg = mass;
                    outProps.centerMm = {cWorld.x(), cWorld.y(), cWorld.z()};
                    outProps.inertiaKgM2 = {
                        icWorld(0, 0), icWorld(1, 1), icWorld(2, 2),
                        icWorld(0, 1), icWorld(0, 2), icWorld(1, 2)
                    };
                    return true;
                }
                catch (...)
                {
                    return false;
                }
            }
            return false;
        }

        // 计算一组装配叶子节点的联合精确质量、质心 (mm) 与相对合质心的惯量张量 (kg·mm²)
        bool computeCombinedPartsMassInertia(
            const MxGeo::MxAssemblyDocument& assembly,
            const QVector<int>& partNodeIds,
            double overrideDensityKgMm3,
            double& outMassKg,
            MotionOcc::Vector3d& outComMm,
            std::array<double, 6>& outInertiaKgMm2)
        {
            struct LeafProp
            {
                double mass = 0.0;
                Eigen::Vector3d com = Eigen::Vector3d::Zero();
                Eigen::Matrix3d tensorAtCom = Eigen::Matrix3d::Zero();
            };

            std::vector<LeafProp> leaves;
            double totalMass = 0.0;
            Eigen::Vector3d weightedCom = Eigen::Vector3d::Zero();

            for (int rawId : partNodeIds)
            {
                if (rawId <= 0)
                    continue;
                const uint32_t nid = static_cast<uint32_t>(rawId);
                const MxGeo::AssemblyNode* nd = assembly.node(nid);
                if (!nd)
                    continue;

                const MxGeo::MassProperties mp = assembly.computeSubtreeRigidMassProperties(nid, 0.0f);
                if (mp.volumeMm3 <= 1.0e-9 || mp.massKg <= 1.0e-15)
                    continue;

                const double scale = (overrideDensityKgMm3 > 0.0 && nd->densityKgPerMm3 > 0.0)
                    ? (overrideDensityKgMm3 / nd->densityKgPerMm3)
                    : 1.0;

                LeafProp lp;
                lp.mass = mp.massKg * scale;
                lp.com = Eigen::Vector3d(mp.centroidMm.x(), mp.centroidMm.y(), mp.centroidMm.z());
                lp.tensorAtCom << mp.inertiaAtCentroid[0], mp.inertiaAtCentroid[1], mp.inertiaAtCentroid[2],
                                  mp.inertiaAtCentroid[3], mp.inertiaAtCentroid[4], mp.inertiaAtCentroid[5],
                                  mp.inertiaAtCentroid[6], mp.inertiaAtCentroid[7], mp.inertiaAtCentroid[8];
                lp.tensorAtCom *= scale;

                totalMass += lp.mass;
                weightedCom += lp.mass * lp.com;
                leaves.push_back(lp);
            }

            if (totalMass <= 1.0e-12 || leaves.empty())
                return false;

            const Eigen::Vector3d com = weightedCom / totalMass;
            Eigen::Matrix3d totalI = Eigen::Matrix3d::Zero();
            for (const auto& lp : leaves)
            {
                const Eigen::Vector3d d = lp.com - com;
                const double d2 = d.squaredNorm();
                totalI += lp.tensorAtCom + lp.mass * (d2 * Eigen::Matrix3d::Identity() - d * d.transpose());
            }

            outMassKg = totalMass;
            outComMm = {com.x(), com.y(), com.z()};
            outInertiaKgMm2 = {
                totalI(0, 0), totalI(1, 1), totalI(2, 2),
                totalI(0, 1), totalI(0, 2), totalI(1, 2)
            };
            return true;
        }
    } // anonymous helper bridge

    bool MxNextMotionBridge::evaluateAssignedPartsMassInertia(
        const MxGeo::MxAssemblyDocument& assembly,
        const QVector<int>& partNodeIds,
        double overrideDensityKgMm3,
        double& outMassKg,
        MotionOcc::Vector3d& outComMm,
        std::array<double, 6>& outInertiaKgMm2)
    {
        return computeCombinedPartsMassInertia(
            assembly, partNodeIds, overrideDensityKgMm3, outMassKg, outComMm, outInertiaKgMm2);
    }

    namespace
    {

        struct ContactFacetOptions
        {
            bool isContactMesh = false;
            bool isConvex = false;
            bool isStatic = false;
            double distanceToleranceMm = 0.0;
            double angleToleranceDeg = 0.0;
        };

        bool decimateMeshBuffers(std::vector<double>& nodes,
                                 std::vector<int>& triangles,
                                 const ContactFacetOptions& opts,
                                 std::size_t autoTriggerTris,
                                 std::size_t autoTargetTris,
                                 double& outUsedCell)
        {
            const std::size_t origVerts = nodes.size() / 3;
            const std::size_t origTris  = triangles.size() / 3;
            const bool hasExplicitTol = (opts.distanceToleranceMm > 1.0e-4);
            if (!hasExplicitTol && origTris <= autoTriggerTris)
                return false;
            if (hasExplicitTol && origTris <= 400)
                return false;

            Eigen::Vector3d bMin(1e300, 1e300, 1e300), bMax(-1e300, -1e300, -1e300);
            for (std::size_t i = 0; i < origVerts; ++i)
            {
                const Eigen::Vector3d p(nodes[3 * i], nodes[3 * i + 1], nodes[3 * i + 2]);
                bMin = bMin.cwiseMin(p);
                bMax = bMax.cwiseMax(p);
            }
            const double diag = (bMax - bMin).norm();
            if (!std::isfinite(diag) || diag <= 1.0e-3)
                return false;

            std::vector<double> vertWeight(origVerts, 1.0e-9);
            for (std::size_t t = 0; t < origTris; ++t)
            {
                const int ia = triangles[3 * t], ib = triangles[3 * t + 1], ic = triangles[3 * t + 2];
                const Eigen::Vector3d a(nodes[3 * ia], nodes[3 * ia + 1], nodes[3 * ia + 2]);
                const Eigen::Vector3d b(nodes[3 * ib], nodes[3 * ib + 1], nodes[3 * ib + 2]);
                const Eigen::Vector3d c(nodes[3 * ic], nodes[3 * ic + 1], nodes[3 * ic + 2]);
                const double area = 0.5 * (b - a).cross(c - a).norm();
                if (std::isfinite(area) && area > 0.0)
                {
                    const double w = area / 3.0;
                    vertWeight[std::size_t(ia)] += w;
                    vertWeight[std::size_t(ib)] += w;
                    vertWeight[std::size_t(ic)] += w;
                }
            }

            struct CellAccum { double wx = 0.0, wy = 0.0, wz = 0.0, wSum = 0.0; int newIdx = -1; };
            auto clusterWithCell = [&](double cellSize, std::vector<double>& outNodes, std::vector<int>& outTris) {
                outNodes.clear();
                outTris.clear();
                const double invCell = 1.0 / cellSize;
                std::map<std::array<long long, 3>, CellAccum> cells;
                std::vector<std::array<long long, 3>> vertCell(origVerts);
                for (std::size_t i = 0; i < origVerts; ++i)
                {
                    const double x = nodes[3 * i], y = nodes[3 * i + 1], z = nodes[3 * i + 2];
                    const std::array<long long, 3> key{
                        static_cast<long long>(std::floor((x - bMin.x()) * invCell)),
                        static_cast<long long>(std::floor((y - bMin.y()) * invCell)),
                        static_cast<long long>(std::floor((z - bMin.z()) * invCell))
                    };
                    vertCell[i] = key;
                    auto& acc = cells[key];
                    const double w = vertWeight[i];
                    acc.wx += x * w; acc.wy += y * w; acc.wz += z * w; acc.wSum += w;
                }
                outNodes.reserve(cells.size() * 3);
                int nextIdx = 0;
                for (auto& kv : cells)
                {
                    auto& acc = kv.second;
                    acc.newIdx = nextIdx++;
                    const double invW = (acc.wSum > 0.0) ? (1.0 / acc.wSum) : 0.0;
                    outNodes.push_back(acc.wx * invW);
                    outNodes.push_back(acc.wy * invW);
                    outNodes.push_back(acc.wz * invW);
                }
                std::vector<int> remap(origVerts, -1);
                for (std::size_t i = 0; i < origVerts; ++i)
                    remap[i] = cells[vertCell[i]].newIdx;

                std::set<std::array<int, 3>> seenTris;
                outTris.reserve(std::min<std::size_t>(origTris, 8192) * 3);
                for (std::size_t t = 0; t < origTris; ++t)
                {
                    const int na = remap[std::size_t(triangles[3 * t])];
                    const int nb = remap[std::size_t(triangles[3 * t + 1])];
                    const int nc = remap[std::size_t(triangles[3 * t + 2])];
                    if (na == nb || nb == nc || nc == na)
                        continue;
                    std::array<int, 3> triKey{na, nb, nc};
                    std::sort(triKey.begin(), triKey.end());
                    if (!seenTris.insert(triKey).second)
                        continue;
                    const Eigen::Vector3d a(outNodes[3 * na], outNodes[3 * na + 1], outNodes[3 * na + 2]);
                    const Eigen::Vector3d b(outNodes[3 * nb], outNodes[3 * nb + 1], outNodes[3 * nb + 2]);
                    const Eigen::Vector3d c(outNodes[3 * nc], outNodes[3 * nc + 1], outNodes[3 * nc + 2]);
                    if ((b - a).cross(c - a).squaredNorm() < 1.0e-12)
                        continue;
                    outTris.push_back(na);
                    outTris.push_back(nb);
                    outTris.push_back(nc);
                }
            };

            std::vector<double> bestNodes;
            std::vector<int> bestTris;
            double usedCell = 0.0;
            if (hasExplicitTol)
            {
                usedCell = std::clamp(opts.distanceToleranceMm, 0.05, std::max(0.5, 0.05 * diag));
                clusterWithCell(usedCell, bestNodes, bestTris);
            }
            else
            {
                const double minCell = opts.isStatic ? std::clamp(0.0012 * diag, 0.2, 0.6) : std::clamp(0.0020 * diag, 0.25, 0.9);
                const double maxCell = opts.isStatic ? std::clamp(0.0040 * diag, 0.5, 1.5) : std::clamp(0.0120 * diag, 0.8, 2.5);
                double cell = minCell;
                for (int iter = 0; iter < 6; ++iter)
                {
                    std::vector<double> candNodes;
                    std::vector<int> candTris;
                    clusterWithCell(cell, candNodes, candTris);
                    const std::size_t nT = candTris.size() / 3;
                    if (nT >= 12)
                    {
                        bestNodes = std::move(candNodes);
                        bestTris = std::move(candTris);
                        usedCell = cell;
                    }
                    if (nT <= autoTargetTris * 1.45 && nT >= autoTargetTris * 0.45)
                        break;
                    if (nT > autoTargetTris * 1.45)
                    {
                        const double ratio = std::sqrt(double(nT) / double(autoTargetTris));
                        const double nextCell = std::min(maxCell, cell * std::clamp(ratio, 1.2, 2.5));
                        if (nextCell <= cell + 1.0e-6) break;
                        cell = nextCell;
                    }
                    else if (nT < autoTargetTris * 0.45)
                    {
                        const double nextCell = std::max(minCell * 0.5, cell * 0.65);
                        if (nextCell >= cell - 1.0e-6) break;
                        cell = nextCell;
                    }
                }
            }
            const std::size_t finalTris = bestTris.size() / 3;
            if (finalTris >= 12 && finalTris < origTris)
            {
                nodes = std::move(bestNodes);
                triangles = std::move(bestTris);
                outUsedCell = usedCell;
                return true;
            }
            return false;
        }

        void detectAnalyticContactPrimitive(MotionOcc::NativeTriangleMesh& out)
        {
            MotionOcc::DetectedContactPrimitive prim;
            const int nV = static_cast<int>(out.nodes.size() / 3);
            const int nT = static_cast<int>(out.triangles.size() / 3);
            if (nV >= 4 && nT >= 2)
            {
                Eigen::Vector3d aabbMin(1e300, 1e300, 1e300), aabbMax(-1e300, -1e300, -1e300);
                for (int i = 0; i < nV; ++i)
                {
                    const Eigen::Vector3d p(out.nodes[3 * i], out.nodes[3 * i + 1], out.nodes[3 * i + 2]);
                    aabbMin = aabbMin.cwiseMin(p);
                    aabbMax = aabbMax.cwiseMax(p);
                }
                const Eigen::Vector3d aabbDim = aabbMax - aabbMin;
                const double maxDim = aabbDim.maxCoeff();
                const double minDim = aabbDim.minCoeff();
                prim.minHalfThickness = (maxDim > 0.0 && minDim < 1.0e-3 * maxDim)
                    ? std::max(0.5, 0.025 * maxDim)
                    : std::max(0.5, 0.5 * minDim);

                const Eigen::Vector3d boxMid = 0.5 * (aabbMin + aabbMax);
                double meshArea = 0.0;
                double convexVol6 = 0.0;
                for (int t = 0; t < nT; ++t)
                {
                    const int ia = 3 * out.triangles[3 * t], ib = 3 * out.triangles[3 * t + 1], ic = 3 * out.triangles[3 * t + 2];
                    const Eigen::Vector3d a(out.nodes[ia] - boxMid.x(), out.nodes[ia + 1] - boxMid.y(), out.nodes[ia + 2] - boxMid.z());
                    const Eigen::Vector3d b(out.nodes[ib] - boxMid.x(), out.nodes[ib + 1] - boxMid.y(), out.nodes[ib + 2] - boxMid.z());
                    const Eigen::Vector3d c(out.nodes[ic] - boxMid.x(), out.nodes[ic + 1] - boxMid.y(), out.nodes[ic + 2] - boxMid.z());
                    meshArea += 0.5 * (b - a).cross(c - a).norm();
                    convexVol6 += std::abs(a.dot(b.cross(c)));
                }
                const double meshVol = convexVol6 / 6.0;

                const double rEst = (aabbDim.x() + aabbDim.y() + aabbDim.z()) / 6.0;
                if (nV >= 12 && nT >= 20 && rEst > 1.0e-3
                    && std::abs(aabbDim.x() - 2.0 * rEst) <= 0.12 * rEst
                    && std::abs(aabbDim.y() - 2.0 * rEst) <= 0.12 * rEst
                    && std::abs(aabbDim.z() - 2.0 * rEst) <= 0.12 * rEst)
                {
                    Eigen::Vector3d pMean = Eigen::Vector3d::Zero();
                    double r2Mean = 0.0;
                    for (int i = 0; i < nV; ++i)
                    {
                        const Eigen::Vector3d p(out.nodes[3 * i], out.nodes[3 * i + 1], out.nodes[3 * i + 2]);
                        pMean += p;
                        r2Mean += p.squaredNorm();
                    }
                    pMean /= double(nV);
                    r2Mean /= double(nV);
                    Eigen::Matrix3d lsA = Eigen::Matrix3d::Zero();
                    Eigen::Vector3d lsB = Eigen::Vector3d::Zero();
                    for (int i = 0; i < nV; ++i)
                    {
                        const Eigen::Vector3d p(out.nodes[3 * i], out.nodes[3 * i + 1], out.nodes[3 * i + 2]);
                        const Eigen::Vector3d dp = p - pMean;
                        lsA += 2.0 * (dp * dp.transpose());
                        lsB += dp * (p.squaredNorm() - r2Mean);
                    }
                    Eigen::Vector3d sphCenter = boxMid;
                    if (std::abs(lsA.determinant()) > 1.0e-12)
                    {
                        const Eigen::Vector3d cand = lsA.ldlt().solve(lsB);
                        if (cand.allFinite() && (cand - boxMid).norm() <= 0.25 * rEst)
                            sphCenter = cand;
                    }
                    double rMin = 1e300, rMax = 0.0;
                    for (int i = 0; i < nV; ++i)
                    {
                        const Eigen::Vector3d p(out.nodes[3 * i], out.nodes[3 * i + 1], out.nodes[3 * i + 2]);
                        const double r = (p - sphCenter).norm();
                        rMin = std::min(rMin, r);
                        rMax = std::max(rMax, r);
                    }
                    constexpr double kPi = 3.14159265358979323846;
                    const double sphArea = 4.0 * kPi * rMax * rMax;
                    const double sphVol  = (4.0 / 3.0) * kPi * rMax * rMax * rMax;
                    if (rMax > 1.0e-3 && (rMax - rMin) <= std::max(0.08, 0.03 * rMax)
                        && meshArea >= 0.75 * sphArea && meshArea <= 1.04 * sphArea
                        && meshVol  >= 0.70 * sphVol  && meshVol  <= 1.04 * sphVol)
                    {
                        prim.kind = MotionOcc::DetectedContactPrimitive::Kind::Sphere;
                        prim.localCenter = {sphCenter.x(), sphCenter.y(), sphCenter.z()};
                        prim.radius = rMax;
                        prim.minHalfThickness = rMax;
                    }
                }

                if (prim.kind == MotionOcc::DetectedContactPrimitive::Kind::None && maxDim > 1.0e-2)
                {
                    struct NormalBucket { Eigen::Vector3d sum = Eigen::Vector3d::Zero(); double area = 0.0; };
                    std::vector<NormalBucket> buckets;
                    for (int t = 0; t < nT; ++t)
                    {
                        const int ia = 3 * out.triangles[3 * t], ib = 3 * out.triangles[3 * t + 1], ic = 3 * out.triangles[3 * t + 2];
                        const Eigen::Vector3d a(out.nodes[ia], out.nodes[ia + 1], out.nodes[ia + 2]);
                        const Eigen::Vector3d b(out.nodes[ib], out.nodes[ib + 1], out.nodes[ib + 2]);
                        const Eigen::Vector3d c(out.nodes[ic], out.nodes[ic + 1], out.nodes[ic + 2]);
                        const Eigen::Vector3d cr = (b - a).cross(c - a);
                        const double area = 0.5 * cr.norm();
                        if (area <= 1.0e-12) continue;
                        Eigen::Vector3d n = cr / (2.0 * area);
                        if (std::abs(n.z()) > 1.0e-6 ? (n.z() < 0) : (std::abs(n.y()) > 1.0e-6 ? (n.y() < 0) : (n.x() < 0)))
                            n = -n;
                        bool merged = false;
                        for (auto& bk : buckets)
                        {
                            const Eigen::Vector3d dir = bk.sum.normalized();
                            if (std::abs(dir.dot(n)) >= 1.0 - 1.0e-4)
                            {
                                bk.sum += ((dir.dot(n) >= 0.0) ? n : -n) * area;
                                bk.area += area;
                                merged = true;
                                break;
                            }
                        }
                        if (!merged && buckets.size() < 16)
                            buckets.push_back({n * area, area});
                    }
                    std::sort(buckets.begin(), buckets.end(), [](const NormalBucket& l, const NormalBucket& r) { return l.area > r.area; });
                    if (!buckets.empty() && buckets.size() <= 3)
                    {
                        const Eigen::Vector3d u2 = buckets[0].sum.normalized();
                        Eigen::Vector3d u0 = Eigen::Vector3d::Zero();
                        bool foundU0 = false;
                        for (std::size_t bi = 1; bi < buckets.size(); ++bi)
                        {
                            const Eigen::Vector3d cand = buckets[bi].sum.normalized();
                            if (std::abs(cand.dot(u2)) <= 2.0e-3)
                            {
                                u0 = (cand - cand.dot(u2) * u2).normalized();
                                foundU0 = true;
                                break;
                            }
                        }
                        if (!foundU0)
                        {
                            double bestEdge2 = 0.0;
                            for (int t = 0; t < nT; ++t)
                            {
                                for (int e = 0; e < 3; ++e)
                                {
                                    const int i0 = 3 * out.triangles[3 * t + e];
                                    const int i1 = 3 * out.triangles[3 * t + (e + 1) % 3];
                                    Eigen::Vector3d ed(out.nodes[i1] - out.nodes[i0], out.nodes[i1 + 1] - out.nodes[i0 + 1], out.nodes[i1 + 2] - out.nodes[i0 + 2]);
                                    ed -= ed.dot(u2) * u2;
                                    if (ed.squaredNorm() > bestEdge2)
                                    {
                                        bestEdge2 = ed.squaredNorm();
                                        u0 = ed.normalized();
                                        foundU0 = bestEdge2 > 1.0e-8;
                                    }
                                }
                            }
                        }
                        if (foundU0)
                        {
                            const Eigen::Vector3d u1 = u2.cross(u0).normalized();
                            const Eigen::Vector3d axes[3]{u0, u1, u2};
                            Eigen::Vector3d bMin(1e300, 1e300, 1e300), bMax(-1e300, -1e300, -1e300);
                            for (int i = 0; i < nV; ++i)
                            {
                                const Eigen::Vector3d p(out.nodes[3 * i], out.nodes[3 * i + 1], out.nodes[3 * i + 2]);
                                for (int k = 0; k < 3; ++k)
                                {
                                    const double proj = p.dot(axes[k]);
                                    bMin[k] = std::min(bMin[k], proj);
                                    bMax[k] = std::max(bMax[k], proj);
                                }
                            }
                            const Eigen::Vector3d ext = bMax - bMin;
                            const double maxExt = ext.maxCoeff();
                            const double planeTol = std::max(2.0e-3, 1.0e-4 * maxExt);
                            bool allOnBoundaryPlanes = true;
                            for (int t = 0; t < nT && allOnBoundaryPlanes; ++t)
                            {
                                const int ia = 3 * out.triangles[3 * t], ib = 3 * out.triangles[3 * t + 1], ic = 3 * out.triangles[3 * t + 2];
                                const Eigen::Vector3d pts[3]{
                                    {out.nodes[ia], out.nodes[ia + 1], out.nodes[ia + 2]},
                                    {out.nodes[ib], out.nodes[ib + 1], out.nodes[ib + 2]},
                                    {out.nodes[ic], out.nodes[ic + 1], out.nodes[ic + 2]}};
                                const Eigen::Vector3d cr = (pts[1] - pts[0]).cross(pts[2] - pts[0]);
                                const double len = cr.norm();
                                if (len <= 1.0e-12) continue;
                                const Eigen::Vector3d n = cr / len;
                                int matchedAxis = -1;
                                for (int k = 0; k < 3; ++k)
                                    if (std::abs(n.dot(axes[k])) >= 1.0 - 2.0e-4) { matchedAxis = k; break; }
                                if (matchedAxis < 0) { allOnBoundaryPlanes = false; break; }
                                bool onMin = true, onMax = true;
                                for (int v = 0; v < 3; ++v)
                                {
                                    const double pr = pts[v].dot(axes[matchedAxis]);
                                    if (std::abs(pr - bMin[matchedAxis]) > planeTol) onMin = false;
                                    if (std::abs(pr - bMax[matchedAxis]) > planeTol) onMax = false;
                                }
                                if (!onMin && !onMax) allOnBoundaryPlanes = false;
                            }
                            if (allOnBoundaryPlanes)
                            {
                                if (ext[0] > 1.0e-3 && ext[1] > 1.0e-3 && ext[2] > 1.0e-3)
                                {
                                    const double boxArea = 2.0 * (ext[0] * ext[1] + ext[1] * ext[2] + ext[2] * ext[0]);
                                    const double boxVol  = ext[0] * ext[1] * ext[2];
                                    if (std::abs(meshArea - boxArea) <= 0.005 * boxArea &&
                                        std::abs(meshVol  - boxVol)  <= 0.005 * boxVol)
                                    {
                                        const Eigen::Vector3d mid = 0.5 * (bMin[0] + bMax[0]) * u0
                                                                  + 0.5 * (bMin[1] + bMax[1]) * u1
                                                                  + 0.5 * (bMin[2] + bMax[2]) * u2;
                                        prim.kind = MotionOcc::DetectedContactPrimitive::Kind::Box;
                                        prim.localCenter = {mid.x(), mid.y(), mid.z()};
                                        prim.halfExtents = {0.5 * ext[0], 0.5 * ext[1], 0.5 * ext[2]};
                                        for (int r = 0; r < 3; ++r)
                                            for (int c = 0; c < 3; ++c)
                                                prim.localRot[3 * r + c] = axes[c][r];
                                        prim.minHalfThickness = 0.5 * ext.minCoeff();
                                    }
                                }
                                else if (ext[2] <= 1.0e-3 && ext[0] > 1.0e-2 && ext[1] > 1.0e-2)
                                {
                                    const double sheetArea = ext[0] * ext[1];
                                    if (std::abs(meshArea - sheetArea) <= 0.005 * sheetArea ||
                                        std::abs(meshArea - 2.0 * sheetArea) <= 0.005 * (2.0 * sheetArea))
                                    {
                                        const double thick = std::max(20.0, 0.05 * maxExt);
                                        const Eigen::Vector3d mid = 0.5 * (bMin[0] + bMax[0]) * u0
                                                                  + 0.5 * (bMin[1] + bMax[1]) * u1
                                                                  + (bMax[2] - 0.5 * thick) * u2;
                                        prim.kind = MotionOcc::DetectedContactPrimitive::Kind::Box;
                                        prim.localCenter = {mid.x(), mid.y(), mid.z()};
                                        prim.halfExtents = {0.5 * ext[0], 0.5 * ext[1], 0.5 * thick};
                                        for (int r = 0; r < 3; ++r)
                                            for (int c = 0; c < 3; ++c)
                                                prim.localRot[3 * r + c] = axes[c][r];
                                        prim.minHalfThickness = 0.5 * thick;
                                    }
                                }
                            }
                        }
                    }
                }
            }
            out.primitive = prim;
        }

        // 由享元原型的表面三角网格焊接构建相对运动体质心的接触/曲面约束网格（支持面过滤、解析基元识别与非凸聚类控面）
        MotionOcc::NativeTriangleMesh buildWeldedMeshFromAssemblyNodes(
            const MxGeo::MxAssemblyDocument& assembly,
            const QVector<int>& partNodeIds,
            const MotionOcc::Vector3d& bodyCenterMm,
            const std::set<std::pair<uint32_t, uint32_t>>* nodeFaceFilter = nullptr,
            const ContactFacetOptions* facetOpts = nullptr,
            int bodyIdForLog = -1,
            QStringList* diagnostics = nullptr)
        {
            MotionOcc::NativeTriangleMesh out;
            std::map<std::array<long long, 3>, int> welded;

            auto addVert = [&](const QVector3D& wp) -> int {
                const double lx = static_cast<double>(wp.x()) - bodyCenterMm[0];
                const double ly = static_cast<double>(wp.y()) - bodyCenterMm[1];
                const double lz = static_cast<double>(wp.z()) - bodyCenterMm[2];
                const std::array<long long, 3> key{
                    std::llround(lx * 1.0e5),
                    std::llround(ly * 1.0e5),
                    std::llround(lz * 1.0e5)
                };
                auto ins = welded.emplace(key, static_cast<int>(welded.size()));
                if (ins.second)
                {
                    out.nodes.push_back(lx);
                    out.nodes.push_back(ly);
                    out.nodes.push_back(lz);
                }
                return ins.first->second;
            };

            const bool recordSubParts = (facetOpts && facetOpts->isContactMesh && partNodeIds.size() > 1);
            for (int rawId : partNodeIds)
            {
                if (rawId <= 0)
                    continue;
                const uint32_t nid = static_cast<uint32_t>(rawId);
                const auto* nd = assembly.node(nid);
                if (!nd || nd->isSubAssembly)
                    continue;
                const auto* proto = assembly.prototype(nd->protoId);
                if (!proto || proto->triIndices.empty())
                    continue;

                const QMatrix4x4 worldMat = assembly.effectiveWorldMatrix(nid, 0.0f);
                MotionOcc::NativeTriangleMesh::PartSubMesh sub;
                sub.partId = rawId;
                std::map<uint32_t, int> subMap;

                for (std::size_t t = 0; t + 2 < proto->triIndices.size(); t += 3)
                {
                    const std::size_t triSlot = t / 3;
                    if (nodeFaceFilter && !nodeFaceFilter->empty())
                    {
                        const uint32_t faceIdx = (triSlot < proto->triFaceIds.size()) ? proto->triFaceIds[triSlot] : 0u;
                        if (nodeFaceFilter->find({nid, faceIdx}) == nodeFaceFilter->end())
                            continue;
                    }
                    const uint32_t i0 = proto->triIndices[t + 0];
                    const uint32_t i1 = proto->triIndices[t + 1];
                    const uint32_t i2 = proto->triIndices[t + 2];
                    if (i0 >= proto->triVertices.size() ||
                        i1 >= proto->triVertices.size() ||
                        i2 >= proto->triVertices.size())
                    {
                        continue;
                    }
                    const auto& v0 = proto->triVertices[i0];
                    const auto& v1 = proto->triVertices[i1];
                    const auto& v2 = proto->triVertices[i2];
                    const QVector3D w0 = worldMat.map(QVector3D(v0.px, v0.py, v0.pz));
                    const QVector3D w1 = worldMat.map(QVector3D(v1.px, v1.py, v1.pz));
                    const QVector3D w2 = worldMat.map(QVector3D(v2.px, v2.py, v2.pz));

                    if (QVector3D::crossProduct(w1 - w0, w2 - w0).lengthSquared() <= 1.0e-14f)
                        continue;

                    const int a = addVert(w0);
                    const int b = addVert(w1);
                    const int c = addVert(w2);
                    if (a != b && b != c && c != a)
                        out.triangles.insert(out.triangles.end(), {a, b, c});

                    if (recordSubParts)
                    {
                        auto addSubV = [&](uint32_t srcIdx, const QVector3D& wp) -> int {
                            auto it = subMap.find(srcIdx);
                            if (it != subMap.end())
                                return it->second;
                            const int idx = static_cast<int>(sub.nodes.size() / 3);
                            sub.nodes.push_back(static_cast<double>(wp.x()) - bodyCenterMm[0]);
                            sub.nodes.push_back(static_cast<double>(wp.y()) - bodyCenterMm[1]);
                            sub.nodes.push_back(static_cast<double>(wp.z()) - bodyCenterMm[2]);
                            subMap[srcIdx] = idx;
                            return idx;
                        };
                        const int sa = addSubV(i0, w0);
                        const int sb = addSubV(i1, w1);
                        const int sc = addSubV(i2, w2);
                        if (sa != sb && sb != sc && sc != sa)
                            sub.triangles.insert(sub.triangles.end(), {sa, sb, sc});
                    }
                }
                if (recordSubParts && !sub.triangles.empty())
                    out.subPartMeshes.push_back(std::move(sub));
            }

            if (!nodeFaceFilter || nodeFaceFilter->empty())
                detectAnalyticContactPrimitive(out);

            if (facetOpts && facetOpts->isContactMesh && !facetOpts->isConvex &&
                out.primitive.kind == MotionOcc::DetectedContactPrimitive::Kind::None)
            {
                const std::size_t origTris = out.triangles.size() / 3;
                // 1:1 对齐原版 BaseMotionPrepare 流形接触离散阈值，保护中小型流形挤出棱柱/凸件直识别不退化为非流形 HACD
                const std::size_t autoTriggerTris = facetOpts->isStatic ? 5000 : 3500;
                const std::size_t autoTargetTris  = facetOpts->isStatic ? 4500 : 2200;
                double usedCell = 0.0;
                if (decimateMeshBuffers(out.nodes, out.triangles, *facetOpts, autoTriggerTris, autoTargetTris, usedCell) && diagnostics)
                {
                    diagnostics->append(
                        QStringLiteral("精确网格接触离散优化 · 运动体 %1：%2 -> %3 三角面片，聚类公差 %4 mm")
                            .arg(bodyIdForLog).arg(origTris).arg(out.triangles.size() / 3).arg(usedCell, 0, 'f', 2));
                }
                if (!facetOpts->isStatic && out.subPartMeshes.size() > 1)
                {
                    const std::size_t perPartTarget = std::clamp<std::size_t>(autoTargetTris / out.subPartMeshes.size(), 500, 1200);
                    const std::size_t perPartTrigger = perPartTarget + 300;
                    for (auto& sp : out.subPartMeshes)
                    {
                        double spCell = 0.0;
                        decimateMeshBuffers(sp.nodes, sp.triangles, *facetOpts, perPartTrigger, perPartTarget, spCell);
                    }
                }
            }
            return out;
        }

        double pointToPolylineDistance(const MotionOcc::Vector3d& pt, const std::vector<Eigen::Vector3d>& poly)
        {
            const Eigen::Vector3d p(pt[0], pt[1], pt[2]);
            double best = std::numeric_limits<double>::infinity();
            for (std::size_t i = 0; i + 1 < poly.size(); ++i)
            {
                const Eigen::Vector3d ab = poly[i + 1] - poly[i];
                const double len2 = ab.squaredNorm();
                const double t = len2 > 1.0e-20 ? std::clamp((p - poly[i]).dot(ab) / len2, 0.0, 1.0) : 0.0;
                best = std::min(best, (p - (poly[i] + t * ab)).norm());
            }
            return best;
        }

        double polylineToPolylineDistance(const std::vector<Eigen::Vector3d>& polyA,
                                          const std::vector<Eigen::Vector3d>& polyB)
        {
            double best = std::numeric_limits<double>::infinity();
            for (const auto& p : polyA)
                best = std::min(best, pointToPolylineDistance({p.x(), p.y(), p.z()}, polyB));
            for (const auto& p : polyB)
                best = std::min(best, pointToPolylineDistance({p.x(), p.y(), p.z()}, polyA));
            return best;
        }

        double pointToMeshDistance(const MotionOcc::Vector3d& worldPt,
                                   const MotionOcc::Vector3d& bodyCenter,
                                   const MotionOcc::NativeTriangleMesh& mesh)
        {
            const Eigen::Vector3d p(worldPt[0] - bodyCenter[0], worldPt[1] - bodyCenter[1], worldPt[2] - bodyCenter[2]);
            double best2 = std::numeric_limits<double>::infinity();
            auto closestOnTri = [](const Eigen::Vector3d& pt,
                                   const Eigen::Vector3d& a,
                                   const Eigen::Vector3d& b,
                                   const Eigen::Vector3d& c) -> Eigen::Vector3d {
                const Eigen::Vector3d ab = b - a, ac = c - a, ap = pt - a;
                const double d1 = ab.dot(ap), d2 = ac.dot(ap);
                if (d1 <= 0.0 && d2 <= 0.0) return a;
                const Eigen::Vector3d bp = pt - b;
                const double d3 = ab.dot(bp), d4 = ac.dot(bp);
                if (d3 >= 0.0 && d4 <= d3) return b;
                const double vc = d1 * d4 - d3 * d2;
                if (vc <= 0.0 && d1 >= 0.0 && d3 <= 0.0) return a + (d1 / (d1 - d3)) * ab;
                const Eigen::Vector3d cp = pt - c;
                const double d5 = ab.dot(cp), d6 = ac.dot(cp);
                if (d6 >= 0.0 && d5 <= d6) return c;
                const double vb = d5 * d2 - d1 * d6;
                if (vb <= 0.0 && d2 >= 0.0 && d6 <= 0.0) return a + (d2 / (d2 - d6)) * ac;
                const double va = d3 * d6 - d5 * d4;
                if (va <= 0.0 && (d4 - d3) >= 0.0 && (d5 - d6) >= 0.0)
                    return b + ((d4 - d3) / ((d4 - d3) + (d5 - d6))) * (c - b);
                const double denom = 1.0 / (va + vb + vc);
                return a + ab * (vb * denom) + ac * (vc * denom);
            };
            for (std::size_t t = 0; t + 2 < mesh.triangles.size(); t += 3)
            {
                const int ia = 3 * mesh.triangles[t], ib = 3 * mesh.triangles[t + 1], ic = 3 * mesh.triangles[t + 2];
                const Eigen::Vector3d a(mesh.nodes[ia], mesh.nodes[ia + 1], mesh.nodes[ia + 2]);
                const Eigen::Vector3d b(mesh.nodes[ib], mesh.nodes[ib + 1], mesh.nodes[ib + 2]);
                const Eigen::Vector3d c(mesh.nodes[ic], mesh.nodes[ic + 1], mesh.nodes[ic + 2]);
                const Eigen::Vector3d q = closestOnTri(p, a, b, c);
                best2 = std::min(best2, (p - q).squaredNorm());
            }
            return std::sqrt(best2);
        }

        struct AssemblyEdgeRef
        {
            uint32_t nodeId = 0;
            int localEdgeIdx = 0;
            int globalEdgeId = 0;
        };

        bool sampleSingleOcctEdge(const MxGeo::MxAssemblyDocument& assembly,
                                  uint32_t nodeId,
                                  int localEdgeIdx,
                                  int numSamplesHint,
                                  const MotionOcc::Vector3d& bodyOrigin,
                                  double& outLength,
                                  std::vector<std::array<double, 10>>& outSamples,
                                  std::vector<Eigen::Vector3d>* outQuickPoly)
        {
            outSamples.clear();
            if (outQuickPoly) outQuickPoly->clear();
            const auto* nd = assembly.node(nodeId);
            const auto* pr = nd ? assembly.prototype(nd->protoId) : nullptr;
            if (!nd || !pr || localEdgeIdx < 1 || localEdgeIdx > pr->edgeMap.Extent())
                return false;
            const TopoDS_Edge edge = TopoDS::Edge(pr->edgeMap(localEdgeIdx));
            if (BRep_Tool::Degenerated(edge))
                return false;

            try
            {
                BRepAdaptor_Curve crv(edge);
                const double f = crv.FirstParameter();
                const double l = crv.LastParameter();
                if (!std::isfinite(f) || !std::isfinite(l) || std::abs(l - f) <= 1.0e-12)
                    return false;
                const double len = GCPnts_AbscissaPoint::Length(crv, f, l);
                if (!std::isfinite(len) || len <= 1.0e-7)
                    return false;
                outLength = len;

                const int count = (numSamplesHint > 0)
                    ? numSamplesHint
                    : std::clamp(static_cast<int>(std::ceil(len / 0.02)), 32, 4096);

                std::vector<double> params;
                params.reserve(static_cast<std::size_t>(count));
                GCPnts_UniformAbscissa ua(crv, count, f, l);
                if (ua.IsDone() && ua.NbPoints() >= 2)
                {
                    for (int k = 1; k <= ua.NbPoints(); ++k)
                        params.push_back(ua.Parameter(k));
                }
                else
                {
                    for (int k = 0; k < count; ++k)
                        params.push_back(f + (l - f) * (double(k) / double(count - 1)));
                }

                const QMatrix4x4 W = assembly.effectiveWorldMatrix(nodeId, 0.0f);
                Eigen::Matrix3d R;
                for (int r = 0; r < 3; ++r)
                    for (int c = 0; c < 3; ++c)
                        R(r, c) = W(r, c);
                const Eigen::Vector3d tVec(W(0, 3), W(1, 3), W(2, 3));

                outSamples.reserve(params.size());
                if (outQuickPoly) outQuickPoly->reserve(params.size());
                for (double u : params)
                {
                    gp_Pnt P;
                    gp_Vec V1, V2;
                    crv.D2(u, P, V1, V2);
                    const Eigen::Vector3d pw  = R * Eigen::Vector3d(P.X(), P.Y(), P.Z()) + tVec;
                    const Eigen::Vector3d v1w = R * Eigen::Vector3d(V1.X(), V1.Y(), V1.Z());
                    const Eigen::Vector3d v2w = R * Eigen::Vector3d(V2.X(), V2.Y(), V2.Z());
                    const double spd2 = v1w.squaredNorm();
                    if (!std::isfinite(spd2) || spd2 <= 1.0e-18)
                        return false;
                    const double spd = std::sqrt(spd2);
                    const Eigen::Vector3d T = v1w / spd;
                    const Eigen::Vector3d K = (v2w - v2w.dot(T) * T) / spd2;
                    if (!pw.allFinite() || !T.allFinite() || !K.allFinite())
                        return false;
                    outSamples.push_back({
                        pw.x() - bodyOrigin[0], pw.y() - bodyOrigin[1], pw.z() - bodyOrigin[2],
                        T.x(), T.y(), T.z(),
                        K.x(), K.y(), K.z(), 1.0
                    });
                    if (outQuickPoly)
                        outQuickPoly->push_back(pw);
                }
                return outSamples.size() >= 2;
            }
            catch (...)
            {
                return false;
            }
        }

        bool buildJointCurveFromAssembly(const MxGeo::MxAssemblyDocument& assembly,
                                         const QVector<int>& bodyPartIds,
                                         const QJsonArray& requestedEdges,
                                         const MotionOcc::Vector3d& bodyCenter,
                                         const MotionOcc::Vector3d& jointOrigin,
                                         MotionOcc::NativeCurveGeometry& outCurve,
                                         double& outTotalLength,
                                         std::vector<Eigen::Vector3d>& outWorldPoints,
                                         QString& outError)
        {
            if (bodyPartIds.isEmpty())
            {
                outError = QStringLiteral("曲线副关联的运动体未绑定几何部件。");
                return false;
            }

            // 建立全装配累计 1D 边号与本运动体拥有边列表
            std::map<std::pair<uint32_t, int>, int> globalEdgeNumber;
            int runningGlobalEdge = 0;
            for (const auto& nd : assembly.nodes())
            {
                if (nd.isSubAssembly || nd.protoId == 0)
                    continue;
                if (const auto* pr = assembly.prototype(nd.protoId))
                {
                    for (int ei = 1; ei <= pr->edgeMap.Extent(); ++ei)
                        globalEdgeNumber[{nd.nodeId, ei}] = ++runningGlobalEdge;
                }
            }

            std::vector<AssemblyEdgeRef> ownedEdges;
            for (int rawPid : bodyPartIds)
            {
                if (rawPid <= 0) continue;
                const uint32_t nid = static_cast<uint32_t>(rawPid);
                const auto* nd = assembly.node(nid);
                const auto* pr = nd ? assembly.prototype(nd->protoId) : nullptr;
                if (!nd || !pr) continue;
                for (int ei = 1; ei <= pr->edgeMap.Extent(); ++ei)
                {
                    if (!BRep_Tool::Degenerated(TopoDS::Edge(pr->edgeMap(ei))))
                        ownedEdges.push_back({nid, ei, globalEdgeNumber[{nid, ei}]});
                }
            }
            if (ownedEdges.empty())
            {
                outError = QStringLiteral("曲线副关联的几何部件不含有效三维拓扑边。");
                return false;
            }

            std::vector<AssemblyEdgeRef> chosenRefs;
            bool allMatchedAndNear = !requestedEdges.isEmpty();
            if (allMatchedAndNear)
            {
                for (const auto& ev : requestedEdges)
                {
                    const int reqId = ev.toInt(-1);
                    AssemblyEdgeRef found{};
                    for (const auto& oe : ownedEdges)
                    {
                        if (oe.globalEdgeId == reqId || (bodyPartIds.size() == 1 && oe.localEdgeIdx == reqId))
                        {
                            found = oe;
                            break;
                        }
                    }
                    if (found.nodeId == 0)
                    {
                        for (const auto& oe : ownedEdges)
                        {
                            if (oe.localEdgeIdx == reqId) { found = oe; break; }
                        }
                    }
                    if (found.nodeId == 0)
                    {
                        allMatchedAndNear = false;
                        break;
                    }
                    chosenRefs.push_back(found);
                }

                if (allMatchedAndNear)
                {
                    double minDist = std::numeric_limits<double>::infinity();
                    for (const auto& ref : chosenRefs)
                    {
                        double len = 0.0;
                        std::vector<std::array<double, 10>> tmpS;
                        std::vector<Eigen::Vector3d> poly;
                        if (sampleSingleOcctEdge(assembly, ref.nodeId, ref.localEdgeIdx, 48, {0, 0, 0}, len, tmpS, &poly))
                            minDist = std::min(minDist, pointToPolylineDistance(jointOrigin, poly));
                    }
                    if (!(minDist <= 0.5))
                        allMatchedAndNear = false;
                }
            }

            // 跨几何内核 STEP 边重编号自动就近重绑（<=0.5 mm 锁定距离副原点最近、弧长最大的真实接触轮廓边）
            if (!allMatchedAndNear)
            {
                chosenRefs.clear();
                AssemblyEdgeRef bestRef{};
                double bestDist = 0.5;
                double bestLen  = 0.0;
                for (const auto& oe : ownedEdges)
                {
                    double len = 0.0;
                    std::vector<std::array<double, 10>> tmpS;
                    std::vector<Eigen::Vector3d> poly;
                    if (!sampleSingleOcctEdge(assembly, oe.nodeId, oe.localEdgeIdx, 64, {0, 0, 0}, len, tmpS, &poly))
                        continue;
                    const double d = pointToPolylineDistance(jointOrigin, poly);
                    if (d < bestDist - 1.0e-4 || (std::abs(d - bestDist) <= 1.0e-4 && len > bestLen))
                    {
                        bestDist = d;
                        bestLen  = len;
                        bestRef  = oe;
                    }
                }
                if (bestRef.nodeId != 0)
                    chosenRefs.push_back(bestRef);
            }

            if (chosenRefs.empty())
            {
                outError = QStringLiteral("未能在运动体几何边上定位与副原点距离不超过 0.5 mm 的约束轮廓曲线");
                return false;
            }

            using Sample = std::array<double, 10>;
            std::vector<std::vector<Sample>> chains;
            outTotalLength = 0.0;
            double maxEdgeLen = 0.0;
            std::set<std::pair<uint32_t, int>> seen;
            for (const auto& ref : chosenRefs)
            {
                if (!seen.insert({ref.nodeId, ref.localEdgeIdx}).second)
                    continue;
                double len = 0.0;
                std::vector<Sample> samples;
                if (!sampleSingleOcctEdge(assembly, ref.nodeId, ref.localEdgeIdx, -1, bodyCenter, len, samples, nullptr))
                {
                    outError = QStringLiteral("约束曲线边采样失败或存在奇异切向。");
                    return false;
                }
                outTotalLength += len;
                maxEdgeLen = std::max(maxEdgeLen, len);
                chains.push_back(std::move(samples));
            }
            if (chains.empty())
            {
                outError = QStringLiteral("约束曲线采样为空。");
                return false;
            }

            const double stitchTol = std::max(1.0e-3, 0.005 * maxEdgeLen);
            auto distSample = [](const Sample& a, const Sample& b) {
                return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
            };
            std::vector<Sample> merged = std::move(chains.front());
            chains.erase(chains.begin());
            while (!chains.empty())
            {
                bool found = false;
                for (auto it = chains.begin(); it != chains.end(); ++it)
                {
                    bool atFront = false, reverse = false;
                    if (distSample(merged.back(), it->front()) <= stitchTol) {}
                    else if (distSample(merged.back(), it->back()) <= stitchTol) reverse = true;
                    else if (distSample(merged.front(), it->back()) <= stitchTol) atFront = true;
                    else if (distSample(merged.front(), it->front()) <= stitchTol) { atFront = true; reverse = true; }
                    else continue;

                    if (reverse)
                    {
                        std::reverse(it->begin(), it->end());
                        for (auto& s : *it)
                            for (int d = 3; d < 6; ++d)
                                s[d] = -s[d];
                    }
                    if (atFront)
                        merged.insert(merged.begin(), it->begin(), it->end() - 1);
                    else
                        merged.insert(merged.end(), it->begin() + 1, it->end());
                    chains.erase(it);
                    found = true;
                    break;
                }
                if (!found)
                {
                    outError = QStringLiteral("所选约束边不能首尾连接成一条连续曲线。");
                    return false;
                }
            }

            outCurve = MotionOcc::NativeCurveGeometry{};
            outCurve.closed = distSample(merged.front(), merged.back()) <= stitchTol;
            outWorldPoints.clear();
            outWorldPoints.reserve(merged.size());
            for (const auto& s : merged)
            {
                outCurve.nodes.insert(outCurve.nodes.end(), s.begin(), s.begin() + 3);
                outCurve.samples.insert(outCurve.samples.end(), s.begin(), s.end());
                outWorldPoints.emplace_back(s[0] + bodyCenter[0], s[1] + bodyCenter[1], s[2] + bodyCenter[2]);
            }
            return true;
        }
    }

    std::vector<MotionOcc::CablePartSnapshot> MxNextMotionBridge::cableRoutingParts(
        const MxGeo::MxAssemblyDocument* assembly, const MotionOcc::NativeMotionDocument& doc,
        const std::vector<int>& requested, QString& error)
    {
        if (!assembly) {
            error = QStringLiteral("尚未载入装配几何。");
            return {};
        }
        return MotionOcc::CableRoutingDetail::collect(doc, requested, error, [&](auto add) {
            for (const auto& node : assembly->nodes()) {
                if (node.isSubAssembly || !node.nodeId) continue;
                if (node.nodeId > static_cast<uint32_t>((std::numeric_limits<int>::max)()))
                    throw QStringLiteral("装配零件编号超出支持范围。");
                add(static_cast<int>(node.nodeId),node.name);
            }
        }, [&](int id, MotionOcc::CableRoutingDetail::Surface& surface) {
            const auto* node = assembly->node(static_cast<uint32_t>(id));
            const auto* proto = node ? assembly->prototype(node->protoId) : nullptr;
            if (!proto || proto->triIndices.size()%3) throw QStringLiteral("零件三角面数据不完整。");
            // 实例初始安装矩阵只应用一次，不带爆炸位移和动画偏移。
            const auto& world = node->worldTransform;
            const auto& points = proto->triVertices;
            std::vector<int> indices(points.size(),-1);
            const auto vertex = [&](uint32_t key) {
                if (key >= points.size()) throw QStringLiteral("三角面顶点缺失。");
                int& index = indices[key];
                if (index < 0) {
                    const auto& p = points[key];
                    const auto axis = [&](int row) {
                        return double(world(row,0))*p.px + double(world(row,1))*p.py
                             + double(world(row,2))*p.pz + world(row,3);
                    };
                    index = surface.point(axis(0),axis(1),axis(2));
                }
                return index;
            };
            const auto& ids = proto->triIndices;
            for (std::size_t i = 0; i < ids.size(); i += 3) {
                const int a = vertex(ids[i]);
                const int b = vertex(ids[i+1]);
                surface.triangle(a,b,vertex(ids[i+2]));
            }
        });
    }

    void MxNextMotionBridge::ensureInitializedDocument(MotionOcc::NativeMotionDocument& doc)
    {
        if (!doc.root.contains(QStringLiteral("formatVersion")))
            doc.root[QStringLiteral("formatVersion")] = 1;
        QJsonObject md = doc.root.value(QStringLiteral("motionData")).toObject();
        QJsonArray scenarios = md.value(QStringLiteral("scenarios")).toArray();
        if (scenarios.isEmpty())
        {
            scenarios.append(QJsonObject{
                {QStringLiteral("id"), 0},
                {QStringLiteral("name"), QStringLiteral("默认动力学方案")},
                {QStringLiteral("analysisType"), QStringLiteral("Dynamic")},
                {QStringLiteral("endTime"), 1.0},
                {QStringLiteral("stepSize"), 0.005},
                {QStringLiteral("gravity"), makeVec3Obj(0.0, 0.0, -9806.65)},
                {QStringLiteral("usePreset"), false},
                {QStringLiteral("solverType"), QStringLiteral("SPARSE_QR")},
                {QStringLiteral("integratorType"), QStringLiteral("EULER_IMPLICIT_LINEARIZED")},
                {QStringLiteral("integratorAlpha"), -0.2},
                {QStringLiteral("integratorMaxIters"), 50},
                {QStringLiteral("integratorTol"), 1.0e-7}
            });
            md[QStringLiteral("scenarios")] = scenarios;
        }
        else
        {
            bool normalized = false;
            for (int i = 0; i < scenarios.size(); ++i)
            {
                QJsonObject sc = scenarios[i].toObject();
                const QString at = sc.value(QStringLiteral("analysisType")).toString();
                bool rowChanged = false;
                if (at.trimmed().isEmpty() || at == QLatin1String("Dynamics"))
                {
                    sc[QStringLiteral("analysisType")] = QStringLiteral("Dynamic");
                    rowChanged = true;
                }
                else if (at == QLatin1String("Kinematics"))
                {
                    sc[QStringLiteral("analysisType")] = QStringLiteral("Kinematic");
                    rowChanged = true;
                }
                if (rowChanged)
                {
                    scenarios[i] = sc;
                    normalized = true;
                }
            }
            if (normalized)
                md[QStringLiteral("scenarios")] = scenarios;
        }
        doc.root[QStringLiteral("motionData")] = md;
        doc.ownsTopologyCad = true;
    }

    QJsonArray MxNextMotionBridge::getCollection(const MotionOcc::NativeMotionDocument& doc, const QString& collection)
    {
        return doc.collection(collection);
    }

    void MxNextMotionBridge::setCollection(MotionOcc::NativeMotionDocument& doc, const QString& collection, const QJsonArray& arr)
    {
        ensureInitializedDocument(doc);
        QJsonObject md = doc.root.value(QStringLiteral("motionData")).toObject();
        md[collection] = arr;
        doc.root[QStringLiteral("motionData")] = md;
    }

    int MxNextMotionBridge::allocateEntityId(const MotionOcc::NativeMotionDocument& doc, const QString& collection)
    {
        static const QStringList loads{"vectorForces","scalarForces","scalarTorques","threePointForces","threePointTorques"};
        const auto marks=doc.root.value("entityIdWatermarks").toObject();
        const auto kinds=loads.contains(collection)?loads:QStringList{collection};
        int maxId=-1;
        for(const QString& kind:kinds) {
            maxId=std::max(maxId,marks.value(kind).toInt(-1));
            for(const auto& v:doc.collection(kind)) maxId=std::max(maxId,v.toObject().value("id").toInt(-1));
        }
        return maxId + 1;
    }

    int MxNextMotionBridge::upsertEntity(MotionOcc::NativeMotionDocument& doc, const QString& collection, QJsonObject row)
    {
        ensureInitializedDocument(doc);
        int id = row.value(QStringLiteral("id")).toInt(-1);
        QJsonArray arr = doc.collection(collection);
        if (id < 0)
        {
            id = allocateEntityId(doc, collection);
            row[QStringLiteral("id")] = id;
            arr.append(row);
        }
        else
        {
            bool replaced = false;
            for (int i = 0; i < arr.size(); ++i)
            {
                if (arr[i].toObject().value(QStringLiteral("id")).toInt(-1) == id)
                {
                    arr[i] = row;
                    replaced = true;
                    break;
                }
            }
            if (!replaced)
                arr.append(row);
        }
        setCollection(doc, collection, arr);
        return id;
    }

    bool MxNextMotionBridge::removeEntity(MotionOcc::NativeMotionDocument& doc, const QString& collection, int id)
    {
        QJsonArray arr = doc.collection(collection);
        QJsonArray next;
        bool removed = false;
        for (const auto& v : arr)
        {
            if (v.toObject().value(QStringLiteral("id")).toInt(-1) == id)
            {
                removed = true;
                continue;
            }
            next.append(v);
        }
        if (removed)
        {
            auto ids=doc.root.value("entityIdWatermarks").toObject();
            ids[collection]=std::max(id,ids.value(collection).toInt(-1));
            doc.root["entityIdWatermarks"]=ids;
            setCollection(doc, collection, next);
            if (collection == QLatin1String("bodies"))
                doc.bodyPartBindings.remove(id);
        }
        return removed;
    }

    int MxNextMotionBridge::autoCreateBodiesFromAssembly(
        const MxGeo::MxAssemblyDocument& assembly,
        MotionOcc::NativeMotionDocument& doc,
        bool groupByTopSubAssembly,
        bool autoFixLowestOrFirstHousing,
        QStringList* outLog)
    {
        ensureInitializedDocument(doc);

        // 记录已被绑定的装配叶子节点，避免重复建体
        QSet<int> boundParts;
        for (auto it = doc.bodyPartBindings.cbegin(); it != doc.bodyPartBindings.cend(); ++it)
        {
            for (int pid : it.value())
                boundParts.insert(pid);
        }

        struct CandidateGroup
        {
            QString name;
            QVector<int> leafNodeIds;
            bool suggestFixed = false;
        };
        std::vector<CandidateGroup> groups;

        const auto collectLeaves = [&](auto&& self, uint32_t nid, QVector<int>& outLeaves) -> void {
            const auto* nd = assembly.node(nid);
            if (!nd || !nd->visible)
                return;
            if (!nd->isSubAssembly)
            {
                if (!boundParts.contains(static_cast<int>(nid)))
                    outLeaves.push_back(static_cast<int>(nid));
                return;
            }
            for (uint32_t cid : nd->childIds)
                self(self, cid, outLeaves);
        };

        const auto* rootNode = assembly.node(assembly.rootNodeId());
        if (!rootNode)
            return 0;

        if (groupByTopSubAssembly)
        {
            for (uint32_t cid : rootNode->childIds)
            {
                const auto* nd = assembly.node(cid);
                if (!nd || !nd->visible)
                    continue;
                QVector<int> leaves;
                collectLeaves(collectLeaves, cid, leaves);
                if (!leaves.empty())
                    groups.push_back({nd->name, leaves, false});
            }
        }
        else
        {
            for (const auto& nd : assembly.nodes())
            {
                if (nd.isSubAssembly || !nd.visible || boundParts.contains(static_cast<int>(nd.nodeId)))
                    continue;
                groups.push_back({nd.name, QVector<int>{static_cast<int>(nd.nodeId)}, false});
            }
        }

        if (groups.empty())
            return 0;

        bool alreadyHasFixed = false;
        for (const auto& v : doc.collection(QStringLiteral("bodies")))
        {
            if (v.toObject().value(QStringLiteral("isFixed")).toBool(false))
            {
                alreadyHasFixed = true;
                break;
            }
        }

        if (autoFixLowestOrFirstHousing && !alreadyHasFixed)
        {
            int fixedIdx = -1;
            for (std::size_t i = 0; i < groups.size(); ++i)
            {
                const QString& n = groups[i].name;
                if (n.contains(QStringLiteral("机架")) || n.contains(QStringLiteral("底座")) ||
                    n.contains(QStringLiteral("箱体")) || n.contains(QStringLiteral("法兰")) ||
                    n.contains(QStringLiteral("支座")) || n.contains(QStringLiteral("固定")) ||
                    n.contains(QStringLiteral("Base"), Qt::CaseInsensitive) ||
                    n.contains(QStringLiteral("Ground"), Qt::CaseInsensitive) ||
                    n.contains(QStringLiteral("Housing"), Qt::CaseInsensitive))
                {
                    fixedIdx = static_cast<int>(i);
                    break;
                }
            }
            if (fixedIdx < 0)
                fixedIdx = 0;
            groups[static_cast<std::size_t>(fixedIdx)].suggestFixed = true;
        }

        int createdCount = 0;
        for (const auto& g : groups)
        {
            double massKg = 0.0;
            MotionOcc::Vector3d comMm{0.0, 0.0, 0.0};
            std::array<double, 6> inertiaKgMm2{1.0, 1.0, 1.0, 0.0, 0.0, 0.0};
            if (!computeCombinedPartsMassInertia(assembly, g.leafNodeIds, 0.0, massKg, comMm, inertiaKgMm2))
                continue;

            const int bodyId = allocateEntityId(doc, QStringLiteral("bodies"));
            QJsonArray inertiaArr;
            for (double v : inertiaKgMm2)
                inertiaArr.append(v);

            QJsonObject row{
                {QStringLiteral("id"), bodyId},
                {QStringLiteral("name"), g.name},
                {QStringLiteral("enabled"), true},
                {QStringLiteral("isFixed"), g.suggestFixed},
                {QStringLiteral("useCustomMass"), false},
                {QStringLiteral("isCustomMassProps"), false},
                {QStringLiteral("mass"), massKg},
                {QStringLiteral("centerOfMass"), makeVec3Obj(comMm[0], comMm[1], comMm[2])},
                {QStringLiteral("inertia"), inertiaArr},
                {QStringLiteral("inertiaConvention"), QStringLiteral("tensor")}
            };
            upsertEntity(doc, QStringLiteral("bodies"), row);
            doc.bodyPartBindings[bodyId] = g.leafNodeIds;
            ++createdCount;

            if (outLog)
            {
                outLog->push_back(QStringLiteral("生成运动体 %1 · %2：质量 %3 kg，质心 %4, %5, %6 mm")
                    .arg(g.name, g.suggestFixed ? QStringLiteral("固定机架") : QStringLiteral("活动构件"))
                    .arg(massKg, 0, 'f', 4)
                    .arg(comMm[0], 0, 'f', 2).arg(comMm[1], 0, 'f', 2).arg(comMm[2], 0, 'f', 2));
            }
        }
        return createdCount;
    }

    MxNextMotionBridge::CadDirectMotionSyncSummary MxNextMotionBridge::syncImportedCadToMotionDocument(
        const MxGeo::MxAssemblyDocument& assembly,
        MotionOcc::NativeMotionDocument& doc,
        bool fallbackTopologicalJoints,
        QStringList* outLog)
    {
        CadDirectMotionSyncSummary sum;
        const auto& rep = assembly.lastCadImportReport();
        sum.detectedCadSystem = rep.detectedCadSystem;

        // 重置为干净初始化的多体文档，按 CAD 部件层级、名称、材料与约束重建多体拓扑
        doc = MotionOcc::NativeMotionDocument{};
        ensureInitializedDocument(doc);

        struct LeafEntry
        {
            const MxGeo::AssemblyNode* node = nullptr;
            QString subAsmName;
            QString hierarchyPath;
            bool isGround = false;
        };
        std::vector<LeafEntry> leaves;
        for (const auto& nd : assembly.nodes())
        {
            if (nd.isSubAssembly || nd.protoId == 0)
                continue;

            QStringList chain;
            QString directParentName;
            uint32_t curParent = nd.parentNodeId;
            while (curParent != 0)
            {
                const auto* pn = assembly.node(curParent);
                if (!pn) break;
                if (directParentName.isEmpty() && pn->nodeId != assembly.rootNodeId())
                    directParentName = pn->name;
                chain.prepend(pn->name);
                curParent = pn->parentNodeId;
            }
            chain.push_back(nd.name);

            LeafEntry le;
            le.node = &nd;
            le.subAsmName = directParentName;
            le.hierarchyPath = chain.join(QLatin1Char('/'));
            le.isGround = nd.cadGrounded;
            leaves.push_back(std::move(le));
        }

        if (leaves.empty())
            return sum;

        bool anyExplicitGround = false;
        for (const auto& le : leaves)
        {
            if (le.isGround) { anyExplicitGround = true; break; }
        }
        if (!anyExplicitGround)
        {
            int fixedIdx = -1;
            for (std::size_t i = 0; i < leaves.size(); ++i)
            {
                const QString& n = leaves[i].node->name;
                if (n.contains(QStringLiteral("机架")) || n.contains(QStringLiteral("底座")) ||
                    n.contains(QStringLiteral("箱体")) || n.contains(QStringLiteral("壳体")) ||
                    n.contains(QStringLiteral("法兰")) || n.contains(QStringLiteral("支座")) ||
                    n.contains(QStringLiteral("固定")) ||
                    n.contains(QStringLiteral("Base"), Qt::CaseInsensitive) ||
                    n.contains(QStringLiteral("Ground"), Qt::CaseInsensitive) ||
                    n.contains(QStringLiteral("Frame"), Qt::CaseInsensitive) ||
                    n.contains(QStringLiteral("Housing"), Qt::CaseInsensitive))
                {
                    fixedIdx = static_cast<int>(i);
                    break;
                }
            }
            if (fixedIdx < 0)
                fixedIdx = 0;
            leaves[static_cast<std::size_t>(fixedIdx)].isGround = true;
        }

        std::unordered_map<uint32_t, int> nodeToBodyId;
        QHash<QString, int> matNameToId;

        for (const auto& le : leaves)
        {
            const auto& nd = *le.node;
            QVector<int> partVec{static_cast<int>(nd.nodeId)};
            double massKg = 0.0;
            MotionOcc::Vector3d comMm{0.0, 0.0, 0.0};
            std::array<double, 6> inertiaKgMm2{1.0, 1.0, 1.0, 0.0, 0.0, 0.0};
            if (!computeCombinedPartsMassInertia(assembly, partVec, nd.material.densityKgPerMm3, massKg, comMm, inertiaKgMm2))
                continue;

            int matId = -1;
            const QString matKey = QStringLiteral("%1|%2|%3")
                .arg(nd.material.name)
                .arg(nd.material.densityKgPerMm3, 0, 'g', 6)
                .arg(nd.material.youngModulusMPa, 0, 'f', 1);
            if (matNameToId.contains(matKey))
            {
                matId = matNameToId.value(matKey);
            }
            else
            {
                matId = allocateEntityId(doc, QStringLiteral("materials"));
                QJsonObject matEntity{
                    {QStringLiteral("id"),           matId},
                    {QStringLiteral("name"),         nd.material.name},
                    {QStringLiteral("density"),      nd.material.densityKgPerMm3},
                    {QStringLiteral("youngModulus"), nd.material.youngModulusMPa},
                    {QStringLiteral("poissonRatio"), nd.material.poissonRatio}
                };
                upsertEntity(doc, QStringLiteral("materials"), matEntity);
                matNameToId.insert(matKey, matId);
            }

            const int bodyId = allocateEntityId(doc, QStringLiteral("bodies"));
            QJsonArray inertiaArr;
            for (double iv : inertiaKgMm2)
                inertiaArr.append(iv);

            QJsonObject matObj{
                {QStringLiteral("name"),         nd.material.name},
                {QStringLiteral("density"),      nd.material.densityKgPerMm3},
                {QStringLiteral("youngModulus"), nd.material.youngModulusMPa},
                {QStringLiteral("poissonRatio"), nd.material.poissonRatio}
            };

            QJsonObject row{
                {QStringLiteral("id"),                 bodyId},
                {QStringLiteral("name"),               nd.name},
                {QStringLiteral("enabled"),            true},
                {QStringLiteral("isFixed"),            le.isGround},
                {QStringLiteral("useCustomMass"),      false},
                {QStringLiteral("isCustomMassProps"),  false},
                {QStringLiteral("mass"),               massKg},
                {QStringLiteral("centerOfMass"),       makeVec3Obj(comMm[0], comMm[1], comMm[2])},
                {QStringLiteral("inertia"),            inertiaArr},
                {QStringLiteral("inertiaConvention"),  QStringLiteral("tensor")},
                {QStringLiteral("geoEntityIds"),       QJsonArray{static_cast<int>(nd.nodeId)}},
                {QStringLiteral("geoEntityNames"),     QJsonArray{nd.name}},
                {QStringLiteral("cadParentNodeId"),    static_cast<int>(nd.parentNodeId)},
                {QStringLiteral("cadSubAssemblyName"), le.subAsmName},
                {QStringLiteral("cadHierarchyPath"),   le.hierarchyPath},
                {QStringLiteral("materialId"),         matId},
                {QStringLiteral("materialName"),       nd.material.name},
                {QStringLiteral("density"),            nd.material.densityKgPerMm3},
                {QStringLiteral("youngModulus"),       nd.material.youngModulusMPa},
                {QStringLiteral("poissonRatio"),       nd.material.poissonRatio},
                {QStringLiteral("material"),           matObj}
            };
            upsertEntity(doc, QStringLiteral("bodies"), row);
            doc.bodyPartBindings[bodyId] = partVec;
            nodeToBodyId[nd.nodeId] = bodyId;
            ++sum.createdBodies;
            if (le.isGround)
                ++sum.fixedGroundBodies;
            if (nd.material.fromCadExplicit)
                ++sum.appliedExplicitMaterials;

            if (outLog)
            {
                outLog->push_back(QStringLiteral("导入 CAD 运动体 %1 · 层级 %2 · 材料 %3 · 质量 %4 kg")
                    .arg(nd.name, le.hierarchyPath, nd.material.name)
                    .arg(massKg, 0, 'f', 4));
            }
        }

        // 将 CAD 中的显式装配约束 / STEP AP242 运动副直接映射为多体运动副或齿轮耦合副
        std::vector<int> createdRevoluteJointIds;
        for (const auto& jc : rep.jointConstraints)
        {
            auto itA = nodeToBodyId.find(jc.actionNodeId);
            if (itA == nodeToBodyId.end())
                continue;
            int bodyA = itA->second;
            int bodyB = 0;
            if (jc.baseNodeId != 0)
            {
                auto itB = nodeToBodyId.find(jc.baseNodeId);
                if (itB == nodeToBodyId.end())
                    continue;
                bodyB = itB->second;
            }
            else
            {
                // 查找首个固定机架体作为大地参考体
                for (const auto& bv : doc.collection(QStringLiteral("bodies")))
                {
                    if (bv.toObject().value(QStringLiteral("isFixed")).toBool(false))
                    {
                        bodyB = bv.toObject().value(QStringLiteral("id")).toInt(0);
                        break;
                    }
                }
            }
            if (bodyA == bodyB)
                continue;

            const bool fixedA = doc.entity(QStringLiteral("bodies"), bodyA).value(QStringLiteral("isFixed")).toBool(false);
            const bool fixedB = doc.entity(QStringLiteral("bodies"), bodyB).value(QStringLiteral("isFixed")).toBool(false);
            if (fixedA && fixedB)
                continue;
            if (fixedA && !fixedB)
                std::swap(bodyA, bodyB);

            if (jc.motionJointType == QLatin1String("Gear"))
            {
                // 齿轮副优先关联两个活动构件已有的旋转副
                int revA = -1, revB = -1;
                for (const auto& jv : doc.collection(QStringLiteral("joints")))
                {
                    const auto jo = jv.toObject();
                    const QString jt = jo.value(QStringLiteral("jointType")).toString();
                    if (jt != QLatin1String("Revolute") && jt != QLatin1String("Cylindrical"))
                        continue;
                    const int actId = jo.value(QStringLiteral("actionBodyId")).toInt(-1);
                    if (actId == bodyA && revA < 0) revA = jo.value(QStringLiteral("id")).toInt(-1);
                    if (actId == bodyB && revB < 0) revB = jo.value(QStringLiteral("id")).toInt(-1);
                }
                if (revA >= 0 && revB >= 0)
                {
                    const int gid = allocateEntityId(doc, QStringLiteral("gearCouplings"));
                    QJsonObject gRow{
                        {QStringLiteral("id"),       gid},
                        {QStringLiteral("name"),     jc.name},
                        {QStringLiteral("enabled"),  true},
                        {QStringLiteral("jointAId"), revA},
                        {QStringLiteral("jointBId"), revB},
                        {QStringLiteral("ratio"),    std::abs(jc.pitchOrRatio) > 1e-6 ? jc.pitchOrRatio : 1.0}
                    };
                    upsertEntity(doc, QStringLiteral("gearCouplings"), gRow);
                    ++sum.createdGearCouplings;
                }
                continue;
            }

            const int jid = allocateEntityId(doc, QStringLiteral("joints"));
            QJsonObject jRow{
                {QStringLiteral("id"),           jid},
                {QStringLiteral("name"),         jc.name},
                {QStringLiteral("enabled"),      true},
                {QStringLiteral("jointType"),    jc.motionJointType},
                {QStringLiteral("actionBodyId"), bodyA},
                {QStringLiteral("baseBodyId"),   bodyB},
                {QStringLiteral("origin"),       makeVec3Obj(jc.worldOrigin.x(), jc.worldOrigin.y(), jc.worldOrigin.z())},
                {QStringLiteral("axis"),         makeVec3Obj(jc.worldAxis.x(), jc.worldAxis.y(), jc.worldAxis.z())}
            };
            if (jc.motionJointType == QLatin1String("Screw"))
                jRow[QStringLiteral("pitch")] = (std::abs(jc.pitchOrRatio) > 1e-6 ? jc.pitchOrRatio : 2.0);

            upsertEntity(doc, QStringLiteral("joints"), jRow);
            if (jc.motionJointType == QLatin1String("Revolute"))
                createdRevoluteJointIds.push_back(jid);
            ++sum.createdExplicitJoints;

            if (outLog)
            {
                outLog->push_back(QStringLiteral("导入 CAD 装配约束 %1 -> 多体运动副 %2")
                    .arg(jc.name, jc.motionJointType));
            }
        }

        // 若 CAD 交换文件未携带显式约束实体且含多部件配合面，自动提取同轴配合生成旋转副
        if (sum.createdExplicitJoints == 0 && fallbackTopologicalJoints && sum.createdBodies >= 2)
        {
            sum.createdInferredJoints = autoCreateCoaxialJoints(assembly, doc, QStringLiteral("Revolute"), outLog);
        }

        return sum;
    }

    int MxNextMotionBridge::autoCreateCoaxialJoints(
        const MxGeo::MxAssemblyDocument& assembly,
        MotionOcc::NativeMotionDocument& doc,
        const QString& defaultJointType,
        QStringList* outLog)
    {
        ensureInitializedDocument(doc);

        std::unordered_map<uint32_t, int> nodeToBody;
        std::unordered_map<int, bool> bodyFixed;
        for (const auto& v : doc.collection(QStringLiteral("bodies")))
        {
            const auto b = v.toObject();
            const int bid = b.value(QStringLiteral("id")).toInt(-1);
            bodyFixed[bid] = b.value(QStringLiteral("isFixed")).toBool(false);
            for (int pid : doc.bodyPartBindings.value(bid))
            {
                if (pid > 0)
                    nodeToBody[static_cast<uint32_t>(pid)] = bid;
            }
        }

        const auto candidates = assembly.scanCoaxialJointCandidates(0.0f);
        std::set<std::pair<int, int>> connectedPairs;
        for (const auto& v : doc.collection(QStringLiteral("joints")))
        {
            const auto j = v.toObject();
            const int a = j.value(QStringLiteral("actionBodyId")).toInt(-1);
            const int b = j.value(QStringLiteral("baseBodyId")).toInt(-1);
            connectedPairs.insert(std::minmax(a, b));
        }

        int created = 0;
        for (const auto& cand : candidates)
        {
            auto itA = nodeToBody.find(cand.nodeA);
            auto itB = nodeToBody.find(cand.nodeB);
            if (itA == nodeToBody.end() || itB == nodeToBody.end())
                continue;
            int bodyA = itA->second;
            int bodyB = itB->second;
            if (bodyA == bodyB)
                continue;
            if (bodyFixed[bodyA] && bodyFixed[bodyB])
                continue;
            // 确保 actionBody 为活动体（若其中一个为固定机架，固定机架作为 baseBody）
            if (bodyFixed[bodyA] && !bodyFixed[bodyB])
                std::swap(bodyA, bodyB);

            const auto pairKey = std::minmax(bodyA, bodyB);
            if (!connectedPairs.insert(pairKey).second)
                continue;

            const int jid = allocateEntityId(doc, QStringLiteral("joints"));
            const QString bNameA = doc.entity(QStringLiteral("bodies"), bodyA).value(QStringLiteral("name")).toString();
            const QString bNameB = doc.entity(QStringLiteral("bodies"), bodyB).value(QStringLiteral("name")).toString();
            const QString jName = QStringLiteral("同轴%1_%2").arg(
                defaultJointType == QLatin1String("Cylindrical") ? QStringLiteral("柱面副") : QStringLiteral("旋转副"))
                .arg(jid + 1);

            QJsonObject jRow{
                {QStringLiteral("id"), jid},
                {QStringLiteral("name"), jName},
                {QStringLiteral("enabled"), true},
                {QStringLiteral("jointType"), defaultJointType},
                {QStringLiteral("actionBodyId"), bodyA},
                {QStringLiteral("baseBodyId"), bodyB},
                {QStringLiteral("origin"), makeVec3Obj(cand.worldOrigin.x(), cand.worldOrigin.y(), cand.worldOrigin.z())},
                {QStringLiteral("axis"), makeVec3Obj(cand.worldAxis.x(), cand.worldAxis.y(), cand.worldAxis.z())}
            };
            upsertEntity(doc, QStringLiteral("joints"), jRow);
            ++created;

            if (outLog)
            {
                outLog->push_back(QStringLiteral("智能生成 %1 · %2：%3 <-> %4 @ %5, %6, %7 mm")
                    .arg(defaultJointType, jName, bNameA, bNameB)
                    .arg(cand.worldOrigin.x(), 0, 'f', 2)
                    .arg(cand.worldOrigin.y(), 0, 'f', 2)
                    .arg(cand.worldOrigin.z(), 0, 'f', 2));
            }
        }
        return created;
    }

    MxNextMotionBridge::SmartJointPickSeed MxNextMotionBridge::resolvePickToMotionSeed(
        const MxGeo::MxAssemblyDocument& assembly,
        const MotionOcc::NativeMotionDocument& doc,
        const MxGeo::SmartPickHit& hit)
    {
        SmartJointPickSeed seed;
        if (!hit.isValid())
            return seed;

        seed.valid = true;
        seed.nodeId = hit.instanceNodeId;
        seed.originMm = hit.worldHitPoint;
        seed.axisDir = (hit.hasAnalyticInference && hit.worldFeature.axis.lengthSquared() > 1.0e-6f)
            ? hit.worldFeature.axis.normalized()
            : QVector3D(0.0f, 0.0f, 1.0f);

        for (auto it = doc.bodyPartBindings.cbegin(); it != doc.bodyPartBindings.cend(); ++it)
        {
            if (it.value().contains(static_cast<int>(hit.instanceNodeId)))
            {
                seed.bodyId = it.key();
                break;
            }
        }

        if (hit.hasAnalyticInference && hit.worldFeature.hasInferredAxis())
        {
            seed.originMm = hit.snappedWorldCenter;
            seed.axisDir = hit.worldFeature.axis.normalized();
            seed.summary = QStringLiteral("已捕捉解析圆孔轴心 %1, %2, %3 mm · R=%4 mm")
                .arg(seed.originMm.x(), 0, 'f', 2)
                .arg(seed.originMm.y(), 0, 'f', 2)
                .arg(seed.originMm.z(), 0, 'f', 2)
                .arg(hit.worldFeature.radius, 0, 'f', 2);
            return seed;
        }

        seed.summary = QStringLiteral("已拾取参考点 %1, %2, %3 mm")
            .arg(seed.originMm.x(), 0, 'f', 2)
            .arg(seed.originMm.y(), 0, 'f', 2)
            .arg(seed.originMm.z(), 0, 'f', 2);
        return seed;
    }

    MxNextMotionBridge::SmartPulleyPickSeed MxNextMotionBridge::resolvePickToPulleySeed(
        const MxGeo::MxAssemblyDocument& assembly,
        const MotionOcc::NativeMotionDocument& doc,
        const MxGeo::SmartPickHit& hit)
    {
        SmartPulleyPickSeed seed;
        if (!hit.isValid())
            return seed;

        seed.nodeId = hit.instanceNodeId;
        for (auto it = doc.bodyPartBindings.cbegin(); it != doc.bodyPartBindings.cend(); ++it)
        {
            if (it.value().contains(static_cast<int>(hit.instanceNodeId)))
            {
                seed.bodyId = it.key();
                break;
            }
        }

        if (!hit.hasAnalyticInference)
            return seed;

        const auto kind = hit.worldFeature.kind;
        QVector3D axis = hit.worldFeature.axis.lengthSquared() > 1.0e-8f
            ? hit.worldFeature.axis.normalized()
            : QVector3D(0.0f, 0.0f, 1.0f);

        if (kind == MxGeo::AnalyticFeatureMeta::FeatureKind::Cylinder
            || kind == MxGeo::AnalyticFeatureMeta::FeatureKind::CircleEdge)
        {
            seed.valid = (hit.worldFeature.radius > 0.1f);
            seed.centerMm = hit.snappedWorldCenter;
            seed.axisDir = axis;
            seed.radiusMm = std::max(0.5, static_cast<double>(hit.worldFeature.radius));
            seed.featureKind = (kind == MxGeo::AnalyticFeatureMeta::FeatureKind::CircleEdge)
                ? QStringLiteral("CircleEdge")
                : QStringLiteral("Cylinder");
        }
        else if (kind == MxGeo::AnalyticFeatureMeta::FeatureKind::Torus)
        {
            double effectiveRadius = static_cast<double>(hit.worldFeature.radius);
            const auto* nd = assembly.node(hit.instanceNodeId);
            const auto* pr = nd ? assembly.prototype(nd->protoId) : nullptr;
            if (pr && hit.topoKind == MxGeo::TopoKind::Face
                && hit.subShapeIndex >= 1
                && hit.subShapeIndex <= static_cast<uint32_t>(pr->faceMap.Extent()))
            {
                try
                {
                    const TopoDS_Face face = TopoDS::Face(pr->faceMap(static_cast<int>(hit.subShapeIndex)));
                    BRepAdaptor_Surface surf(face, true);
                    if (surf.GetType() == GeomAbs_Torus)
                    {
                        const gp_Torus tor = surf.Torus();
                        const double majorR = tor.MajorRadius();
                        const double minorR = tor.MinorRadius();
                        const QVector3D rel = hit.worldHitPoint - hit.worldFeature.origin;
                        const double hitRadial = (rel - axis * QVector3D::dotProduct(rel, axis)).length();
                        effectiveRadius = (hitRadial < majorR && majorR > minorR + 0.5)
                            ? (majorR - minorR)
                            : majorR;
                    }
                }
                catch (...) {}
            }
            seed.valid = (effectiveRadius > 0.1);
            seed.centerMm = hit.worldFeature.origin;
            seed.axisDir = axis;
            seed.radiusMm = std::max(0.5, effectiveRadius);
            seed.featureKind = QStringLiteral("Torus");
        }
        else if (kind == MxGeo::AnalyticFeatureMeta::FeatureKind::Cone)
        {
            const QVector3D rel = hit.worldHitPoint - hit.worldFeature.origin;
            const float axialProj = QVector3D::dotProduct(rel, axis);
            const QVector3D projCenter = hit.worldFeature.origin + axis * axialProj;
            const double radialDist = static_cast<double>((hit.worldHitPoint - projCenter).length());
            seed.valid = (radialDist > 0.1);
            seed.centerMm = projCenter;
            seed.axisDir = axis;
            seed.radiusMm = std::max(0.5, radialDist);
            seed.featureKind = QStringLiteral("Cone");
        }

        if (seed.valid)
        {
            seed.summary = QStringLiteral("已识别解析滑轮[%1] · 体ID=%2 · 中心(%3,%4,%5) · R=%6 mm")
                .arg(seed.featureKind)
                .arg(seed.bodyId)
                .arg(seed.centerMm.x(), 0, 'f', 1)
                .arg(seed.centerMm.y(), 0, 'f', 1)
                .arg(seed.centerMm.z(), 0, 'f', 1)
                .arg(seed.radiusMm, 0, 'f', 2);
        }
        return seed;
    }

    bool MxNextMotionBridge::extractCableWaypointsFromPickedEdge(
        const MxGeo::MxAssemblyDocument& assembly,
        const MotionOcc::NativeMotionDocument& doc,
        const MxGeo::SmartPickHit& hit,
        int sampleCount,
        std::vector<QVector3D>& outPointsWorldMm,
        int* outBodyId,
        QString* outSummary,
        std::vector<std::array<double,3>>* preciseWorldMm)
    {
        outPointsWorldMm.clear();
        if (preciseWorldMm) preciseWorldMm->clear();
        if (outBodyId) *outBodyId = -1;
        if (!hit.isValid() || hit.topoKind != MxGeo::TopoKind::Edge)
        {
            if (outSummary) *outSummary = QStringLiteral("请先在三维视口中拾取有效的实体几何边线。");
            return false;
        }

        int resolvedBodyId = -1;
        for (auto it = doc.bodyPartBindings.cbegin(); it != doc.bodyPartBindings.cend(); ++it)
        {
            if (it.value().contains(static_cast<int>(hit.instanceNodeId)))
            {
                resolvedBodyId = it.key();
                break;
            }
        }
        if (outBodyId) *outBodyId = resolvedBodyId;

        const auto* nd = assembly.node(hit.instanceNodeId);
        const auto* pr = nd ? assembly.prototype(nd->protoId) : nullptr;
        if (!nd || !pr || hit.subShapeIndex < 1 || hit.subShapeIndex > static_cast<uint32_t>(pr->edgeMap.Extent()))
        {
            if (outSummary) *outSummary = QStringLiteral("所选几何边线索引超出部件原型边界范围。");
            return false;
        }

        const TopoDS_Edge edge = TopoDS::Edge(pr->edgeMap(static_cast<int>(hit.subShapeIndex)));
        if (BRep_Tool::Degenerated(edge))
        {
            if (outSummary) *outSummary = QStringLiteral("所选边线为退化边，无法提取有效线缆路径。");
            return false;
        }

        try
        {
            BRepAdaptor_Curve crv(edge);
            const double f = crv.FirstParameter();
            const double l = crv.LastParameter();
            if (!std::isfinite(f) || !std::isfinite(l) || std::abs(l - f) <= 1.0e-12)
            {
                if (outSummary) *outSummary = QStringLiteral("所选几何边参数域无效。");
                return false;
            }
            const double totalLen = GCPnts_AbscissaPoint::Length(crv, f, l);
            if (!std::isfinite(totalLen) || totalLen <= 0.1)
            {
                if (outSummary) *outSummary = QStringLiteral("请选择长度大于 0.1 mm 的开口边。");
                return false;
            }

            using namespace MotionOcc::CableEdge;
            const int count = std::clamp(sampleCount,minSamples,maxSamples);
            GCPnts_UniformAbscissa ua(crv,count,f,l);
            if (!ua.IsDone() || ua.NbPoints()!=count) {
                if (outSummary) *outSummary=QStringLiteral("边线无法按弧长取点，请重新选择。");
                return false;
            }
            // 仅取安装位姿，不带爆炸显示。坐标在写回和重验前保持双精度。
            const QMatrix4x4 W=assembly.effectiveWorldMatrix(hit.instanceNodeId,0.0f);
            MotionOcc::CableEdge::Path points;
            points.reserve(count);
            for (int i=1;i<=count;++i) {
                const auto p=crv.Value(i==1?f:i==count?l:ua.Parameter(i));
                MotionOcc::CableEdge::Point xyz;
                for (int k=0;k<3;++k) xyz[k]=W(k,0)*p.X()+W(k,1)*p.Y()+W(k,2)*p.Z()+W(k,3);
                points.push_back(xyz);
            }
            const auto issue=MotionOcc::CableEdge::validate(points,count);
            if (!issue.isEmpty()) {
                if (outSummary) *outSummary=issue;
                return false;
            }
            for (const auto& xyz:points)
                outPointsWorldMm.emplace_back(float(xyz[0]),float(xyz[1]),float(xyz[2]));
            if (preciseWorldMm) *preciseWorldMm=points;
            if (outSummary) *outSummary=QStringLiteral("沿边线等弧长取 %1 点，边长 %2 mm").arg(count).arg(totalLen,0,'g',8);
            return outPointsWorldMm.size() >= 2;
        }
        catch (...)
        {
            if (outSummary) *outSummary = QStringLiteral("提取 CAD 边线离散采样点时发生拓扑异常。");
            return false;
        }
    }

    bool MxNextMotionBridge::prepareMotionInput(
        const MxGeo::MxAssemblyDocument& assembly,
        std::unordered_map<uint32_t, MxMesh::PartMeshData>& inOutProtoMeshes,
        const MotionOcc::NativeMotionDocument& doc,
        int scenarioId,
        MotionOcc::NativeMotionInput& outInput,
        QString& outError,
        const std::function<void(const QString&)>& log,
        std::unordered_map<uint32_t, MxMesh::PartMeshData>* inOutInstanceMeshes,
        const std::unordered_set<uint32_t>* protoMeshExcludedNodes)
    {
        try
        {
            QStringList issues;
            if (!MotionOcc::validateNativeMotionDocument(doc, issues))
            {
                outError = issues.join(QLatin1Char('\n'));
                return false;
            }

            int targetScenarioId = scenarioId;
            if (targetScenarioId < 0)
            {
                const auto scArr = doc.collection(QStringLiteral("scenarios"));
                if (scArr.isEmpty())
                {
                    outError = QStringLiteral("当前文档未定义任何求解方案。");
                    return false;
                }
                targetScenarioId = scArr.first().toObject().value(QStringLiteral("id")).toInt(0);
            }

            MotionOcc::NativeMotionDocument workingDoc = doc;
            if(!MotionOcc::applyParameterImports(workingDoc,doc.collection("electroImports"),outError)) return false;
            if(!MotionOcc::prepareActiveConstraints(workingDoc,outError)) return false;

            const QJsonObject scObj = workingDoc.entity(QStringLiteral("scenarios"), targetScenarioId);
            if (scObj.isEmpty())
            {
                outError = QStringLiteral("未找到 ID=%1 的求解方案。").arg(targetScenarioId);
                return false;
            }

            MotionOcc::NativeMotionInput next;
            next.document = workingDoc;
            next.scenario.id = targetScenarioId;
            next.scenario.name = scObj.value(QStringLiteral("name")).toString(QStringLiteral("求解方案"));
            next.scenario.duration = scObj.value(QStringLiteral("endTime")).toDouble(1.0);
            next.scenario.step = scObj.value(QStringLiteral("stepSize")).toDouble(0.01);
            const auto gravMmS2 = readVec3(scObj.value(QStringLiteral("gravity")), {0.0, 0.0, -9806.65});
            for (int d = 0; d < 3; ++d)
                next.scenario.gravityMS2[static_cast<std::size_t>(d)] = gravMmS2[static_cast<std::size_t>(d)] * 0.001;

            if (!(next.scenario.duration > 0.0) || !(next.scenario.step > 0.0))
            {
                outError = QStringLiteral("求解时长与步长必须大于 0。");
                return false;
            }

            auto geometry = std::make_shared<MotionOcc::NativeMotionGeometry>();
            std::map<int, MotionOcc::Vector3d> bodyCenters;
            std::set<int> fixedBodyIds;
            const QString autoDocConvention = detectDocumentAutoInertiaConvention(workingDoc);

            // 1. 准备全部运动体精确质量属性（兼容正定义惯性积 products 自动翻转、JSON 物理属性保真与 MNF 回退）
            for (const auto& bv : workingDoc.collection(QStringLiteral("bodies")))
            {
                const QJsonObject bObj = bv.toObject();
                MotionOcc::PreparedBody pb;
                pb.body.id = bObj.value(QStringLiteral("id")).toInt(-1);
                pb.body.name = bObj.value(QStringLiteral("name")).toString();
                pb.body.fixed = bObj.value(QStringLiteral("isFixed")).toBool(false);
                if (pb.body.fixed)
                    fixedBodyIds.insert(pb.body.id);
                const QVector<int> boundParts = workingDoc.bodyPartBindings.value(pb.body.id);
                pb.body.partId = boundParts.value(0, -1);

                pb.properties.massKg = bObj.value(QStringLiteral("mass")).toDouble(0.0);
                pb.properties.centerMm = readVec3(bObj.value(QStringLiteral("centerOfMass")));
                const QJsonArray inerArr = bObj.value(QStringLiteral("inertia")).toArray();
                bool needGeometry = (inerArr.size() != 6);
                if (!needGeometry)
                {
                    for (int i = 0; i < 6; ++i)
                        pb.properties.inertiaKgM2[static_cast<std::size_t>(i)] = inerArr[i].toDouble() * 1.0e-6;
                    needGeometry = (pb.properties.inertiaKgM2[0] <= 0.0 ||
                                    pb.properties.inertiaKgM2[1] <= 0.0 ||
                                    pb.properties.inertiaKgM2[2] <= 0.0);
                }

                if (!needGeometry)
                {
                    QString rawConv = bObj.value(QStringLiteral("inertiaConvention")).toString(QStringLiteral("auto")).trimmed();
                    if (rawConv.isEmpty())
                        rawConv = QStringLiteral("auto");
                    QString convention = (rawConv == QLatin1String("auto")) ? autoDocConvention : rawConv;

                    const bool okAsTensor = isValidInertiaTensor(
                        pb.properties.inertiaKgM2[0], pb.properties.inertiaKgM2[1], pb.properties.inertiaKgM2[2],
                        pb.properties.inertiaKgM2[3], pb.properties.inertiaKgM2[4], pb.properties.inertiaKgM2[5], 1.0e-6);
                    const bool okAsProducts = isValidInertiaTensor(
                        pb.properties.inertiaKgM2[0], pb.properties.inertiaKgM2[1], pb.properties.inertiaKgM2[2],
                        -pb.properties.inertiaKgM2[3], -pb.properties.inertiaKgM2[4], -pb.properties.inertiaKgM2[5], 1.0e-6);

                    if (convention != QLatin1String("products") && !okAsTensor && okAsProducts)
                        convention = QStringLiteral("products");
                    else if (convention == QLatin1String("products") && !okAsProducts && okAsTensor)
                        convention = QStringLiteral("tensor");

                    if (convention == QLatin1String("products"))
                    {
                        for (int i = 3; i < 6; ++i)
                            pb.properties.inertiaKgM2[static_cast<std::size_t>(i)] = -pb.properties.inertiaKgM2[static_cast<std::size_t>(i)];
                    }
                    if (!isPositiveDefiniteInertia(pb.properties.inertiaKgM2))
                        needGeometry = true;
                }

                if ((needGeometry || pb.properties.massKg <= 0.0) && !pb.body.fixed)
                {
                    double overrideDensity = bObj.value(QStringLiteral("density")).toDouble(0.0);
                    if (overrideDensity <= 0.0 && bObj.contains(QStringLiteral("materialId")))
                    {
                        overrideDensity = workingDoc.entity(QStringLiteral("materials"),
                                                            bObj.value(QStringLiteral("materialId")).toInt(-1))
                                              .value(QStringLiteral("density")).toDouble(0.0);
                    }

                    double geoMass = 0.0;
                    MotionOcc::Vector3d geoCom{};
                    std::array<double, 6> geoInerMm2{};
                    if (!boundParts.isEmpty() &&
                        computeCombinedPartsMassInertia(assembly, boundParts, overrideDensity, geoMass, geoCom, geoInerMm2))
                    {
                        const double ratio = (pb.properties.massKg > 0.0) ? (pb.properties.massKg / geoMass) : 1.0;
                        if (pb.properties.massKg <= 0.0)
                            pb.properties.massKg = geoMass;
                        if (needGeometry)
                        {
                            pb.properties.centerMm = geoCom;
                            for (int i = 0; i < 6; ++i)
                                pb.properties.inertiaKgM2[static_cast<std::size_t>(i)] = geoInerMm2[static_cast<std::size_t>(i)] * ratio * 1.0e-6;
                        }
                    }
                    else
                    {
                        tryReadMnfBodyProperties(workingDoc, pb.body.id, pb.properties);
                    }
                }

                if (!pb.body.fixed)
                {
                    if (pb.properties.massKg <= 0.0 || !isPositiveDefiniteInertia(pb.properties.inertiaKgM2))
                    {
                        outError = QStringLiteral("活动运动体 %1 · 编号 %2 缺少有效的正定质量与转动惯量，请绑定几何部件、绑定 MNF 或输入自定义质量惯量")
                            .arg(pb.body.name).arg(pb.body.id);
                        return false;
                    }
                }
                else
                {
                    // 无几何部件的纯固定机架体同样保证严格正定质量惯量，防止自动柔性体 MINRES 质量预处理奇异
                    if (pb.properties.massKg <= 0.0)
                        pb.properties.massKg = 1.0;
                    if (!isPositiveDefiniteInertia(pb.properties.inertiaKgM2))
                        pb.properties.inertiaKgM2 = {1.0e-3, 1.0e-3, 1.0e-3, 0.0, 0.0, 0.0};
                }

                pb.body.massKg = pb.properties.massKg;
                bodyCenters[pb.body.id] = pb.properties.centerMm;
                next.bodies.push_back(pb);
            }

            QMap<int,QVector3D> centers;
            for (const auto& entry:bodyCenters) {
                const auto& c=entry.second;
                centers.insert(entry.first,QVector3D(float(c[0]),float(c[1]),float(c[2])));
            }
            const auto linkErrors=refreshMotionCadLinks(assembly,workingDoc,true,&centers);
            if (!linkErrors.isEmpty()) {
                outError=linkErrors.join(QLatin1Char('\n'));
                return false;
            }
            next.document=workingDoc;

            // 2. 为接触对与高阶曲线/曲面副按需提取享元三角网格与 OCCT 弧长曲率采样
            MotionOcc::captureCableParts(*geometry,workingDoc,bodyCenters,
                [&assembly](int part,const MotionOcc::Vector3d& center) {
                    return buildWeldedMeshFromAssemblyNodes(assembly,QVector<int>{part},center);
                },[&assembly](int part) {
                    const auto* node=assembly.node(static_cast<uint32_t>(part));
                    return node?node->name:QString();
                });
            auto ensureContactBodyMesh = [&](int bodyId, const ContactFacetOptions& opts) -> const MotionOcc::NativeTriangleMesh& {
                auto it = geometry->bodyMeshes.find(bodyId);
                if (it != geometry->bodyMeshes.end())
                    return it->second;
                const auto cIt = bodyCenters.find(bodyId);
                const MotionOcc::Vector3d center = (cIt != bodyCenters.end()) ? cIt->second : MotionOcc::Vector3d{0, 0, 0};
                return geometry->bodyMeshes.emplace(
                    bodyId,
                    buildWeldedMeshFromAssemblyNodes(
                        assembly, workingDoc.bodyPartBindings.value(bodyId), center,
                        nullptr, &opts, bodyId, &geometry->diagnostics)).first->second;
            };

            for (const auto& cv : workingDoc.collection(QStringLiteral("contacts")))
            {
                const QJsonObject cObj = cv.toObject();
                if (!cObj.value(QStringLiteral("enabled")).toBool(true) || cObj.contains(QStringLiteral("analyticContact")))
                    continue;
                const int aId = cObj.value(QStringLiteral("actionBodyId")).toInt(-1);
                const int bId = cObj.value(QStringLiteral("baseBodyId")).toInt(-1);
                const QString geomMode = cObj.value(QStringLiteral("geometryMode")).toString(QStringLiteral("Auto"));
                const bool forceConvex = (geomMode == QLatin1String("ConvexHull"));

                if (aId >= 0)
                {
                    ContactFacetOptions aOpts;
                    aOpts.isContactMesh = true;
                    aOpts.isConvex = forceConvex;
                    aOpts.isStatic = (fixedBodyIds.count(aId) != 0);
                    aOpts.distanceToleranceMm = cObj.value(QStringLiteral("actionDistanceTolerance")).toDouble(0.0);
                    aOpts.angleToleranceDeg = cObj.value(QStringLiteral("angleTolerance")).toDouble(0.0);
                    ensureContactBodyMesh(aId, aOpts);
                }
                if (bId >= 0)
                {
                    ContactFacetOptions bOpts;
                    bOpts.isContactMesh = true;
                    bOpts.isConvex = forceConvex;
                    bOpts.isStatic = (fixedBodyIds.count(bId) != 0);
                    bOpts.distanceToleranceMm = cObj.value(QStringLiteral("baseDistanceTolerance")).toDouble(0.0);
                    bOpts.angleToleranceDeg = cObj.value(QStringLiteral("angleTolerance")).toDouble(0.0);
                    ensureContactBodyMesh(bId, bOpts);
                }
            }

            // 线缆可单独接触三维表面，无需为目标体另外创建刚体接触对。
            for (const auto& v : workingDoc.collection("flexibleCables")) {
                const auto cable = v.toObject();
                if (!cable.value("enabled").toBool(true) || !cable.value("contactEnabled").toBool(false)) continue;
                for (const auto& entry : bodyCenters) {
                    const int id = entry.first;
                    if (workingDoc.bodyPartBindings.value(id).isEmpty() || !MotionOcc::cableUsesContactBody(cable, id)) continue;
                    ensureContactBodyMesh(id, ContactFacetOptions{});
                }
            }

            for (const auto& jv : workingDoc.collection(QStringLiteral("joints")))
            {
                const QJsonObject jObj = jv.toObject();
                const QString jType = jObj.value(QStringLiteral("jointType")).toString();
                const int jId = jObj.value(QStringLiteral("id")).toInt(-1);
                const int aId = jObj.value(QStringLiteral("actionBodyId")).toInt(-1);
                const int bId = jObj.value(QStringLiteral("baseBodyId")).toInt(-1);
                if (jId < 0)
                    continue;
                const auto jointOrigin = readVec3(jObj.value(QStringLiteral("origin")));

                if (jType == QLatin1String("PointOnSurface"))
                {
                    if (!bodyCenters.count(bId))
                    {
                        outError = QStringLiteral("点在面上副 #%1 未指定有效基本体。").arg(jId);
                        return false;
                    }
                    const auto bParts = workingDoc.bodyPartBindings.value(bId);
                    const auto bCenter = bodyCenters.at(bId);
                    const QJsonArray faceArr = jObj.value(QStringLiteral("surfaceFaceIds")).toArray();
                    std::set<std::pair<uint32_t, uint32_t>> filterSet;
                    if (!faceArr.isEmpty())
                    {
                        std::map<std::pair<uint32_t, uint32_t>, int> globalFaceNum;
                        int runF = 0;
                        for (const auto& nd : assembly.nodes())
                        {
                            if (nd.isSubAssembly || nd.protoId == 0) continue;
                            if (const auto* pr = assembly.prototype(nd.protoId))
                            {
                                for (uint32_t fi = 1; fi <= static_cast<uint32_t>(pr->faceMap.Extent()); ++fi)
                                    globalFaceNum[{nd.nodeId, fi}] = ++runF;
                            }
                        }
                        for (const auto& fv : faceArr)
                        {
                            const int reqF = fv.toInt(-1);
                            for (int pid : bParts)
                            {
                                if (pid <= 0) continue;
                                const uint32_t nid = static_cast<uint32_t>(pid);
                                const auto* nd = assembly.node(nid);
                                const auto* pr = nd ? assembly.prototype(nd->protoId) : nullptr;
                                if (!pr) continue;
                                for (uint32_t fi = 1; fi <= static_cast<uint32_t>(pr->faceMap.Extent()); ++fi)
                                {
                                    if (globalFaceNum[{nid, fi}] == reqF || (bParts.size() == 1 && static_cast<int>(fi) == reqF))
                                        filterSet.insert({nid, fi});
                                }
                            }
                        }
                        if (!filterSet.empty())
                        {
                            const auto testMesh = buildWeldedMeshFromAssemblyNodes(assembly, bParts, bCenter, &filterSet);
                            if (testMesh.triangles.empty() || pointToMeshDistance(jointOrigin, bCenter, testMesh) > 0.5)
                                filterSet.clear();
                        }
                        if (filterSet.empty())
                        {
                            double bestDist = 0.5;
                            std::size_t bestTris = 0;
                            std::pair<uint32_t, uint32_t> bestFace{0, 0};
                            for (int pid : bParts)
                            {
                                if (pid <= 0) continue;
                                const uint32_t nid = static_cast<uint32_t>(pid);
                                const auto* nd = assembly.node(nid);
                                const auto* pr = nd ? assembly.prototype(nd->protoId) : nullptr;
                                if (!pr) continue;
                                for (uint32_t fi = 1; fi <= static_cast<uint32_t>(pr->faceMap.Extent()); ++fi)
                                {
                                    const std::set<std::pair<uint32_t, uint32_t>> single{{nid, fi}};
                                    const auto candMesh = buildWeldedMeshFromAssemblyNodes(assembly, bParts, bCenter, &single);
                                    if (candMesh.triangles.empty()) continue;
                                    const double d = pointToMeshDistance(jointOrigin, bCenter, candMesh);
                                    if (d < bestDist - 1.0e-4 || (std::abs(d - bestDist) <= 1.0e-4 && candMesh.triangles.size() > bestTris))
                                    {
                                        bestDist = d;
                                        bestTris = candMesh.triangles.size();
                                        bestFace = {nid, fi};
                                    }
                                }
                            }
                            if (bestFace.first != 0)
                                filterSet.insert(bestFace);
                        }
                    }
                    geometry->joints[jId].surface = buildWeldedMeshFromAssemblyNodes(
                        assembly, bParts, bCenter, filterSet.empty() ? nullptr : &filterSet);
                }
                else if (jType == QLatin1String("PointOnCurve"))
                {
                    if (!bodyCenters.count(bId))
                    {
                        outError = QStringLiteral("点在线上副 #%1 未指定有效基本体。").arg(jId);
                        return false;
                    }
                    double lenJ = 0.0;
                    std::vector<Eigen::Vector3d> polyJ;
                    if (!buildJointCurveFromAssembly(
                            assembly, workingDoc.bodyPartBindings.value(bId),
                            jObj.value(QStringLiteral("curveEdgeIds")).toArray(),
                            bodyCenters.at(bId), jointOrigin,
                            geometry->joints[jId].curveJ, lenJ, polyJ, outError))
                    {
                        return false;
                    }
                }
                else if (jType == QLatin1String("CurveOnCurve"))
                {
                    if (!bodyCenters.count(aId) || !bodyCenters.count(bId))
                    {
                        outError = QStringLiteral("线在线上副 #%1 未指定有效的动作体和基本体。").arg(jId);
                        return false;
                    }
                    double lenI = 0.0, lenJ = 0.0;
                    std::vector<Eigen::Vector3d> polyI, polyJ;
                    auto& jGeo = geometry->joints[jId];
                    if (!buildJointCurveFromAssembly(
                            assembly, workingDoc.bodyPartBindings.value(aId),
                            jObj.value(QStringLiteral("curveIEdgeIds")).toArray(),
                            bodyCenters.at(aId), jointOrigin,
                            jGeo.curveI, lenI, polyI, outError))
                    {
                        return false;
                    }
                    if (!buildJointCurveFromAssembly(
                            assembly, workingDoc.bodyPartBindings.value(bId),
                            jObj.value(QStringLiteral("curveJEdgeIds")).toArray(),
                            bodyCenters.at(bId), jointOrigin,
                            jGeo.curveJ, lenJ, polyJ, outError))
                    {
                        return false;
                    }
                    const double distIJ = polylineToPolylineDistance(polyI, polyJ);
                    if (distIJ > 0.25)
                    {
                        outError = QStringLiteral("线在线上副 #%1 的两条接触轮廓线初始距离为 %2 mm，超过贴合容差 0.25 mm。")
                            .arg(jId).arg(distIJ, 0, 'g', 6);
                        return false;
                    }
                }
            }

            // 3. 准备自动柔性体：优先支持内嵌 mesh / 外部 meshFile + 显式 attachGroups / Independent 独立接口，无显式体网格时直连自研 MxMeshEngine
            std::set<int> flexTargetBodyIds;
            for (const auto& fv : workingDoc.collection(QStringLiteral("autoFlexBodies")))
            {
                const QJsonObject fObj = fv.toObject();
                if (!fObj.value(QStringLiteral("enabled")).toBool(true))
                    continue;

                MotionOcc::NativeFlexGeometry flex;
                flex.id = fObj.value(QStringLiteral("id")).toInt(-1);
                flex.bodyId = fObj.value(QStringLiteral("targetBodyId")).toInt(-1);
                flex.definition = fObj;

                if (!flexTargetBodyIds.insert(flex.bodyId).second)
                {
                    outError = QStringLiteral("同一运动体编号 %1 不能重复启用多个自动柔性体").arg(flex.bodyId);
                    return false;
                }

                QJsonObject mat = fObj.value(QStringLiteral("material")).toObject();
                if (mat.isEmpty() && fObj.contains(QStringLiteral("materialId")))
                    mat = workingDoc.entity(QStringLiteral("materials"), fObj.value(QStringLiteral("materialId")).toInt(-1));
                if (mat.isEmpty())
                {
                    // 自动继承所属运动体由 CAD 模型导入的真实材料物性（弹性模量 / 泊松比 / 密度）
                    const QJsonObject bodyEntity = workingDoc.entity(QStringLiteral("bodies"), flex.bodyId);
                    if (bodyEntity.value(QStringLiteral("material")).isObject())
                        mat = bodyEntity.value(QStringLiteral("material")).toObject();
                    else
                    {
                        const QVector<int> boundParts = doc.bodyPartBindings.value(flex.bodyId);
                        if (!boundParts.isEmpty())
                        {
                            if (const auto* nd = assembly.node(static_cast<uint32_t>(boundParts.first())))
                            {
                                if (nd->material.fromCadExplicit)
                                {
                                    mat = QJsonObject{
                                        {QStringLiteral("youngModulus"), nd->material.youngModulusMPa},
                                        {QStringLiteral("poissonRatio"), nd->material.poissonRatio},
                                        {QStringLiteral("density"),      nd->material.densityKgPerMm3}
                                    };
                                }
                            }
                        }
                    }
                }
                const double youngMPa = mat.value(QStringLiteral("youngModulus")).toDouble(206000.0);
                flex.youngModulus = youngMPa * 1000.0; // mN/mm^2
                flex.poissonRatio = mat.value(QStringLiteral("poissonRatio")).toDouble(0.30);
                flex.density      = mat.value(QStringLiteral("density")).toDouble(7.85e-6); // kg/mm^3
                if (!std::isfinite(flex.youngModulus) || !std::isfinite(flex.density) || !std::isfinite(flex.poissonRatio)
                    || !(flex.youngModulus > 0.0) || !(flex.density > 0.0) || flex.poissonRatio <= -1.0 || flex.poissonRatio >= 0.5)
                {
                    outError = QStringLiteral("自动柔性体 %1 材料参数无效").arg(fObj.value(QStringLiteral("name")).toString());
                    return false;
                }

                std::map<int, int> globalToLocal;
                std::vector<std::pair<int, int>> partFlexNodeRanges;
                const QJsonObject embeddedMesh = fObj.value(QStringLiteral("mesh")).toObject();
                const QString meshFileRef = fObj.value(QStringLiteral("meshFile")).toString().trimmed();
                const bool generatedOnTheFlyCadMesh = meshFileRef.isEmpty() && embeddedMesh.isEmpty();

                const auto plan=MotionOcc::planFlexInterfaces(workingDoc,fObj);
                if (!plan.error.isEmpty()) {
                    outError=QStringLiteral("柔性体「%1」%2").arg(fObj["name"].toString(),plan.error);
                    return false;
                }
                geometry->diagnostics.append(plan.diagnostics);
                std::vector<MotionOcc::Vector3d> jointPts;
                if (!plan.ports.isEmpty()) {
                    for (const auto& c:plan.centers) jointPts.push_back({c.x(),c.y(),c.z()});
                } else {
                    for (const auto& j : plan.attachments) {
                        if (j.suggestedGroup<=int(jointPts.size())) continue;
                        jointPts.push_back({j.point.x(),j.point.y(),j.point.z()});
                    }
                }

                if (!meshFileRef.isEmpty())
                {
                    MotionOcc::FemMesh parsed;
                    QString meshErr;
                    const QString fullMeshPath = workingDoc.assetPath(meshFileRef);
                    if (!MotionOcc::readNetgenMesh(fullMeshPath, MotionOcc::MeshKind::Volume, parsed, meshErr))
                    {
                        outError = meshErr;
                        return false;
                    }
                    for (const auto& node : parsed.nodes)
                        flex.nodes.insert(flex.nodes.end(), node.begin(), node.end());
                    for (const auto& tet : parsed.tetrahedra)
                        for (auto idx : tet)
                            flex.tetrahedra.push_back(static_cast<int>(idx));
                }
                else if (!embeddedMesh.value(QStringLiteral("nodes")).toArray().isEmpty() &&
                         !embeddedMesh.value(QStringLiteral("tetrahedra")).toArray().isEmpty())
                {
                    for (const auto& nv : embeddedMesh.value(QStringLiteral("nodes")).toArray())
                    {
                        const auto p = readVec3(nv);
                        flex.nodes.insert(flex.nodes.end(), {p[0], p[1], p[2]});
                    }
                    for (const auto& tv : embeddedMesh.value(QStringLiteral("tetrahedra")).toArray())
                    {
                        const QJsonArray indices = tv.toArray();
                        if (indices.size() != 4)
                        {
                            outError = QStringLiteral("自动柔性体 %1 内嵌体网格必须使用四节点四面体")
                                .arg(fObj.value(QStringLiteral("name")).toString());
                            return false;
                        }
                        for (const auto& iv : indices)
                            flex.tetrahedra.push_back(iv.toInt(-1));
                    }
                    const QJsonArray nodeIdsArr = embeddedMesh.value(QStringLiteral("nodeIds")).toArray();
                    for (int i = 0; i < nodeIdsArr.size(); ++i)
                        globalToLocal[nodeIdsArr[i].toInt(-1)] = i;
                }
                else
                {
                    const QVector<int> boundParts = doc.bodyPartBindings.value(flex.bodyId);
                    if (boundParts.isEmpty())
                    {
                        outError = QStringLiteral("自动柔性体 %1 关联的运动体未绑定几何部件且未提供体网格")
                            .arg(fObj.value(QStringLiteral("name")).toString());
                        return false;
                    }

                    int validBoundPartCount = 0;
                    for (int rawPid : boundParts)
                    {
                        if (rawPid <= 0)
                            continue;
                        const auto* nd = assembly.node(static_cast<uint32_t>(rawPid));
                        if (nd && !nd->isSubAssembly && assembly.prototype(nd->protoId))
                            ++validBoundPartCount;
                    }
                    // 控制单柔性体自由网格坐标数 n = 3 * nFreeNodes <= 1200，保证走稠密广义特征值精确求解（~1e-14 残差，<50 ms）
                    constexpr int kTargetMaxFlexNodes = 380;
                    const int perPartNodeBudget = std::max(48, kTargetMaxFlexNodes / std::max(1, validBoundPartCount));

                    auto countTetUsedNodes = [](const MxMesh::PartMeshData& mesh) -> int {
                        const int nCnt = static_cast<int>(mesh.nodes.size());
                        if (nCnt <= 0 || mesh.tets.empty())
                            return 0;
                        std::vector<uint8_t> used(static_cast<std::size_t>(nCnt), 0);
                        int usedCnt = 0;
                        for (const auto& tet : mesh.tets)
                        {
                            for (int c = 0; c < 4; ++c)
                            {
                                const int idx = static_cast<int>(tet.nodes[c]) - 1;
                                if (idx >= 0 && idx < nCnt && mesh.nodes[static_cast<std::size_t>(idx)].topoDim != 4 &&
                                    !used[static_cast<std::size_t>(idx)])
                                {
                                    used[static_cast<std::size_t>(idx)] = 1;
                                    ++usedCnt;
                                }
                            }
                        }
                        return usedCnt;
                    };

                    // 汇总或现场调用 MxMeshEngine 生成四面体体网格（世界参考坐标 mm）
                    for (int rawPid : boundParts)
                    {
                        if (rawPid <= 0)
                            continue;
                        const uint32_t nid = static_cast<uint32_t>(rawPid);
                        const auto* nd = assembly.node(nid);
                        if (!nd || nd->isSubAssembly)
                            continue;
                        const auto* proto = assembly.prototype(nd->protoId);
                        if (!proto)
                            continue;

                        MxMesh::PartMeshData localModalMesh;
                        const MxMesh::PartMeshData* pmPtr = nullptr;

                        const MxMesh::PartMeshData* cachedMesh = MxMesh::resolveNodeMesh(
                            nid, nd->protoId, inOutInstanceMeshes, &inOutProtoMeshes, protoMeshExcludedNodes);
                        if (cachedMesh && !cachedMesh->tets.empty())
                        {
                            const int cachedUsed = countTetUsedNodes(*cachedMesh);
                            if (cachedUsed > 0 && cachedUsed <= perPartNodeBudget)
                                pmPtr = cachedMesh;
                        }

                        if (!pmPtr)
                        {
                            MxMesh::MeshSizingConfig mOpts;
                            const double diag = std::max(6.0, static_cast<double>(proto->localBounds.diagonal()));
                            const bool highTopoPart = (proto->faceMeta.size() > 32);
                            double reqSize = fObj.value(QStringLiteral("elementSize")).toDouble(0.0);
                            if (reqSize <= 0.0)
                                reqSize = fObj.value(QStringLiteral("meshSize")).toDouble(0.0);
                            const double autoFloor = diag * (highTopoPart ? 0.17 : 0.13);
                            const double rawMax = (reqSize > 0.0)
                                ? std::max(reqSize, autoFloor)
                                : std::max(autoFloor, highTopoPart ? 3.5 : 2.4);
                            mOpts.globalMaxSizeMm = std::max(1.2, std::min(rawMax, diag * 0.42));
                            mOpts.globalMinSizeMm = std::max(1.0, std::min(mOpts.globalMaxSizeMm * (highTopoPart ? 0.72 : 0.58), diag * 0.25));
                            mOpts.curvatureAngleDeg = highTopoPart ? 40.0 : 30.0;
                            mOpts.growthRate        = 1.45;
                            mOpts.generateVolumeTetMesh = true;
                            mOpts.optimizeRcmNumbering = true;
                            mOpts.elementOrder = MxMesh::MeshElementOrder::LinearFirstOrder;

                            if (log)
                            {
                                log(QStringLiteral("  正在为柔性体 %1 内存剖分四面体网格 · 步长 %2 mm")
                                    .arg(nd->name).arg(mOpts.globalMaxSizeMm, 0, 'f', 2));
                            }

                            QString meshErr;
                            if (!MxMesh::MxMeshEngine::generatePrototypeMesh(*proto, mOpts, localModalMesh, meshErr) ||
                                localModalMesh.tets.empty())
                            {
                                outError = QStringLiteral("自动柔性体 %1 体网格剖分失败：%2").arg(nd->name, meshErr);
                                return false;
                            }

                            for (int retry = 0; retry < 2; ++retry)
                            {
                                const int usedCnt = countTetUsedNodes(localModalMesh);
                                if (usedCnt <= perPartNodeBudget)
                                    break;
                                const double ratio = static_cast<double>(usedCnt) / static_cast<double>(std::max(16, perPartNodeBudget));
                                const double scale = std::max(1.42, std::cbrt(ratio) * 1.22);
                                const double nextMax = std::min(diag * 0.85, mOpts.globalMaxSizeMm * scale);
                                if (nextMax <= mOpts.globalMaxSizeMm * 1.05 && mOpts.curvatureAngleDeg >= 58.0)
                                    break;
                                mOpts.globalMaxSizeMm   = nextMax;
                                mOpts.globalMinSizeMm   = std::max(1.2, mOpts.globalMaxSizeMm * 0.82);
                                mOpts.curvatureAngleDeg = std::min(62.0, mOpts.curvatureAngleDeg + 14.0);

                                MxMesh::PartMeshData coarseCandidate;
                                QString retryErr;
                                if (MxMesh::MxMeshEngine::generatePrototypeMesh(*proto, mOpts, coarseCandidate, retryErr) &&
                                    !coarseCandidate.tets.empty())
                                {
                                    localModalMesh = std::move(coarseCandidate);
                                }
                                else
                                {
                                    break;
                                }
                            }

                            if (inOutInstanceMeshes)
                            {
                                auto itInst = inOutInstanceMeshes->find(nid);
                                if (itInst == inOutInstanceMeshes->end() || itInst->second.tets.empty())
                                {
                                    itInst = inOutInstanceMeshes->emplace(nid, localModalMesh).first;
                                    pmPtr = &itInst->second;
                                }
                                else
                                {
                                    pmPtr = &localModalMesh;
                                }
                            }
                            else
                            {
                                pmPtr = &localModalMesh;
                            }
                        }

                        const MxMesh::PartMeshData& pm = *pmPtr;
                        const QMatrix4x4 worldMat = assembly.effectiveWorldMatrix(nid, 0.0f);
                        const int pmNodeCount = static_cast<int>(pm.nodes.size());
                        std::vector<uint8_t> usedByTet(static_cast<std::size_t>(pmNodeCount), 0);
                        for (const auto& tet : pm.tets)
                        {
                            for (int c = 0; c < 4; ++c)
                            {
                                const int idx = static_cast<int>(tet.nodes[c]) - 1;
                                if (idx >= 0 && idx < pmNodeCount)
                                    usedByTet[static_cast<std::size_t>(idx)] = 1;
                            }
                        }

                        const int partStartFlexIdx = static_cast<int>(flex.nodes.size() / 3);
                        std::vector<int> meshIdxToFlexIdx(static_cast<std::size_t>(pmNodeCount), -1);
                        for (int ni = 0; ni < pmNodeCount; ++ni)
                        {
                            const auto& v = pm.nodes[static_cast<std::size_t>(ni)];
                            if (v.topoDim == 4 || !usedByTet[static_cast<std::size_t>(ni)])
                                continue;
                            meshIdxToFlexIdx[static_cast<std::size_t>(ni)] = static_cast<int>(flex.nodes.size() / 3);
                            const QVector3D wp = worldMat.map(v.pos);
                            flex.nodes.push_back(static_cast<double>(wp.x()));
                            flex.nodes.push_back(static_cast<double>(wp.y()));
                            flex.nodes.push_back(static_cast<double>(wp.z()));
                        }
                        const int partEndFlexIdx = static_cast<int>(flex.nodes.size() / 3);
                        if (partEndFlexIdx > partStartFlexIdx)
                            partFlexNodeRanges.emplace_back(partStartFlexIdx, partEndFlexIdx);
                        for (const auto& tet : pm.tets)
                        {
                            const int i0 = static_cast<int>(tet.nodes[0]) - 1;
                            const int i1 = static_cast<int>(tet.nodes[1]) - 1;
                            const int i2 = static_cast<int>(tet.nodes[2]) - 1;
                            const int i3 = static_cast<int>(tet.nodes[3]) - 1;
                            if (i0 >= 0 && i1 >= 0 && i2 >= 0 && i3 >= 0 &&
                                i0 < pmNodeCount && i1 < pmNodeCount && i2 < pmNodeCount && i3 < pmNodeCount)
                            {
                                const int f0 = meshIdxToFlexIdx[static_cast<std::size_t>(i0)];
                                const int f1 = meshIdxToFlexIdx[static_cast<std::size_t>(i1)];
                                const int f2 = meshIdxToFlexIdx[static_cast<std::size_t>(i2)];
                                const int f3 = meshIdxToFlexIdx[static_cast<std::size_t>(i3)];
                                if (f0 >= 0 && f1 >= 0 && f2 >= 0 && f3 >= 0)
                                {
                                    flex.tetrahedra.push_back(f0);
                                    flex.tetrahedra.push_back(f1);
                                    flex.tetrahedra.push_back(f2);
                                    flex.tetrahedra.push_back(f3);
                                }
                            }
                        }
                    }

                    // 清理现场剖分体网格中的极扁狭长四面体、铰接微孤耳与冗余微圆角短边，确保自由度 n <= 1200 且 K_ff 严格良态正定
                    const int rawNodeCnt = static_cast<int>(flex.nodes.size() / 3);
                    const std::size_t rawTetCnt = flex.tetrahedra.size() / 4;
                    if (rawNodeCnt >= 4 && rawTetCnt >= 1)
                    {
                        auto signedVol6Pts = [](const Eigen::Vector3d& p0,
                                                const Eigen::Vector3d& p1,
                                                const Eigen::Vector3d& p2,
                                                const Eigen::Vector3d& p3) -> double {
                            return ((p1 - p0).cross(p2 - p0)).dot(p3 - p0);
                        };
                        auto meanRatioPts = [](const Eigen::Vector3d& p0,
                                               const Eigen::Vector3d& p1,
                                               const Eigen::Vector3d& p2,
                                               const Eigen::Vector3d& p3,
                                               double posVol6) -> double {
                            if (posVol6 <= 0.0)
                                return 0.0;
                            const double sumL2 =
                                (p1 - p0).squaredNorm() + (p2 - p0).squaredNorm() + (p3 - p0).squaredNorm() +
                                (p2 - p1).squaredNorm() + (p3 - p1).squaredNorm() + (p3 - p2).squaredNorm();
                            if (sumL2 <= 1.0e-24)
                                return 0.0;
                            return 12.0 * std::pow(0.5 * posVol6, 2.0 / 3.0) / sumL2;
                        };

                        std::vector<Eigen::Vector3d> workPts(static_cast<std::size_t>(rawNodeCnt));
                        for (int i = 0; i < rawNodeCnt; ++i)
                        {
                            workPts[static_cast<std::size_t>(i)] = Eigen::Vector3d(
                                flex.nodes[3 * static_cast<std::size_t>(i) + 0],
                                flex.nodes[3 * static_cast<std::size_t>(i) + 1],
                                flex.nodes[3 * static_cast<std::size_t>(i) + 2]);
                        }

                        double maxV6 = 0.0;
                        std::vector<std::array<int, 4>> workTets;
                        workTets.reserve(rawTetCnt);
                        std::vector<double> absVols;
                        absVols.reserve(rawTetCnt);
                        std::vector<double> etas;
                        etas.reserve(rawTetCnt);

                        for (std::size_t t = 0; t < rawTetCnt; ++t)
                        {
                            int a = flex.tetrahedra[4 * t + 0];
                            int b = flex.tetrahedra[4 * t + 1];
                            int c = flex.tetrahedra[4 * t + 2];
                            int d = flex.tetrahedra[4 * t + 3];
                            if (a < 0 || b < 0 || c < 0 || d < 0 ||
                                a >= rawNodeCnt || b >= rawNodeCnt || c >= rawNodeCnt || d >= rawNodeCnt)
                                continue;
                            if (a == b || a == c || a == d || b == c || b == d || c == d)
                                continue;
                            double sv6 = signedVol6Pts(
                                workPts[static_cast<std::size_t>(a)],
                                workPts[static_cast<std::size_t>(b)],
                                workPts[static_cast<std::size_t>(c)],
                                workPts[static_cast<std::size_t>(d)]);
                            if (sv6 < 0.0)
                            {
                                std::swap(b, c);
                                sv6 = -sv6;
                            }
                            if (sv6 <= 0.0 || !std::isfinite(sv6))
                                continue;
                            const double eta = meanRatioPts(
                                workPts[static_cast<std::size_t>(a)],
                                workPts[static_cast<std::size_t>(b)],
                                workPts[static_cast<std::size_t>(c)],
                                workPts[static_cast<std::size_t>(d)],
                                sv6);
                            maxV6 = std::max(maxV6, sv6);
                            workTets.push_back({a, b, c, d});
                            absVols.push_back(sv6);
                            etas.push_back(eta);
                        }

                        if (maxV6 > 0.0 && !workTets.empty())
                        {
                            const double minAllowedV6 = maxV6 * 1.0e-5;
                            std::vector<std::array<int, 4>> filteredTets;
                            filteredTets.reserve(workTets.size());
                            for (std::size_t t = 0; t < workTets.size(); ++t)
                            {
                                if (absVols[t] > minAllowedV6 && etas[t] >= 0.012)
                                    filteredTets.push_back(workTets[t]);
                            }
                            if (filteredTets.size() < std::min<std::size_t>(4, workTets.size()))
                            {
                                filteredTets.clear();
                                for (std::size_t t = 0; t < workTets.size(); ++t)
                                {
                                    if (absVols[t] > maxV6 * 1.0e-6)
                                        filteredTets.push_back(workTets[t]);
                                }
                            }
                            if (!filteredTets.empty())
                                workTets = std::move(filteredTets);

                            // 剔除仅靠单点/单边铰接于主体的微小孤立表面碎块（<=2 个四面体且体积不足主连通块 0.5%）
                            auto pruneHingedMicroEars = [&](std::vector<std::array<int, 4>>& tetsVec) {
                                const int mCnt = static_cast<int>(tetsVec.size());
                                if (mCnt <= 16)
                                    return;
                                std::vector<int> uf(static_cast<std::size_t>(mCnt));
                                for (int i = 0; i < mCnt; ++i)
                                    uf[static_cast<std::size_t>(i)] = i;
                                auto findRoot = [&](int x) {
                                    int r = x;
                                    while (uf[static_cast<std::size_t>(r)] != r)
                                        r = uf[static_cast<std::size_t>(r)];
                                    while (uf[static_cast<std::size_t>(x)] != r)
                                    {
                                        const int nx = uf[static_cast<std::size_t>(x)];
                                        uf[static_cast<std::size_t>(x)] = r;
                                        x = nx;
                                    }
                                    return r;
                                };
                                std::map<std::array<int, 3>, int> faceOwner;
                                static constexpr int kFaceTri[4][3] = {{0, 1, 2}, {0, 1, 3}, {0, 2, 3}, {1, 2, 3}};
                                for (int ti = 0; ti < mCnt; ++ti)
                                {
                                    for (int lf = 0; lf < 4; ++lf)
                                    {
                                        std::array<int, 3> fk{
                                            tetsVec[static_cast<std::size_t>(ti)][kFaceTri[lf][0]],
                                            tetsVec[static_cast<std::size_t>(ti)][kFaceTri[lf][1]],
                                            tetsVec[static_cast<std::size_t>(ti)][kFaceTri[lf][2]]};
                                        std::sort(fk.begin(), fk.end());
                                        auto [it, inserted] = faceOwner.emplace(fk, ti);
                                        if (!inserted)
                                        {
                                            const int ra = findRoot(ti), rb = findRoot(it->second);
                                            if (ra != rb)
                                                uf[static_cast<std::size_t>(rb)] = ra;
                                        }
                                    }
                                }
                                std::map<int, int> compTetCount;
                                std::map<int, double> compVol;
                                double maxCompVol = 0.0;
                                for (int ti = 0; ti < mCnt; ++ti)
                                {
                                    const int r = findRoot(ti);
                                    compTetCount[r] += 1;
                                    const auto& tet = tetsVec[static_cast<std::size_t>(ti)];
                                    const double v6 = std::max(0.0, signedVol6Pts(
                                        workPts[static_cast<std::size_t>(tet[0])],
                                        workPts[static_cast<std::size_t>(tet[1])],
                                        workPts[static_cast<std::size_t>(tet[2])],
                                        workPts[static_cast<std::size_t>(tet[3])]));
                                    compVol[r] += v6;
                                    maxCompVol = std::max(maxCompVol, compVol[r]);
                                }
                                if (compTetCount.size() >= 2 && maxCompVol > 0.0)
                                {
                                    std::vector<std::array<int, 4>> kept;
                                    kept.reserve(tetsVec.size());
                                    for (int ti = 0; ti < mCnt; ++ti)
                                    {
                                        const int r = findRoot(ti);
                                        if (compTetCount[r] <= 2 && compVol[r] < maxCompVol * 5.0e-3)
                                            continue;
                                        kept.push_back(tetsVec[static_cast<std::size_t>(ti)]);
                                    }
                                    if (!kept.empty())
                                        tetsVec = std::move(kept);
                                }
                            };
                            pruneHingedMicroEars(workTets);

                            // 若微圆角/孔边 0D 拓扑顶点仍使节点总数 > 385，执行严格保正雅可比与保体积的短边坍缩简化
                            std::vector<uint8_t> nodeAlive(static_cast<std::size_t>(rawNodeCnt), 0);
                            int liveNodes = 0;
                            double totalVol6 = 0.0;
                            for (const auto& tet : workTets)
                            {
                                totalVol6 += std::max(0.0, signedVol6Pts(
                                    workPts[static_cast<std::size_t>(tet[0])],
                                    workPts[static_cast<std::size_t>(tet[1])],
                                    workPts[static_cast<std::size_t>(tet[2])],
                                    workPts[static_cast<std::size_t>(tet[3])]));
                                for (int c = 0; c < 4; ++c)
                                {
                                    if (!nodeAlive[static_cast<std::size_t>(tet[c])])
                                    {
                                        nodeAlive[static_cast<std::size_t>(tet[c])] = 1;
                                        ++liveNodes;
                                    }
                                }
                            }

                            if (liveNodes > 385 && workTets.size() > 24)
                            {
                                std::vector<uint8_t> tetAlive(workTets.size(), 1);
                                std::vector<std::vector<int>> nodeTets(static_cast<std::size_t>(rawNodeCnt));
                                for (int ti = 0; ti < static_cast<int>(workTets.size()); ++ti)
                                {
                                    for (int c = 0; c < 4; ++c)
                                        nodeTets[static_cast<std::size_t>(workTets[static_cast<std::size_t>(ti)][c])].push_back(ti);
                                }

                                // 保护运动副作用点附近最近的耳片节点不被向远处轴杆坍缩，维持铰点局部几何附着精度
                                std::vector<uint8_t> protectedAttachNode(static_cast<std::size_t>(rawNodeCnt), 0);
                                for (const auto& jp : jointPts)
                                {
                                    const Eigen::Vector3d jVec(jp[0], jp[1], jp[2]);
                                    std::vector<std::pair<double, int>> nearNodes;
                                    nearNodes.reserve(static_cast<std::size_t>(liveNodes));
                                    for (int ni = 0; ni < rawNodeCnt; ++ni)
                                    {
                                        if (!nodeAlive[static_cast<std::size_t>(ni)])
                                            continue;
                                        nearNodes.emplace_back((workPts[static_cast<std::size_t>(ni)] - jVec).squaredNorm(), ni);
                                    }
                                    const std::size_t keepK = std::min<std::size_t>(8, nearNodes.size());
                                    if (keepK > 0)
                                    {
                                        std::nth_element(nearNodes.begin(), nearNodes.begin() + static_cast<std::ptrdiff_t>(keepK - 1), nearNodes.end());
                                        for (std::size_t k = 0; k < keepK; ++k)
                                            protectedAttachNode[static_cast<std::size_t>(nearNodes[k].second)] = 1;
                                    }
                                }

                                auto tryCollapseDir = [&](int u, int v, double minEta, double maxRelVolDrift) -> bool {
                                    if (protectedAttachNode[static_cast<std::size_t>(u)])
                                        return false;
                                    double oldLocalVol6 = 0.0;
                                    double newLocalVol6 = 0.0;
                                    int survivingCount = 0;

                                    for (int ti : nodeTets[static_cast<std::size_t>(u)])
                                    {
                                        if (!tetAlive[static_cast<std::size_t>(ti)])
                                            continue;
                                        const auto& tet = workTets[static_cast<std::size_t>(ti)];
                                        oldLocalVol6 += std::max(0.0, signedVol6Pts(
                                            workPts[static_cast<std::size_t>(tet[0])],
                                            workPts[static_cast<std::size_t>(tet[1])],
                                            workPts[static_cast<std::size_t>(tet[2])],
                                            workPts[static_cast<std::size_t>(tet[3])]));

                                        const bool hasV = (tet[0] == v || tet[1] == v || tet[2] == v || tet[3] == v);
                                        if (hasV)
                                            continue;

                                        std::array<int, 4> cand = tet;
                                        for (int c = 0; c < 4; ++c)
                                        {
                                            if (cand[c] == u)
                                                cand[c] = v;
                                        }
                                        const double sv6 = signedVol6Pts(
                                            workPts[static_cast<std::size_t>(cand[0])],
                                            workPts[static_cast<std::size_t>(cand[1])],
                                            workPts[static_cast<std::size_t>(cand[2])],
                                            workPts[static_cast<std::size_t>(cand[3])]);
                                        if (sv6 <= minAllowedV6)
                                            return false;
                                        const double eta = meanRatioPts(
                                            workPts[static_cast<std::size_t>(cand[0])],
                                            workPts[static_cast<std::size_t>(cand[1])],
                                            workPts[static_cast<std::size_t>(cand[2])],
                                            workPts[static_cast<std::size_t>(cand[3])],
                                            sv6);
                                        if (eta < minEta)
                                            return false;

                                        std::array<int, 4> sortedCand = cand;
                                        std::sort(sortedCand.begin(), sortedCand.end());
                                        for (int vjTi : nodeTets[static_cast<std::size_t>(v)])
                                        {
                                            if (!tetAlive[static_cast<std::size_t>(vjTi)] || vjTi == ti)
                                                continue;
                                            std::array<int, 4> sortedExist = workTets[static_cast<std::size_t>(vjTi)];
                                            std::sort(sortedExist.begin(), sortedExist.end());
                                            if (sortedCand == sortedExist)
                                                return false;
                                        }

                                        newLocalVol6 += sv6;
                                        ++survivingCount;
                                    }

                                    int totalAliveTets = 0;
                                    for (uint8_t f : tetAlive)
                                        totalAliveTets += (f ? 1 : 0);
                                    if (survivingCount == 0 && totalAliveTets <= 8)
                                        return false;
                                    if (totalVol6 > 0.0 && std::abs(newLocalVol6 - oldLocalVol6) > totalVol6 * maxRelVolDrift)
                                        return false;

                                    // 提交坍缩 u -> v
                                    for (int ti : nodeTets[static_cast<std::size_t>(u)])
                                    {
                                        if (!tetAlive[static_cast<std::size_t>(ti)])
                                            continue;
                                        auto& tet = workTets[static_cast<std::size_t>(ti)];
                                        if (tet[0] == v || tet[1] == v || tet[2] == v || tet[3] == v)
                                        {
                                            tetAlive[static_cast<std::size_t>(ti)] = 0;
                                        }
                                        else
                                        {
                                            for (int c = 0; c < 4; ++c)
                                            {
                                                if (tet[c] == u)
                                                    tet[c] = v;
                                            }
                                            nodeTets[static_cast<std::size_t>(v)].push_back(ti);
                                        }
                                    }
                                    nodeTets[static_cast<std::size_t>(u)].clear();
                                    nodeAlive[static_cast<std::size_t>(u)] = 0;
                                    --liveNodes;
                                    return true;
                                };

                                for (int pass = 0; pass < 8 && liveNodes > kTargetMaxFlexNodes; ++pass)
                                {
                                    const double minEta = (pass < 5) ? 0.025 : 0.012;
                                    const double maxDrift = (pass < 5) ? 0.015 : 0.045;

                                    struct CandEdge { double len2; int a; int b; };
                                    std::vector<CandEdge> edges;
                                    edges.reserve(workTets.size() * 3);
                                    std::set<std::pair<int, int>> seenEdges;
                                    static constexpr int kTetEdges[6][2] = {{0, 1}, {0, 2}, {0, 3}, {1, 2}, {1, 3}, {2, 3}};
                                    for (std::size_t ti = 0; ti < workTets.size(); ++ti)
                                    {
                                        if (!tetAlive[ti])
                                            continue;
                                        const auto& tet = workTets[ti];
                                        for (int e = 0; e < 6; ++e)
                                        {
                                            int a = tet[kTetEdges[e][0]];
                                            int b = tet[kTetEdges[e][1]];
                                            if (a > b)
                                                std::swap(a, b);
                                            if (a != b && seenEdges.emplace(a, b).second)
                                            {
                                                const double l2 = (workPts[static_cast<std::size_t>(a)] - workPts[static_cast<std::size_t>(b)]).squaredNorm();
                                                edges.push_back({l2, a, b});
                                            }
                                        }
                                    }
                                    std::sort(edges.begin(), edges.end(), [](const CandEdge& x, const CandEdge& y) {
                                        return x.len2 < y.len2;
                                    });

                                    int collapsedInPass = 0;
                                    for (const auto& ce : edges)
                                    {
                                        if (liveNodes <= kTargetMaxFlexNodes)
                                            break;
                                        if (!nodeAlive[static_cast<std::size_t>(ce.a)] || !nodeAlive[static_cast<std::size_t>(ce.b)])
                                            continue;
                                        if (tryCollapseDir(ce.a, ce.b, minEta, maxDrift) ||
                                            tryCollapseDir(ce.b, ce.a, minEta, maxDrift))
                                        {
                                            ++collapsedInPass;
                                        }
                                    }
                                    if (collapsedInPass == 0 && pass >= 5)
                                        break;
                                }

                                std::vector<std::array<int, 4>> aliveTets;
                                aliveTets.reserve(workTets.size());
                                for (std::size_t ti = 0; ti < workTets.size(); ++ti)
                                {
                                    if (tetAlive[ti])
                                        aliveTets.push_back(workTets[ti]);
                                }
                                if (!aliveTets.empty())
                                {
                                    workTets = std::move(aliveTets);
                                    pruneHingedMicroEars(workTets);
                                }
                            }

                            // 紧凑重编号有效节点与四面体连接
                            std::vector<int> oldToNew(static_cast<std::size_t>(rawNodeCnt), -1);
                            std::vector<double> cleanNodes;
                            cleanNodes.reserve(flex.nodes.size());
                            std::vector<int> cleanTets;
                            cleanTets.reserve(workTets.size() * 4);
                            for (const auto& tet : workTets)
                            {
                                int mapped[4];
                                for (int k = 0; k < 4; ++k)
                                {
                                    const int oldIdx = tet[static_cast<std::size_t>(k)];
                                    int& slot = oldToNew[static_cast<std::size_t>(oldIdx)];
                                    if (slot < 0)
                                    {
                                        slot = static_cast<int>(cleanNodes.size() / 3);
                                        cleanNodes.push_back(workPts[static_cast<std::size_t>(oldIdx)].x());
                                        cleanNodes.push_back(workPts[static_cast<std::size_t>(oldIdx)].y());
                                        cleanNodes.push_back(workPts[static_cast<std::size_t>(oldIdx)].z());
                                    }
                                    mapped[k] = slot;
                                }
                                cleanTets.insert(cleanTets.end(), {mapped[0], mapped[1], mapped[2], mapped[3]});
                            }
                            if (!cleanTets.empty())
                            {
                                flex.nodes = std::move(cleanNodes);
                                flex.tetrahedra = std::move(cleanTets);
                            }
                        }
                    }
                    partFlexNodeRanges.clear();
                }

                const int nFlexNodes = static_cast<int>(flex.nodes.size() / 3);
                for (int idx : flex.tetrahedra)
                {
                    if (idx < 0 || idx >= nFlexNodes)
                    {
                        outError = QStringLiteral("自动柔性体 %1 体网格节点索引越界")
                            .arg(fObj.value(QStringLiteral("name")).toString());
                        return false;
                    }
                }

                const bool explicitPatches=!fObj.value("attachGroups").toArray().isEmpty();
                for (const auto& group:fObj.value("attachGroups").toArray()) {
                    if (!group.isArray() || group.toArray().isEmpty()) {
                        outError=QString("自动柔性体「%1」接口节点应逐组填写，不能使用空组或混合节点表。")
                            .arg(fObj.value("name").toString());
                        return false;
                    }
                }
                if (explicitPatches && fObj.value("interfaceMode")=="Independent") {
                    outError=MotionOcc::validateInterfaceNodes(fObj.value("attachGroups").toArray(),flex.nodes);
                    if (!outError.isEmpty()) return false;
                }

                // 优先读取 JSON 显式 attachGroups
                for (const auto& entry : fObj.value(QStringLiteral("attachGroups")).toArray())
                {
                    std::vector<int> group;
                    for (const auto& indexVal : entry.toArray())
                    {
                        const int i = indexVal.toInt(-1);
                        if (i < 0 || i >= nFlexNodes)
                        {
                            outError = QStringLiteral("自动柔性体 %1 附着节点索引 %2 无效")
                                .arg(fObj.value(QStringLiteral("name")).toString()).arg(i);
                            return false;
                        }
                        group.push_back(i);
                    }
                    if (!group.empty())
                        flex.attachGroups.push_back(std::move(group));
                }

                // 读取显式 attachPointPositions / attachPoints
                const QJsonArray attachPosArr = fObj.value(QStringLiteral("attachPointPositions")).toArray();
                if (flex.attachGroups.empty() && !attachPosArr.isEmpty())
                {
                    for (const auto& pv : attachPosArr)
                    {
                        const auto p = readVec3(pv);
                        flex.attachPositions.insert(flex.attachPositions.end(), {p[0], p[1], p[2]});
                    }
                }
                const QJsonArray attachPtsArr = fObj.value(QStringLiteral("attachPoints")).toArray();
                if (flex.attachGroups.empty() && flex.attachPositions.empty() && !attachPtsArr.isEmpty())
                {
                    std::set<int> selected;
                    for (const auto& idVal : attachPtsArr)
                    {
                        const int gid = idVal.toInt(-1);
                        auto found = globalToLocal.find(gid);
                        const int local = (found != globalToLocal.end()) ? found->second : ((gid >= 0 && gid < nFlexNodes) ? gid : -1);
                        if (local >= 0)
                            selected.insert(local);
                    }
                    const double radius = fObj.value(QStringLiteral("connectionRadius")).toDouble(0.0);
                    if (radius > 0.0 && !selected.empty() && selected.size() <= 4)
                    {
                        const auto seeds = selected;
                        for (int c : seeds)
                        {
                            for (int ni = 0; ni < nFlexNodes; ++ni)
                            {
                                const double d = std::hypot(
                                    flex.nodes[3 * static_cast<std::size_t>(ni) + 0] - flex.nodes[3 * static_cast<std::size_t>(c) + 0],
                                    std::hypot(flex.nodes[3 * static_cast<std::size_t>(ni) + 1] - flex.nodes[3 * static_cast<std::size_t>(c) + 1],
                                               flex.nodes[3 * static_cast<std::size_t>(ni) + 2] - flex.nodes[3 * static_cast<std::size_t>(c) + 2]));
                                if (d <= radius)
                                    selected.insert(ni);
                            }
                        }
                    }
                    if (!selected.empty())
                        flex.attachGroups.emplace_back(selected.begin(), selected.end());
                }

                // 解析 Independent（独立多接口）或 SharedBody（共参考系单接口）模式
                const QString ifaceMode = fObj.value(QStringLiteral("interfaceMode")).toString(QStringLiteral("SharedBody"));
                if (ifaceMode != QLatin1String("SharedBody") && ifaceMode != QLatin1String("Independent"))
                {
                    outError = QStringLiteral("自动柔性体 %1 接口模式 %2 无效")
                        .arg(fObj.value(QStringLiteral("name")).toString(), ifaceMode);
                    return false;
                }
                flex.independentInterfaces = (ifaceMode == QLatin1String("Independent"));

                if (flex.attachGroups.empty() && flex.attachPositions.empty() && !jointPts.empty() && nFlexNodes > 0)
                {
                    for (const auto& jp : jointPts)
                        flex.attachPositions.insert(flex.attachPositions.end(), {jp[0], jp[1], jp[2]});
                }
                if (flex.attachGroups.empty() && !flex.attachPositions.empty() && nFlexNodes > 0)
                {
                    // 现场 CAD 模态粗化网格若因大型构件粗步长或孔径大于原始手动 connectionRadius，自适应扩展半径包络至各接口至少覆盖 6 个节点
                    const double rawConnRadius = flex.definition.value(QStringLiteral("connectionRadius")).toDouble(0.0);
                    if (generatedOnTheFlyCadMesh && rawConnRadius > 0.0)
                    {
                        double requiredRadius = rawConnRadius;
                        for (std::size_t a = 0; a + 2 < flex.attachPositions.size(); a += 3)
                        {
                            const double px = flex.attachPositions[a + 0];
                            const double py = flex.attachPositions[a + 1];
                            const double pz = flex.attachPositions[a + 2];
                            std::vector<double> voronoiDists;
                            std::vector<double> allDists;
                            voronoiDists.reserve(static_cast<std::size_t>(nFlexNodes));
                            allDists.reserve(static_cast<std::size_t>(nFlexNodes));
                            for (int ni = 0; ni < nFlexNodes; ++ni)
                            {
                                const double d = std::hypot(
                                    flex.nodes[3 * static_cast<std::size_t>(ni) + 0] - px,
                                    std::hypot(flex.nodes[3 * static_cast<std::size_t>(ni) + 1] - py,
                                               flex.nodes[3 * static_cast<std::size_t>(ni) + 2] - pz));
                                allDists.push_back(d);
                                bool inVoronoi = true;
                                if (flex.independentInterfaces)
                                {
                                    for (std::size_t other = 0; other + 2 < flex.attachPositions.size(); other += 3)
                                    {
                                        if (other == a)
                                            continue;
                                        const double comp = std::hypot(
                                            flex.nodes[3 * static_cast<std::size_t>(ni) + 0] - flex.attachPositions[other + 0],
                                            std::hypot(flex.nodes[3 * static_cast<std::size_t>(ni) + 1] - flex.attachPositions[other + 1],
                                                       flex.nodes[3 * static_cast<std::size_t>(ni) + 2] - flex.attachPositions[other + 2]));
                                        if (comp <= d + 1.0e-10)
                                        {
                                            inVoronoi = false;
                                            break;
                                        }
                                    }
                                }
                                if (inVoronoi)
                                    voronoiDists.push_back(d);
                            }
                            auto& poolDists = (!voronoiDists.empty()) ? voronoiDists : allDists;
                            if (!poolDists.empty())
                            {
                                const std::size_t kIdx = std::min<std::size_t>(6, poolDists.size()) - 1;
                                std::nth_element(poolDists.begin(), poolDists.begin() + static_cast<std::ptrdiff_t>(kIdx), poolDists.end());
                                requiredRadius = std::max(requiredRadius, std::ceil(poolDists[kIdx] * 1.15));
                            }
                        }
                        if (requiredRadius > rawConnRadius)
                            flex.definition[QStringLiteral("connectionRadius")] = requiredRadius;
                    }

                    flex.attachGroups = MotionOcc::resolveFlexAttachmentGroups(flex, geometry->diagnostics);
                    flex.attachPositions.clear();
                }

                // 四面体【三维面共享连通域】全覆盖防悬浮/防单边铰接保护（每个面连通四面体块至少锁定一整个非共面正体积四面体的 4 个顶点，彻底杜绝零频刚体模态）
                const int numTetsFinal = static_cast<int>(flex.tetrahedra.size() / 4);
                if (!explicitPatches && nFlexNodes >= 4 && numTetsFinal >= 1 && !flex.attachGroups.empty())
                {
                    std::vector<int> tetUf(static_cast<std::size_t>(numTetsFinal));
                    for (int ti = 0; ti < numTetsFinal; ++ti)
                        tetUf[static_cast<std::size_t>(ti)] = ti;
                    auto ufFindTet = [&](int x) {
                        int r = x;
                        while (tetUf[static_cast<std::size_t>(r)] != r)
                            r = tetUf[static_cast<std::size_t>(r)];
                        while (tetUf[static_cast<std::size_t>(x)] != r)
                        {
                            const int nxt = tetUf[static_cast<std::size_t>(x)];
                            tetUf[static_cast<std::size_t>(x)] = r;
                            x = nxt;
                        }
                        return r;
                    };
                    std::map<std::array<int, 3>, int> faceMap;
                    static constexpr int kLocalFaces[4][3] = {{0, 1, 2}, {0, 1, 3}, {0, 2, 3}, {1, 2, 3}};
                    for (int ti = 0; ti < numTetsFinal; ++ti)
                    {
                        for (int lf = 0; lf < 4; ++lf)
                        {
                            std::array<int, 3> fk{
                                flex.tetrahedra[4 * static_cast<std::size_t>(ti) + kLocalFaces[lf][0]],
                                flex.tetrahedra[4 * static_cast<std::size_t>(ti) + kLocalFaces[lf][1]],
                                flex.tetrahedra[4 * static_cast<std::size_t>(ti) + kLocalFaces[lf][2]]};
                            std::sort(fk.begin(), fk.end());
                            auto [it, ins] = faceMap.emplace(fk, ti);
                            if (!ins)
                            {
                                const int ra = ufFindTet(ti), rb = ufFindTet(it->second);
                                if (ra != rb)
                                    tetUf[static_cast<std::size_t>(rb)] = ra;
                            }
                        }
                    }

                    std::map<int, std::vector<int>> compTets;
                    for (int ti = 0; ti < numTetsFinal; ++ti)
                        compTets[ufFindTet(ti)].push_back(ti);

                    if (compTets.size() >= 2)
                    {
                        std::set<int> allClamped;
                        std::vector<MotionOcc::Vector3d> grpCenters(flex.attachGroups.size(), {0.0, 0.0, 0.0});
                        for (std::size_t gi = 0; gi < flex.attachGroups.size(); ++gi)
                        {
                            for (int idx : flex.attachGroups[gi])
                            {
                                allClamped.insert(idx);
                                grpCenters[gi][0] += flex.nodes[3 * static_cast<std::size_t>(idx) + 0];
                                grpCenters[gi][1] += flex.nodes[3 * static_cast<std::size_t>(idx) + 1];
                                grpCenters[gi][2] += flex.nodes[3 * static_cast<std::size_t>(idx) + 2];
                            }
                            if (!flex.attachGroups[gi].empty())
                            {
                                for (double& c : grpCenters[gi])
                                    c /= static_cast<double>(flex.attachGroups[gi].size());
                            }
                        }

                        for (const auto& kv : compTets)
                        {
                            const auto& tList = kv.second;
                            std::set<int> uniqueCompNodes;
                            bool hasFullyClampedTet = false;
                            for (int ti : tList)
                            {
                                int tetClamped = 0;
                                for (int c = 0; c < 4; ++c)
                                {
                                    const int ni = flex.tetrahedra[4 * static_cast<std::size_t>(ti) + c];
                                    uniqueCompNodes.insert(ni);
                                    if (allClamped.count(ni))
                                        ++tetClamped;
                                }
                                if (tetClamped == 4)
                                    hasFullyClampedTet = true;
                            }
                            int clampedInComp = 0;
                            MotionOcc::Vector3d compCen{0.0, 0.0, 0.0};
                            for (int ni : uniqueCompNodes)
                            {
                                if (allClamped.count(ni))
                                    ++clampedInComp;
                                compCen[0] += flex.nodes[3 * static_cast<std::size_t>(ni) + 0];
                                compCen[1] += flex.nodes[3 * static_cast<std::size_t>(ni) + 1];
                                compCen[2] += flex.nodes[3 * static_cast<std::size_t>(ni) + 2];
                            }
                            if ((clampedInComp >= 6 || hasFullyClampedTet) || uniqueCompNodes.empty())
                                continue;
                            for (double& c : compCen)
                                c /= static_cast<double>(uniqueCompNodes.size());

                            std::size_t bestGi = 0;
                            double bestD = std::numeric_limits<double>::infinity();
                            for (std::size_t gi = 0; gi < grpCenters.size(); ++gi)
                            {
                                const double d = std::hypot(
                                    compCen[0] - grpCenters[gi][0],
                                    std::hypot(compCen[1] - grpCenters[gi][1], compCen[2] - grpCenters[gi][2]));
                                if (d < bestD) { bestD = d; bestGi = gi; }
                            }

                            // 优先锁定该连通块内距目标附着组中心最近的一个完整正体积四面体的全部 4 个非共面顶点
                            int bestTet = tList.front();
                            double bestTetDist = std::numeric_limits<double>::infinity();
                            for (int ti : tList)
                            {
                                MotionOcc::Vector3d tc{0.0, 0.0, 0.0};
                                for (int c = 0; c < 4; ++c)
                                {
                                    const int ni = flex.tetrahedra[4 * static_cast<std::size_t>(ti) + c];
                                    tc[0] += 0.25 * flex.nodes[3 * static_cast<std::size_t>(ni) + 0];
                                    tc[1] += 0.25 * flex.nodes[3 * static_cast<std::size_t>(ni) + 1];
                                    tc[2] += 0.25 * flex.nodes[3 * static_cast<std::size_t>(ni) + 2];
                                }
                                const double d = std::hypot(
                                    tc[0] - grpCenters[bestGi][0],
                                    std::hypot(tc[1] - grpCenters[bestGi][1], tc[2] - grpCenters[bestGi][2]));
                                if (d < bestTetDist)
                                {
                                    bestTetDist = d;
                                    bestTet = ti;
                                }
                            }
                            auto& targetGrp = flex.attachGroups[bestGi];
                            for (int c = 0; c < 4; ++c)
                            {
                                const int ni = flex.tetrahedra[4 * static_cast<std::size_t>(bestTet) + c];
                                if (allClamped.insert(ni).second)
                                    targetGrp.push_back(ni);
                            }

                            std::vector<std::pair<double, int>> cand;
                            cand.reserve(uniqueCompNodes.size());
                            for (int ni : uniqueCompNodes)
                            {
                                if (allClamped.count(ni)) continue;
                                const double d = std::hypot(
                                    flex.nodes[3 * static_cast<std::size_t>(ni) + 0] - grpCenters[bestGi][0],
                                    std::hypot(flex.nodes[3 * static_cast<std::size_t>(ni) + 1] - grpCenters[bestGi][1],
                                               flex.nodes[3 * static_cast<std::size_t>(ni) + 2] - grpCenters[bestGi][2]));
                                cand.emplace_back(d, ni);
                            }
                            std::sort(cand.begin(), cand.end());
                            const int need = std::min<int>(4, static_cast<int>(cand.size()));
                            for (int k = 0; k < need; ++k)
                            {
                                targetGrp.push_back(cand[static_cast<std::size_t>(k)].second);
                                allClamped.insert(cand[static_cast<std::size_t>(k)].second);
                            }
                            std::sort(targetGrp.begin(), targetGrp.end());
                            targetGrp.erase(std::unique(targetGrp.begin(), targetGrp.end()), targetGrp.end());
                        }
                    }
                }

                if (ifaceMode == QLatin1String("Independent"))
                {
                    flex.independentInterfaces = true;
                    std::map<int, QJsonObject> bodyJoints;
                    for (const auto& joint:plan.attachments)
                        bodyJoints.emplace(joint.joint,workingDoc.entity("joints",joint.joint));
                    std::vector<MotionOcc::Vector3d> centers;
                    if (!plan.ports.isEmpty())
                    {
                        if (flex.attachGroups.size()!=size_t(plan.ports.size())) {
                            outError=QStringLiteral("实际节点组数与已确认的运动副分组不一致。请检查网格、影响半径和节点组。");
                            return false;
                        }
                        for (const auto& group:plan.ports) {
                            std::vector<int> ids;
                            for (const auto& v:group.toArray()) ids.push_back(v.toInt());
                            flex.interfaceJointGroups.push_back(std::move(ids));
                        }
                    }
                    else if (!flex.attachGroups.empty())
                    {
                        for (const auto& grp : flex.attachGroups)
                        {
                            MotionOcc::Vector3d center{0.0, 0.0, 0.0};
                            for (int node : grp)
                            {
                                center[0] += flex.nodes[3 * static_cast<std::size_t>(node) + 0];
                                center[1] += flex.nodes[3 * static_cast<std::size_t>(node) + 1];
                                center[2] += flex.nodes[3 * static_cast<std::size_t>(node) + 2];
                            }
                            for (double& c : center)
                                c /= static_cast<double>(grp.size());
                            centers.push_back(center);
                        }
                        if (!centers.empty())
                        {
                            flex.interfaceJointGroups.resize(centers.size());
                            for (const auto& kv : bodyJoints)
                            {
                                const auto p = readVec3(kv.second.value(QStringLiteral("origin")));
                                int bestPort = 0;
                                double bestD = std::numeric_limits<double>::infinity();
                                for (std::size_t pi = 0; pi < centers.size(); ++pi)
                                {
                                    const double d = std::hypot(
                                        centers[pi][0] - p[0],
                                        std::hypot(centers[pi][1] - p[1], centers[pi][2] - p[2]));
                                    if (d < bestD)
                                    {
                                        bestD = d;
                                        bestPort = static_cast<int>(pi);
                                    }
                                }
                                flex.interfaceJointGroups[static_cast<std::size_t>(bestPort)].push_back(kv.first);
                            }
                        }
                    }
                }
                else if (flex.attachGroups.size() > 1)
                {
                    // 共参考系自动柔性体 (SharedBody) 下，将多处附着面片合并为单一有序无重接口集合
                    std::vector<int> merged;
                    for (const auto& grp : flex.attachGroups)
                        merged.insert(merged.end(), grp.begin(), grp.end());
                    std::sort(merged.begin(), merged.end());
                    merged.erase(std::unique(merged.begin(), merged.end()), merged.end());
                    flex.attachGroups.clear();
                    if (!merged.empty())
                        flex.attachGroups.push_back(std::move(merged));
                }

                geometry->flexBodies.push_back(std::move(flex));
            }

            next.geometry = geometry;
            // 将几何积分得到的质心留在本次求解快照中，标记点变量和求解标记使用同一初始位置。
            if(!next.document.collection("markers").isEmpty()) {
                auto data=next.document.root.value("motionData").toObject();
                auto bodies=data.value("bodies").toArray();
                for(int i=0;i<bodies.size();++i) {
                    auto item=bodies.at(i).toObject();
                    auto found=bodyCenters.find(item.value("id").toInt(-1));
                    if(found==bodyCenters.end()) continue;
                    const auto& c=found->second;
                    item["centerOfMass"]=QJsonObject{{"x",c[0]},{"y",c[1]},{"z",c[2]}};
                    bodies[i]=item;
                }
                data["bodies"]=bodies;next.document.root["motionData"]=data;
            }
            if (!prepareMeasurementSurfaces(assembly, next.document, bodyCenters, outError)) return false;
            for(const auto& value:next.document.collection("vectorForces")) {
                const auto row=value.toObject();
                if(row.contains("pressureFace") && row.value("enabled").toBool(true))
                    geometry->preparedPressures.emplace(row.value("id").toInt(),row);
            }
            outInput = std::move(next);
            return true;
        }
        catch (const std::exception& ex)
        {
            outError = QString::fromUtf8(ex.what());
            return false;
        }
    }

    void MxNextMotionBridge::evaluateFrameNodeTransforms(
        const MxGeo::MxAssemblyDocument& assembly,
        const MotionOcc::NativeMotionDocument& doc,
        const MotionOcc::NativeMotionInput& preparedInput,
        const MotionOcc::RigidResult& result,
        std::size_t leftFrame,
        std::size_t rightFrame,
        double alpha,
        std::unordered_map<uint32_t, QMatrix4x4>& outNodeWorldTransforms,
        std::unordered_map<int, QMatrix4x4>& outBodyDeltaTransforms)
    {
        outNodeWorldTransforms.clear();
        outBodyDeltaTransforms.clear();
        if (result.frames.empty())
            return;

        const std::size_t nF = result.frames.size();
        leftFrame  = std::min(leftFrame,  nF - 1);
        rightFrame = std::min(rightFrame, nF - 1);
        const float t = static_cast<float>(std::clamp(alpha, 0.0, 1.0));

        std::unordered_map<int, QVector3D> initialComMap;
        for (const auto& pb : preparedInput.bodies)
        {
            initialComMap[pb.body.id] = QVector3D(
                static_cast<float>(pb.properties.centerMm[0]),
                static_cast<float>(pb.properties.centerMm[1]),
                static_cast<float>(pb.properties.centerMm[2]));
        }

        const auto& fL = result.frames[leftFrame];
        const auto& fR = result.frames[rightFrame];

        std::unordered_map<int, const MotionOcc::BodyState*> rMap;
        for (const auto& bs : fR.bodies)
            rMap[bs.bodyId] = &bs;

        for (const auto& bsL : fL.bodies)
        {
            const MotionOcc::BodyState* bsR = rMap.count(bsL.bodyId) ? rMap[bsL.bodyId] : &bsL;

            const QVector3D posL(static_cast<float>(bsL.positionMm[0]),
                                 static_cast<float>(bsL.positionMm[1]),
                                 static_cast<float>(bsL.positionMm[2]));
            const QVector3D posR(static_cast<float>(bsR->positionMm[0]),
                                 static_cast<float>(bsR->positionMm[1]),
                                 static_cast<float>(bsR->positionMm[2]));
            const QVector3D curCom = (1.0f - t) * posL + t * posR;

            const QQuaternion qL(static_cast<float>(bsL.rotation[0]),
                                 static_cast<float>(bsL.rotation[1]),
                                 static_cast<float>(bsL.rotation[2]),
                                 static_cast<float>(bsL.rotation[3]));
            const QQuaternion qR(static_cast<float>(bsR->rotation[0]),
                                 static_cast<float>(bsR->rotation[1]),
                                 static_cast<float>(bsR->rotation[2]),
                                 static_cast<float>(bsR->rotation[3]));
            const QQuaternion curRot = QQuaternion::slerp(qL.normalized(), qR.normalized(), t).normalized();

            const QVector3D c0 = initialComMap.count(bsL.bodyId) ? initialComMap[bsL.bodyId] : posL;

            // T_delta = Translate(curCom) * Rotate(curRot) * Translate(-c0)
            QMatrix4x4 delta;
            delta.translate(curCom);
            delta.rotate(curRot);
            delta.translate(-c0);
            outBodyDeltaTransforms[bsL.bodyId] = delta;

            for (int rawPid : doc.bodyPartBindings.value(bsL.bodyId))
            {
                if (rawPid <= 0)
                    continue;
                const uint32_t nid = static_cast<uint32_t>(rawPid);
                const QMatrix4x4 initWorld = assembly.effectiveWorldMatrix(nid, 0.0f);
                outNodeWorldTransforms[nid] = delta * initWorld;
            }
        }
    }
}
