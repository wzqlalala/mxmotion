#include "BaseMotionPrepare.h"
#include "TrialAdvanced.h"
#include "MotionJsonBridge.h"
#include "MotionOneDimModelBridge.h"
#include "FemMesh.h"
#include "NativeMotionGeometry.h"
#include "NativeCableTargets.h"
#include "NativeCableRoutingSnapshot.h"
#include "NativeCableReview.h"
#include "NativeDriveRestraints.h"
#include "NativeFlexInterfaces.h"
#include "mMotionFlexBridge.h"

#include "motion/core/Frame.h"
#include "motion/utils/Parsermnf.h"

#include "mModelData.h"
#include "mMeshData.h"
#include "mElementFunction.h"
#include "MeshEntity.h"
#include "MXMesh.h"
#include "mMaterialManager.h"
#include "mMaterialBase.h"
#include "mGeoEngineData.h"
#include "mGeoEngineHandle.h"
#include "mGeoEngineServices.h"
#include "mMotionResultData.h"

#include <Eigen/Dense>
#include <Eigen/Eigenvalues>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QMatrix4x4>
#include <QQuaternion>
#include <QSet>
#include <QTemporaryDir>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <tuple>

using namespace MxFunctions;
using namespace MechMotionData;

namespace MxMotionExt
{
    namespace
    {
        using MotionOcc::BodyProperties;
        using MotionOcc::FemMesh;
        using MotionOcc::MeshKind;
        using MotionOcc::NativeCurveGeometry;
        using MotionOcc::NativeFlexGeometry;
        using MotionOcc::NativeMotionDocument;
        using MotionOcc::NativeMotionGeometry;
        using MotionOcc::NativeMotionInput;
        using MotionOcc::NativeTriangleMesh;
        using MotionOcc::PreparedBody;
        using MotionOcc::ResultChannel;
        using MotionOcc::RigidResult;
        using MotionOcc::Vector3d;

        [[noreturn]] void fail(const QString& message)
        {
            throw std::runtime_error(message.toUtf8().constData());
        }

        Vector3d parseVec3(const QJsonValue& value, Vector3d fallback = {})
        {
            if (value.isUndefined() || value.isNull())
                return fallback;
            Vector3d result{};
            if (value.isArray()) {
                const auto a = value.toArray();
                if (a.size() != 3)
                    fail(QStringLiteral("三维向量必须包含三个分量。"));
                for (int d = 0; d < 3; ++d)
                    result[d] = a[d].toDouble(NAN);
            } else {
                const auto o = value.toObject();
                result = {o.value("x").toDouble(NAN), o.value("y").toDouble(NAN), o.value("z").toDouble(NAN)};
            }
            for (double x : result)
                if (!std::isfinite(x))
                    fail(QStringLiteral("三维向量含无效数值。"));
            return result;
        }

        GeoServer::mGeoEngineHandle* engineOf(ModelData::mModelData* model)
        {
            if (!model || !model->getGeoEngineDataMgr())
                return nullptr;
            return &model->getGeoEngineDataMgr()->engine();
        }

        struct ContactFacetOptions {
            bool isContactMesh = false;
            bool isConvex = false;
            bool isStatic = false;
            double distanceToleranceMm = 0.0;
            double angleToleranceDeg = 0.0;
            bool useMaxFacetSize = false;
            double maxFacetSizeMm = 0.0;
        };

        bool decimateMeshBuffers(std::vector<double>& nodes,
                                 std::vector<int>& triangles,
                                 const ContactFacetOptions& opts,
                                 std::size_t autoTriggerTris,
                                 std::size_t autoTargetTris,
                                 double& outUsedCell)
        {
            const std::size_t origVerts = nodes.size() / 3;
            const std::size_t origTris = triangles.size() / 3;
            const bool hasExplicitTol = (opts.distanceToleranceMm > 1e-4);

            if (!hasExplicitTol && origTris <= autoTriggerTris)
                return false;
            if (hasExplicitTol && origTris <= 400)
                return false;

            Eigen::Vector3d bMin(1e300, 1e300, 1e300), bMax(-1e300, -1e300, -1e300);
            for (std::size_t i = 0; i < origVerts; ++i) {
                const Eigen::Vector3d p(nodes[3 * i], nodes[3 * i + 1], nodes[3 * i + 2]);
                bMin = bMin.cwiseMin(p);
                bMax = bMax.cwiseMax(p);
            }
            const double diag = (bMax - bMin).norm();
            if (!std::isfinite(diag) || diag <= 1e-3)
                return false;

            // 每个顶点按相邻三角形面积加权，避免密集倒角小面把大平面代表点拉偏
            std::vector<double> vertWeight(origVerts, 1e-9);
            for (std::size_t t = 0; t < origTris; ++t) {
                const int ia = triangles[3 * t];
                const int ib = triangles[3 * t + 1];
                const int ic = triangles[3 * t + 2];
                const Eigen::Vector3d a(nodes[3 * ia], nodes[3 * ia + 1], nodes[3 * ia + 2]);
                const Eigen::Vector3d b(nodes[3 * ib], nodes[3 * ib + 1], nodes[3 * ib + 2]);
                const Eigen::Vector3d c(nodes[3 * ic], nodes[3 * ic + 1], nodes[3 * ic + 2]);
                const double area = 0.5 * (b - a).cross(c - a).norm();
                if (std::isfinite(area) && area > 0.0) {
                    const double w = area / 3.0;
                    vertWeight[std::size_t(ia)] += w;
                    vertWeight[std::size_t(ib)] += w;
                    vertWeight[std::size_t(ic)] += w;
                }
            }

            struct CellAccum {
                double wx = 0.0, wy = 0.0, wz = 0.0, wSum = 0.0;
                int newIdx = -1;
            };
            auto clusterWithCell = [&](double cellSize, std::vector<double>& outNodes, std::vector<int>& outTris) {
                outNodes.clear();
                outTris.clear();
                const double invCell = 1.0 / cellSize;
                std::map<std::array<long long, 3>, CellAccum> cells;
                std::vector<std::array<long long, 3>> vertCell(origVerts);
                for (std::size_t i = 0; i < origVerts; ++i) {
                    const double x = nodes[3 * i];
                    const double y = nodes[3 * i + 1];
                    const double z = nodes[3 * i + 2];
                    const std::array<long long, 3> key{
                        static_cast<long long>(std::floor((x - bMin.x()) * invCell)),
                        static_cast<long long>(std::floor((y - bMin.y()) * invCell)),
                        static_cast<long long>(std::floor((z - bMin.z()) * invCell))
                    };
                    vertCell[i] = key;
                    auto& acc = cells[key];
                    const double w = vertWeight[i];
                    acc.wx += x * w;
                    acc.wy += y * w;
                    acc.wz += z * w;
                    acc.wSum += w;
                }
                outNodes.reserve(cells.size() * 3);
                int nextIdx = 0;
                for (auto& kv : cells) {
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
                for (std::size_t t = 0; t < origTris; ++t) {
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
                    if ((b - a).cross(c - a).squaredNorm() < 1e-12)
                        continue;
                    outTris.push_back(na);
                    outTris.push_back(nb);
                    outTris.push_back(nc);
                }
            };

            std::vector<double> bestNodes;
            std::vector<int> bestTris;
            double usedCell = 0.0;

            if (hasExplicitTol) {
                usedCell = std::clamp(opts.distanceToleranceMm, 0.05, std::max(0.5, 0.05 * diag));
                clusterWithCell(usedCell, bestNodes, bestTris);
            } else {
                const double minCell = opts.isStatic
                    ? std::clamp(0.0012 * diag, 0.2, 0.6)
                    : std::clamp(0.0020 * diag, 0.25, 0.9);
                const double maxCell = opts.isStatic
                    ? std::clamp(0.0040 * diag, 0.5, 1.5)
                    : std::clamp(0.0120 * diag, 0.8, 2.5);
                double cell = minCell;
                for (int iter = 0; iter < 6; ++iter) {
                    std::vector<double> candNodes;
                    std::vector<int> candTris;
                    clusterWithCell(cell, candNodes, candTris);
                    const std::size_t nT = candTris.size() / 3;
                    if (nT >= 12) {
                        bestNodes = std::move(candNodes);
                        bestTris = std::move(candTris);
                        usedCell = cell;
                    }
                    if (nT <= autoTargetTris * 1.45 && nT >= autoTargetTris * 0.45)
                        break;
                    if (nT > autoTargetTris * 1.45) {
                        const double ratio = std::sqrt(double(nT) / double(autoTargetTris));
                        const double nextCell = std::min(maxCell, cell * std::clamp(ratio, 1.2, 2.5));
                        if (nextCell <= cell + 1e-6)
                            break;
                        cell = nextCell;
                    } else if (nT < autoTargetTris * 0.45) {
                        const double nextCell = std::max(minCell * 0.5, cell * 0.65);
                        if (nextCell >= cell - 1e-6)
                            break;
                        cell = nextCell;
                    }
                }
            }

            const std::size_t finalTris = bestTris.size() / 3;
            if (finalTris >= 12 && finalTris < origTris) {
                nodes = std::move(bestNodes);
                triangles = std::move(bestTris);
                outUsedCell = usedCell;
                return true;
            }
            return false;
        }

        void decimateContactMeshIfNeeded(NativeTriangleMesh& mesh,
                                         const ContactFacetOptions& opts,
                                         int bodyIdForLog,
                                         QStringList* diagnostics)
        {
            if (!opts.isContactMesh || opts.isConvex)
                return;
            if (mesh.primitive.kind != MotionOcc::DetectedContactPrimitive::Kind::None)
                return;

            const std::size_t origTris = mesh.triangles.size() / 3;
            // 静态 BVH 网格查询开销低，可保留更高面数精度；动态非凸网格自动控面防止分解/碰撞耗时爆炸
            const std::size_t autoTriggerTris = opts.isStatic ? 5000 : 3500;
            const std::size_t autoTargetTris = opts.isStatic ? 4500 : 2200;
            double usedCell = 0.0;
            if (decimateMeshBuffers(mesh.nodes, mesh.triangles, opts, autoTriggerTris, autoTargetTris, usedCell)) {
                if (diagnostics) {
                    diagnostics->append(
                        QStringLiteral("精确网格接触离散优化（运动体 %1）：%2 -> %3 三角面片（聚类公差 %4 mm）。")
                            .arg(bodyIdForLog)
                            .arg(origTris)
                            .arg(mesh.triangles.size() / 3)
                            .arg(usedCell, 0, 'f', 2));
                }
            }

            if (!opts.isStatic && mesh.subPartMeshes.size() > 1) {
                const std::size_t perPartTarget = std::clamp<std::size_t>(
                    autoTargetTris / mesh.subPartMeshes.size(), 500, 1200);
                const std::size_t perPartTrigger = perPartTarget + 300;
                for (auto& sp : mesh.subPartMeshes) {
                    double spCell = 0.0;
                    decimateMeshBuffers(sp.nodes, sp.triangles, opts, perPartTrigger, perPartTarget, spCell);
                }
            }
        }

        NativeTriangleMesh buildWeldedMeshFromParts(GeoServer::mGeoEngineHandle* geoEngine,
                                                    const QVector<int>& partIds,
                                                    const Vector3d& origin,
                                                    const std::set<int>* faceFilter = nullptr,
                                                    const ContactFacetOptions* facetOpts = nullptr,
                                                    int bodyIdForLog = -1,
                                                    QStringList* diagnostics = nullptr)
        {
            if (!geoEngine)
                fail(QStringLiteral("几何引擎未初始化，无法生成三角网格。"));

            NativeTriangleMesh out;
            std::map<std::array<long long, 3>, int> welded;
            const auto addVertex = [&](double x, double y, double z) -> int {
                const double lx = x - origin[0], ly = y - origin[1], lz = z - origin[2];
                std::array<long long, 3> key{
                    std::llround(lx * 1e7),
                    std::llround(ly * 1e7),
                    std::llround(lz * 1e7)
                };
                const auto ins = welded.emplace(key, static_cast<int>(welded.size()));
                if (ins.second) {
                    out.nodes.push_back(lx);
                    out.nodes.push_back(ly);
                    out.nodes.push_back(lz);
                }
                return ins.first->second;
            };

            const auto addTriangle = [&](double ax, double ay, double az,
                                         double bx, double by, double bz,
                                         double cx, double cy, double cz) {
                if (!std::isfinite(ax) || !std::isfinite(ay) || !std::isfinite(az) ||
                    !std::isfinite(bx) || !std::isfinite(by) || !std::isfinite(cz))
                    return;
                const double e1x = bx - ax, e1y = by - ay, e1z = bz - az;
                const double e2x = cx - ax, e2y = cy - ay, e2z = cz - az;
                const double nx = e1y * e2z - e1z * e2y;
                const double ny = e1z * e2x - e1x * e2z;
                const double nz = e1x * e2y - e1y * e2x;
                if (nx * nx + ny * ny + nz * nz < 1e-24)
                    return;
                const int ia = addVertex(ax, ay, az);
                const int ib = addVertex(bx, by, bz);
                const int ic = addVertex(cx, cy, cz);
                if (ia != ib && ib != ic && ic != ia)
                    out.triangles.insert(out.triangles.end(), {ia, ib, ic});
            };

            if (faceFilter && !faceFilter->empty()) {
                // 优先采用面级高精度离散 faceTessellation（0.02mm 弦高）
                for (int faceId : *faceFilter) {
                    const EventDispatcher::mGeoObjectRef faceRef(GeoNeutralData::GN_ShapeType::Face, faceId);
                    const auto ft = geoEngine->faceTessellation(faceRef, 0.02);
                    if (!ft.ok || ft.points.empty() || ft.triangles.empty())
                        continue;
                    for (std::size_t i = 0; i + 2 < ft.triangles.size(); i += 3) {
                        const int i0 = ft.triangles[i], i1 = ft.triangles[i + 1], i2 = ft.triangles[i + 2];
                        if (i0 < 0 || i1 < 0 || i2 < 0 ||
                            std::size_t(i0) >= ft.points.size() ||
                            std::size_t(i1) >= ft.points.size() ||
                            std::size_t(i2) >= ft.points.size())
                            continue;
                        const auto& p0 = ft.points[std::size_t(i0)];
                        const auto& p1 = ft.points[std::size_t(i1)];
                        const auto& p2 = ft.points[std::size_t(i2)];
                        addTriangle(p0.x(), p0.y(), p0.z(), p1.x(), p1.y(), p1.z(), p2.x(), p2.y(), p2.z());
                    }
                }
            }

            if (out.triangles.empty()) {
                double linearDefl = 0.02;
                double angularDefl = 0.25;
                if (facetOpts && facetOpts->isContactMesh) {
                    if (facetOpts->angleToleranceDeg > 1e-3) {
                        const double clampedDeg = std::clamp(facetOpts->angleToleranceDeg, 2.0, 60.0);
                        angularDefl = clampedDeg * (3.14159265358979323846 / 180.0);
                    } else {
                        angularDefl = 25.0 * (3.14159265358979323846 / 180.0);
                    }
                    if (facetOpts->distanceToleranceMm > 1e-4) {
                        linearDefl = std::clamp(facetOpts->distanceToleranceMm, 0.01, 20.0);
                    } else {
                        linearDefl = 0.1;
                    }
                }

                const bool recordSubParts = (facetOpts && facetOpts->isContactMesh && partIds.size() > 1);
                for (int partId : partIds) {
                    EventDispatcher::mGeoTessellationRequest req;
                    req.partID = static_cast<uint64_t>(partId);
                    req.linearDeflection = linearDefl;
                    req.angularDeflection = angularDefl;
                    const auto res = geoEngine->partTessellation(req);
                    if (!res.succeeded())
                        continue;
                    const auto& disc = res.mesh;
                    NativeTriangleMesh::PartSubMesh subPart;
                    subPart.partId = partId;
                    std::map<std::array<long long, 3>, int> subWelded;
                    const auto addSubTri = [&](double ax, double ay, double az,
                                               double bx, double by, double bz,
                                               double cx, double cy, double cz) {
                        auto addV = [&](double x, double y, double z) -> int {
                            const double lx = x - origin[0], ly = y - origin[1], lz = z - origin[2];
                            std::array<long long, 3> key{
                                std::llround(lx * 1e7), std::llround(ly * 1e7), std::llround(lz * 1e7)};
                            const auto ins = subWelded.emplace(key, static_cast<int>(subWelded.size()));
                            if (ins.second) {
                                subPart.nodes.push_back(lx);
                                subPart.nodes.push_back(ly);
                                subPart.nodes.push_back(lz);
                            }
                            return ins.first->second;
                        };
                        const int ia = addV(ax, ay, az);
                        const int ib = addV(bx, by, bz);
                        const int ic = addV(cx, cy, cz);
                        if (ia != ib && ib != ic && ic != ia)
                            subPart.triangles.insert(subPart.triangles.end(), {ia, ib, ic});
                    };

                    for (const auto& fk : disc.facePoints) {
                        if (faceFilter && !faceFilter->empty() && !faceFilter->count(fk.first))
                            continue;
                        const auto& idx = fk.second;
                        for (std::size_t i = 0; i + 2 < idx.size(); i += 3) {
                            auto p0 = disc.globalPoints.find(idx[i]);
                            auto p1 = disc.globalPoints.find(idx[i + 1]);
                            auto p2 = disc.globalPoints.find(idx[i + 2]);
                            if (p0 == disc.globalPoints.end() || p1 == disc.globalPoints.end() || p2 == disc.globalPoints.end())
                                continue;
                            addTriangle(p0->second.x(), p0->second.y(), p0->second.z(),
                                        p1->second.x(), p1->second.y(), p1->second.z(),
                                        p2->second.x(), p2->second.y(), p2->second.z());
                            if (recordSubParts) {
                                addSubTri(p0->second.x(), p0->second.y(), p0->second.z(),
                                          p1->second.x(), p1->second.y(), p1->second.z(),
                                          p2->second.x(), p2->second.y(), p2->second.z());
                            }
                        }
                    }
                    if (recordSubParts && !subPart.triangles.empty())
                        out.subPartMeshes.push_back(std::move(subPart));
                }
            }

            if (out.triangles.empty())
                fail(QStringLiteral("选定几何没有可用于求解的三角网格。"));

            // 识别标准球体与矩形盒/平板解析接触基元（消除离散三角面片多面体化引起的球体偏心力矩、自旋与宽平板浮点GJK法向倾斜）
            {
                MotionOcc::DetectedContactPrimitive prim;
                const int nV = static_cast<int>(out.nodes.size() / 3);
                const int nT = static_cast<int>(out.triangles.size() / 3);
                if (nV >= 4 && nT >= 2) {
                    Eigen::Vector3d aabbMin(1e300, 1e300, 1e300), aabbMax(-1e300, -1e300, -1e300);
                    for (int i = 0; i < nV; ++i) {
                        const Eigen::Vector3d p(out.nodes[3 * i], out.nodes[3 * i + 1], out.nodes[3 * i + 2]);
                        aabbMin = aabbMin.cwiseMin(p);
                        aabbMax = aabbMax.cwiseMax(p);
                    }
                    const Eigen::Vector3d aabbDim = aabbMax - aabbMin;
                    const double maxDim = aabbDim.maxCoeff();
                    const double minDim = aabbDim.minCoeff();
                    prim.minHalfThickness = (maxDim > 0.0 && minDim < 1e-3 * maxDim)
                                                ? std::max(0.5, 0.025 * maxDim)
                                                : std::max(0.5, 0.5 * minDim);

                    const Eigen::Vector3d boxMid = 0.5 * (aabbMin + aabbMax);
                    double meshArea = 0.0;
                    double convexVol6 = 0.0;
                    for (int t = 0; t < nT; ++t) {
                        const int ia = 3 * out.triangles[3 * t], ib = 3 * out.triangles[3 * t + 1], ic = 3 * out.triangles[3 * t + 2];
                        const Eigen::Vector3d a(out.nodes[ia] - boxMid.x(), out.nodes[ia + 1] - boxMid.y(), out.nodes[ia + 2] - boxMid.z());
                        const Eigen::Vector3d b(out.nodes[ib] - boxMid.x(), out.nodes[ib + 1] - boxMid.y(), out.nodes[ib + 2] - boxMid.z());
                        const Eigen::Vector3d c(out.nodes[ic] - boxMid.x(), out.nodes[ic + 1] - boxMid.y(), out.nodes[ic + 2] - boxMid.z());
                        const Eigen::Vector3d cr = (b - a).cross(c - a);
                        meshArea += 0.5 * cr.norm();
                        convexVol6 += std::abs(a.dot(b.cross(c)));
                    }
                    const double meshVol = convexVol6 / 6.0;

                    // 1) 球体识别：最小二乘拟合真实球心，核验各顶点半径一致性及表面积/体积
                    const double rEst = (aabbDim.x() + aabbDim.y() + aabbDim.z()) / 6.0;
                    if (nV >= 12 && nT >= 20 && rEst > 1e-3
                        && std::abs(aabbDim.x() - 2.0 * rEst) <= 0.12 * rEst
                        && std::abs(aabbDim.y() - 2.0 * rEst) <= 0.12 * rEst
                        && std::abs(aabbDim.z() - 2.0 * rEst) <= 0.12 * rEst)
                    {
                        Eigen::Vector3d pMean = Eigen::Vector3d::Zero();
                        double r2Mean = 0.0;
                        for (int i = 0; i < nV; ++i) {
                            const Eigen::Vector3d p(out.nodes[3 * i], out.nodes[3 * i + 1], out.nodes[3 * i + 2]);
                            pMean += p;
                            r2Mean += p.squaredNorm();
                        }
                        pMean /= double(nV);
                        r2Mean /= double(nV);
                        Eigen::Matrix3d lsA = Eigen::Matrix3d::Zero();
                        Eigen::Vector3d lsB = Eigen::Vector3d::Zero();
                        for (int i = 0; i < nV; ++i) {
                            const Eigen::Vector3d p(out.nodes[3 * i], out.nodes[3 * i + 1], out.nodes[3 * i + 2]);
                            const Eigen::Vector3d dp = p - pMean;
                            lsA += 2.0 * (dp * dp.transpose());
                            lsB += dp * (p.squaredNorm() - r2Mean);
                        }
                        Eigen::Vector3d sphCenter = boxMid;
                        if (std::abs(lsA.determinant()) > 1e-12) {
                            const Eigen::Vector3d cand = lsA.ldlt().solve(lsB);
                            if (cand.allFinite() && (cand - boxMid).norm() <= 0.25 * rEst)
                                sphCenter = cand;
                        }

                        double rMin = 1e300, rMax = 0.0;
                        for (int i = 0; i < nV; ++i) {
                            const Eigen::Vector3d p(out.nodes[3 * i], out.nodes[3 * i + 1], out.nodes[3 * i + 2]);
                            const double r = (p - sphCenter).norm();
                            rMin = std::min(rMin, r);
                            rMax = std::max(rMax, r);
                        }
                        constexpr double kPi = 3.14159265358979323846;
                        const double sphArea = 4.0 * kPi * rMax * rMax;
                        const double sphVol = (4.0 / 3.0) * kPi * rMax * rMax * rMax;
                        if (rMax > 1e-3
                            && (rMax - rMin) <= std::max(0.08, 0.03 * rMax)
                            && meshArea >= 0.75 * sphArea && meshArea <= 1.04 * sphArea
                            && meshVol >= 0.70 * sphVol && meshVol <= 1.04 * sphVol)
                        {
                            prim.kind = MotionOcc::DetectedContactPrimitive::Kind::Sphere;
                            prim.localCenter = {sphCenter.x(), sphCenter.y(), sphCenter.z()};
                            prim.radius = rMax;
                            prim.minHalfThickness = rMax;
                        }
                    }

                    // 2) 有向矩形盒/宽地面平板/零厚矩形平面识别
                    if (prim.kind == MotionOcc::DetectedContactPrimitive::Kind::None && maxDim > 1e-2) {
                        struct NormalBucket { Eigen::Vector3d sum = Eigen::Vector3d::Zero(); double area = 0.0; };
                        std::vector<NormalBucket> buckets;
                        for (int t = 0; t < nT; ++t) {
                            const int ia = 3 * out.triangles[3 * t], ib = 3 * out.triangles[3 * t + 1], ic = 3 * out.triangles[3 * t + 2];
                            const Eigen::Vector3d a(out.nodes[ia], out.nodes[ia + 1], out.nodes[ia + 2]);
                            const Eigen::Vector3d b(out.nodes[ib], out.nodes[ib + 1], out.nodes[ib + 2]);
                            const Eigen::Vector3d c(out.nodes[ic], out.nodes[ic + 1], out.nodes[ic + 2]);
                            const Eigen::Vector3d cr = (b - a).cross(c - a);
                            const double area = 0.5 * cr.norm();
                            if (area <= 1e-12) continue;
                            Eigen::Vector3d n = cr / (2.0 * area);
                            if (std::abs(n.z()) > 1e-6 ? (n.z() < 0) : (std::abs(n.y()) > 1e-6 ? (n.y() < 0) : (n.x() < 0)))
                                n = -n;
                            bool merged = false;
                            for (auto& bk : buckets) {
                                const Eigen::Vector3d dir = bk.sum.normalized();
                                if (std::abs(dir.dot(n)) >= 1.0 - 1e-4) {
                                    bk.sum += ((dir.dot(n) >= 0.0) ? n : -n) * area;
                                    bk.area += area;
                                    merged = true;
                                    break;
                                }
                            }
                            if (!merged && buckets.size() < 16)
                                buckets.push_back({n * area, area});
                        }
                        std::sort(buckets.begin(), buckets.end(), [](const NormalBucket& l, const NormalBucket& r) {
                            return l.area > r.area;
                        });
                        if (!buckets.empty() && buckets.size() <= 3) {
                            const Eigen::Vector3d u2 = buckets[0].sum.normalized();
                            Eigen::Vector3d u0 = Eigen::Vector3d::Zero();
                            bool foundU0 = false;
                            for (std::size_t bi = 1; bi < buckets.size(); ++bi) {
                                const Eigen::Vector3d cand = buckets[bi].sum.normalized();
                                if (std::abs(cand.dot(u2)) <= 2e-3) {
                                    u0 = (cand - cand.dot(u2) * u2).normalized();
                                    foundU0 = true;
                                    break;
                                }
                            }
                            if (!foundU0) {
                                double bestEdge2 = 0.0;
                                for (int t = 0; t < nT; ++t) {
                                    for (int e = 0; e < 3; ++e) {
                                        const int i0 = 3 * out.triangles[3 * t + e];
                                        const int i1 = 3 * out.triangles[3 * t + (e + 1) % 3];
                                        Eigen::Vector3d ed(out.nodes[i1] - out.nodes[i0], out.nodes[i1 + 1] - out.nodes[i0 + 1], out.nodes[i1 + 2] - out.nodes[i0 + 2]);
                                        ed -= ed.dot(u2) * u2;
                                        if (ed.squaredNorm() > bestEdge2) {
                                            bestEdge2 = ed.squaredNorm();
                                            u0 = ed.normalized();
                                            foundU0 = bestEdge2 > 1e-8;
                                        }
                                    }
                                }
                            }
                            if (foundU0) {
                                const Eigen::Vector3d u1 = u2.cross(u0).normalized();
                                const Eigen::Vector3d axes[3]{u0, u1, u2};
                                Eigen::Vector3d bMin(1e300, 1e300, 1e300), bMax(-1e300, -1e300, -1e300);
                                for (int i = 0; i < nV; ++i) {
                                    const Eigen::Vector3d p(out.nodes[3 * i], out.nodes[3 * i + 1], out.nodes[3 * i + 2]);
                                    for (int k = 0; k < 3; ++k) {
                                        const double proj = p.dot(axes[k]);
                                        bMin[k] = std::min(bMin[k], proj);
                                        bMax[k] = std::max(bMax[k], proj);
                                    }
                                }
                                const Eigen::Vector3d ext = bMax - bMin;
                                const double maxExt = ext.maxCoeff();
                                const double planeTol = std::max(2e-3, 1e-4 * maxExt);
                                bool allOnBoundaryPlanes = true;
                                for (int t = 0; t < nT && allOnBoundaryPlanes; ++t) {
                                    const int ia = 3 * out.triangles[3 * t], ib = 3 * out.triangles[3 * t + 1], ic = 3 * out.triangles[3 * t + 2];
                                    const Eigen::Vector3d pts[3]{
                                        {out.nodes[ia], out.nodes[ia + 1], out.nodes[ia + 2]},
                                        {out.nodes[ib], out.nodes[ib + 1], out.nodes[ib + 2]},
                                        {out.nodes[ic], out.nodes[ic + 1], out.nodes[ic + 2]}};
                                    const Eigen::Vector3d cr = (pts[1] - pts[0]).cross(pts[2] - pts[0]);
                                    const double len = cr.norm();
                                    if (len <= 1e-12) continue;
                                    const Eigen::Vector3d n = cr / len;
                                    int matchedAxis = -1;
                                    for (int k = 0; k < 3; ++k) {
                                        if (std::abs(n.dot(axes[k])) >= 1.0 - 2e-4) {
                                            matchedAxis = k;
                                            break;
                                        }
                                    }
                                    if (matchedAxis < 0) {
                                        allOnBoundaryPlanes = false;
                                        break;
                                    }
                                    bool onMin = true, onMax = true;
                                    for (int v = 0; v < 3; ++v) {
                                        const double pr = pts[v].dot(axes[matchedAxis]);
                                        if (std::abs(pr - bMin[matchedAxis]) > planeTol) onMin = false;
                                        if (std::abs(pr - bMax[matchedAxis]) > planeTol) onMax = false;
                                    }
                                    if (!onMin && !onMax)
                                        allOnBoundaryPlanes = false;
                                }

                                if (allOnBoundaryPlanes) {
                                    if (ext[0] > 1e-3 && ext[1] > 1e-3 && ext[2] > 1e-3) {
                                        const double boxArea = 2.0 * (ext[0] * ext[1] + ext[1] * ext[2] + ext[2] * ext[0]);
                                        const double boxVol = ext[0] * ext[1] * ext[2];
                                        if (std::abs(meshArea - boxArea) <= 0.005 * boxArea
                                            && std::abs(meshVol - boxVol) <= 0.005 * boxVol)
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
                                    } else if (ext[2] <= 1e-3 && ext[0] > 1e-2 && ext[1] > 1e-2) {
                                        const double sheetArea = ext[0] * ext[1];
                                        if (std::abs(meshArea - sheetArea) <= 0.005 * sheetArea
                                            || std::abs(meshArea - 2.0 * sheetArea) <= 0.005 * (2.0 * sheetArea))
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
            if (facetOpts && facetOpts->isContactMesh)
                decimateContactMeshIfNeeded(out, *facetOpts, bodyIdForLog, diagnostics);
            return out;
        }

        double pointToMeshDistance(const Vector3d& worldPt, const Vector3d& origin, const NativeTriangleMesh& mesh)
        {
            const Eigen::Vector3d p(worldPt[0] - origin[0], worldPt[1] - origin[1], worldPt[2] - origin[2]);
            double best2 = std::numeric_limits<double>::infinity();
            for (std::size_t t = 0; t + 2 < mesh.triangles.size(); t += 3) {
                const int ia = 3 * mesh.triangles[t], ib = 3 * mesh.triangles[t + 1], ic = 3 * mesh.triangles[t + 2];
                const Eigen::Vector3d a(mesh.nodes[ia], mesh.nodes[ia + 1], mesh.nodes[ia + 2]);
                const Eigen::Vector3d b(mesh.nodes[ib], mesh.nodes[ib + 1], mesh.nodes[ib + 2]);
                const Eigen::Vector3d c(mesh.nodes[ic], mesh.nodes[ic + 1], mesh.nodes[ic + 2]);
                const Eigen::Vector3d ab = b - a, ac = c - a, ap = p - a;
                const double d1 = ab.dot(ap), d2 = ac.dot(ap);
                Eigen::Vector3d q;
                if (d1 <= 0.0 && d2 <= 0.0) {
                    q = a;
                } else {
                    const Eigen::Vector3d bp = p - b;
                    const double d3 = ab.dot(bp), d4 = ac.dot(bp);
                    if (d3 >= 0.0 && d4 <= d3) {
                        q = b;
                    } else {
                        const double vc = d1 * d4 - d3 * d2;
                        if (vc <= 0.0 && d1 >= 0.0 && d3 <= 0.0) {
                            q = a + (d1 / (d1 - d3)) * ab;
                        } else {
                            const Eigen::Vector3d cp = p - c;
                            const double d5 = ab.dot(cp), d6 = ac.dot(cp);
                            if (d6 >= 0.0 && d5 <= d6) {
                                q = c;
                            } else {
                                const double vb = d5 * d2 - d1 * d6;
                                if (vb <= 0.0 && d2 >= 0.0 && d6 <= 0.0) {
                                    q = a + (d2 / (d2 - d6)) * ac;
                                } else {
                                    const double va = d3 * d6 - d5 * d4;
                                    if (va <= 0.0 && (d4 - d3) >= 0.0 && (d5 - d6) >= 0.0)
                                        q = b + ((d4 - d3) / ((d4 - d3) + (d5 - d6))) * (c - b);
                                    else {
                                        const double denom = 1.0 / (va + vb + vc);
                                        q = a + ab * (vb * denom) + ac * (vc * denom);
                                    }
                                }
                            }
                        }
                    }
                }
                best2 = std::min(best2, (p - q).squaredNorm());
            }
            return std::sqrt(best2);
        }

        NativeCurveGeometry sampleCurveFromEdges(GeoServer::mGeoEngineHandle* geoEngine,
                                                 const QJsonArray& edgeIdArr,
                                                 const Vector3d& origin,
                                                 double& outTotalLength,
                                                 std::vector<Eigen::Vector3d>& outWorldPoints)
        {
            if (!geoEngine)
                fail(QStringLiteral("几何引擎未初始化，无法采样约束曲线。"));
            if (edgeIdArr.isEmpty())
                fail(QStringLiteral("未选择约束曲线边。"));

            using Sample = std::array<double, 10>;
            std::vector<std::vector<Sample>> chains;
            outTotalLength = 0.0;
            double maxEdgeLen = 0.0;
            std::set<int> seenEdges;

            for (const auto& v : edgeIdArr) {
                const int edgeId = v.toInt(-1);
                if (edgeId < 0 || !seenEdges.insert(edgeId).second)
                    continue;
                const EventDispatcher::mGeoObjectRef edgeRef(GeoNeutralData::GN_ShapeType::Edge, edgeId);
                const double length = geoEngine->curveLength(edgeRef);
                if (!std::isfinite(length) || length <= 1e-9)
                    fail(QStringLiteral("约束边 %1 不存在或为退化边。").arg(edgeId));
                outTotalLength += length;
                maxEdgeLen = std::max(maxEdgeLen, length);

                const int count = std::clamp(static_cast<int>(std::ceil(length / 0.02)), 32, 4096);
                const auto rawSamples = geoEngine->edgeSamplesUniformAbscissa(edgeRef, count);
                std::vector<Sample> samples;
                samples.reserve(rawSamples.size());
                for (const auto& s : rawSamples) {
                    if (!s.ok)
                        fail(QStringLiteral("约束边 %1 包含奇异切向，无法建立连续曲线副。").arg(edgeId));
                    samples.push_back({
                        s.point.x() - origin[0], s.point.y() - origin[1], s.point.z() - origin[2],
                        s.tangent.dx(), s.tangent.dy(), s.tangent.dz(),
                        s.curvature.dx(), s.curvature.dy(), s.curvature.dz(), 1.0
                    });
                }
                if (samples.size() < 2)
                    fail(QStringLiteral("约束边 %1 弧长采样点数不足。").arg(edgeId));
                chains.push_back(std::move(samples));
            }

            if (chains.empty())
                fail(QStringLiteral("约束曲线为空。"));

            const double stitchTol = std::max(1e-3, 0.005 * maxEdgeLen);
            const auto distance = [](const Sample& a, const Sample& b) {
                return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
            };

            std::vector<Sample> merged = std::move(chains.front());
            chains.erase(chains.begin());
            while (!chains.empty()) {
                bool found = false;
                for (auto it = chains.begin(); it != chains.end(); ++it) {
                    bool atFront = false, reverse = false;
                    if (distance(merged.back(), it->front()) <= stitchTol) {}
                    else if (distance(merged.back(), it->back()) <= stitchTol) reverse = true;
                    else if (distance(merged.front(), it->back()) <= stitchTol) atFront = true;
                    else if (distance(merged.front(), it->front()) <= stitchTol) { atFront = true; reverse = true; }
                    else continue;

                    if (reverse) {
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
                    fail(QStringLiteral("所选约束边不能首尾连接成一条连续曲线。"));
            }

            NativeCurveGeometry out;
            out.closed = distance(merged.front(), merged.back()) <= stitchTol;
            outWorldPoints.clear();
            outWorldPoints.reserve(merged.size());
            for (const auto& sample : merged) {
                out.nodes.insert(out.nodes.end(), sample.begin(), sample.begin() + 3);
                out.samples.insert(out.samples.end(), sample.begin(), sample.end());
                outWorldPoints.emplace_back(sample[0] + origin[0], sample[1] + origin[1], sample[2] + origin[2]);
            }
            return out;
        }

        double pointToPolylineDistance(const Vector3d& pt, const std::vector<Eigen::Vector3d>& poly)
        {
            const Eigen::Vector3d p(pt[0], pt[1], pt[2]);
            double best = std::numeric_limits<double>::infinity();
            for (std::size_t i = 0; i + 1 < poly.size(); ++i) {
                const Eigen::Vector3d ab = poly[i + 1] - poly[i];
                const double len2 = ab.squaredNorm();
                const double t = len2 > 1e-20 ? std::clamp((p - poly[i]).dot(ab) / len2, 0.0, 1.0) : 0.0;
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

        // 多线程导入 STEP 时 1D 边编号可能跨部件重排；当旧 edgeId 不再属于目标运动体部件时，
        // 自动在该运动体所属部件的几何边中按副原点就近重绑对应接触轮廓线。
        QJsonArray resolveBodyCurveEdges(GeoServer::mGeoEngineHandle* geoEngine,
                                         const QVector<int>& bodyPartIds,
                                         const QJsonArray& requestedEdges,
                                         const Vector3d& jointOrigin)
        {
            if (!geoEngine || bodyPartIds.isEmpty() || requestedEdges.isEmpty())
                return requestedEdges;

            std::set<int> ownedEdges;
            try {
                for (int pid : bodyPartIds) {
                    if (pid <= 0) continue;
                    for (int eid : geoEngine->geoCalculate().getAllGeoIDByPart(pid, 1))
                        ownedEdges.insert(eid);
                }
            } catch (...) {
                return requestedEdges;
            }
            if (ownedEdges.empty())
                return requestedEdges;

            bool allOwned = true;
            for (const auto& v : requestedEdges) {
                if (!ownedEdges.count(v.toInt(-1))) {
                    allOwned = false;
                    break;
                }
            }
            if (allOwned) {
                try {
                    double tmpLen = 0.0;
                    std::vector<Eigen::Vector3d> pts;
                    sampleCurveFromEdges(geoEngine, requestedEdges, {0.0, 0.0, 0.0}, tmpLen, pts);
                    if (!pts.empty() && pointToPolylineDistance(jointOrigin, pts) <= 0.5)
                        return requestedEdges;
                } catch (...) {
                }
            }

            int bestEdge = -1;
            double bestDist = 0.5;
            double bestLen = 0.0;
            for (int eid : ownedEdges) {
                try {
                    const EventDispatcher::mGeoObjectRef edgeRef(GeoNeutralData::GN_ShapeType::Edge, eid);
                    const double len = geoEngine->curveLength(edgeRef);
                    if (!std::isfinite(len) || len <= 1e-6)
                        continue;
                    const int nSamp = std::clamp(static_cast<int>(std::ceil(len / 0.25)), 24, 512);
                    const auto raw = geoEngine->edgeSamplesUniformAbscissa(edgeRef, nSamp);
                    std::vector<Eigen::Vector3d> poly;
                    poly.reserve(raw.size());
                    for (const auto& s : raw) {
                        if (s.ok)
                            poly.emplace_back(s.point.x(), s.point.y(), s.point.z());
                    }
                    if (poly.size() < 2)
                        continue;
                    const double d = pointToPolylineDistance(jointOrigin, poly);
                    if (d < bestDist - 1e-4 || (std::abs(d - bestDist) <= 1e-4 && len > bestLen)) {
                        bestDist = d;
                        bestLen = len;
                        bestEdge = eid;
                    }
                } catch (...) {
                }
            }
            if (bestEdge > 0 && requestedEdges.size() == 1) {
                QJsonArray rebound;
                rebound.append(bestEdge);
                return rebound;
            }
            return requestedEdges;
        }

        // 多线程导入 STEP 时 2D 面编号可能跨部件重排；当旧 faceId 不再属于目标基本体或偏离副原点时，
        // 自动在该运动体所属部件的拓扑面中按副原点就近重绑对应接触曲面。
        std::set<int> resolveBodySurfaceFaces(GeoServer::mGeoEngineHandle* geoEngine,
                                              const QVector<int>& bodyPartIds,
                                              const QJsonArray& requestedFaces,
                                              const Vector3d& bodyCenter,
                                              const Vector3d& jointOrigin)
        {
            std::set<int> requested;
            for (const auto& fv : requestedFaces) {
                const int fid = fv.toInt(-1);
                if (fid >= 0)
                    requested.insert(fid);
            }
            if (!geoEngine || bodyPartIds.isEmpty() || requested.empty())
                return requested;

            std::set<int> ownedFaces;
            try {
                for (int pid : bodyPartIds) {
                    if (pid <= 0) continue;
                    for (int fid : geoEngine->geoCalculate().getAllGeoIDByPart(pid, 2))
                        ownedFaces.insert(fid);
                }
            } catch (...) {
                return requested;
            }
            if (ownedFaces.empty())
                return requested;

            bool allOwned = true;
            for (int fid : requested) {
                if (!ownedFaces.count(fid)) {
                    allOwned = false;
                    break;
                }
            }
            if (allOwned) {
                try {
                    const auto mesh = buildWeldedMeshFromParts(geoEngine, bodyPartIds, bodyCenter, &requested);
                    if (!mesh.triangles.empty() && pointToMeshDistance(jointOrigin, bodyCenter, mesh) <= 0.5)
                        return requested;
                } catch (...) {
                }
            }

            int bestFace = -1;
            double bestDist = 0.5;
            std::size_t bestTris = 0;
            for (int fid : ownedFaces) {
                try {
                    const std::set<int> single{fid};
                    const auto mesh = buildWeldedMeshFromParts(geoEngine, bodyPartIds, bodyCenter, &single);
                    if (mesh.triangles.empty())
                        continue;
                    const double d = pointToMeshDistance(jointOrigin, bodyCenter, mesh);
                    if (d < bestDist - 1e-4 || (std::abs(d - bestDist) <= 1e-4 && mesh.triangles.size() > bestTris)) {
                        bestDist = d;
                        bestTris = mesh.triangles.size();
                        bestFace = fid;
                    }
                } catch (...) {
                }
            }
            if (bestFace >= 0 && requested.size() == 1)
                return {bestFace};
            return requested;
        }

        void checkInitialDistance(int id, const QString& type, double distance, double tolerance)
        {
            if (distance > tolerance) {
                fail(QStringLiteral("%1副 %2 的初始贴合距离为 %3 mm，超过容差 %4 mm。请先使应用点或两条曲线贴合。")
                         .arg(type).arg(id).arg(distance, 0, 'g', 8).arg(tolerance, 0, 'g', 8));
            }
        }

        bool tryReadMnfBodyProperties(const NativeMotionDocument& doc, int bodyId, BodyProperties& outProps)
        {
            for (const auto& entry : doc.collection("importedMnfBodies")) {
                const auto def = entry.toObject();
                if (!def.value("enabled").toBool(true) || def.value("targetBodyId").toInt(-1) != bodyId)
                    continue;
                const QString mnfFile = def.value("mnfFile").toString().trimmed();
                if (mnfFile.isEmpty())
                    continue;
                const QString mnfPath = doc.assetPath(mnfFile);
                if (!QFileInfo::exists(mnfPath))
                    continue;
                try {
                    motion::utils::MnfParseOptions opts;
                    opts.include_quadratic_invariants = false;
                    const auto data = motion::utils::MotionParserMnf().Parse(mnfPath.toUtf8().toStdString(), opts);
                    const double massScale = data.units.si_mass;
                    const double lenScaleM = data.units.si_length;
                    const double lenScaleMm = 1000.0 * lenScaleM;
                    const double mass = data.matrices.at("INVAR1").data(0, 0) * massScale;
                    if (!(mass > 0.0) || !std::isfinite(mass))
                        return false;
                    const Eigen::Vector3d centerLocalMm = (data.matrices.at("INVAR2").data.transpose() * (massScale * lenScaleMm)) / mass;
                    const Eigen::Vector3d centerLocalM = centerLocalMm * 1e-3;
                    const Eigen::Matrix3d invar7KgM2 = data.matrices.at("INVAR7").data * (massScale * lenScaleM * lenScaleM);
                    Eigen::Matrix3d icLocal = invar7KgM2 - mass * (centerLocalM.squaredNorm() * Eigen::Matrix3d::Identity() - centerLocalM * centerLocalM.transpose());
                    icLocal = 0.5 * (icLocal + icLocal.transpose());

                    constexpr double d2r = 3.14159265358979323846 / 180.0;
                    const auto tr = parseVec3(def.value("referenceTranslationMm"));
                    const auto eu = parseVec3(def.value("referenceEuler321Deg"));
                    const auto rot = motion::Q_from_AngZ(eu[2] * d2r) * motion::Q_from_AngY(eu[1] * d2r) * motion::Q_from_AngX(eu[0] * d2r);
                    const motion::MotionFrame<> refPose(motion::MotionVector<>(tr[0], tr[1], tr[2]), rot);
                    const Eigen::Matrix3d R = refPose.GetA();
                    const Eigen::Matrix3d icWorld = R * icLocal * R.transpose();
                    const auto cWorld = refPose.TransformPointLocalToParent(
                        motion::MotionVector<>(centerLocalMm.x(), centerLocalMm.y(), centerLocalMm.z()));

                    outProps.massKg = mass;
                    outProps.centerMm = {cWorld.x(), cWorld.y(), cWorld.z()};
                    outProps.inertiaKgM2 = {
                        icWorld(0, 0), icWorld(1, 1), icWorld(2, 2),
                        icWorld(0, 1), icWorld(0, 2), icWorld(1, 2)
                    };
                    return true;
                } catch (...) {
                    return false;
                }
            }
            return false;
        }

        bool isValidInertiaTensor(double ixx, double iyy, double izz,
                                  double ixy, double ixz, double iyz,
                                  double triRelTol = 1e-8)
        {
            if (!std::isfinite(ixx) || !std::isfinite(iyy) || !std::isfinite(izz) ||
                !std::isfinite(ixy) || !std::isfinite(ixz) || !std::isfinite(iyz))
                return false;
            Eigen::Matrix3d tensor;
            tensor << ixx, ixy, ixz,
                      ixy, iyy, iyz,
                      ixz, iyz, izz;
            Eigen::SelfAdjointEigenSolver<Eigen::Matrix3d> eig(tensor);
            if (eig.info() != Eigen::Success)
                return false;
            const auto& moments = eig.eigenvalues();
            const double scale = std::max(1e-12, std::abs(moments[2]));
            return moments[0] > 1e-12 * scale && moments[2] <= moments[0] + moments[1] + triRelTol * scale;
        }

        QString detectDocumentAutoInertiaConvention(const NativeMotionDocument& doc)
        {
            const QString decl = doc.root.value("generatorNotes").toObject()
                                     .value("coordinateAndInertiaConvention").toObject()
                                     .value("inertia").toString();
            QString compact;
            for (QChar c : decl)
                if (!c.isSpace())
                    compact += c;
            if (compact.contains(QStringLiteral("[Ixx,Iyy,Izz,-CAD_tensor_xy,-CAD_tensor_xz,-CAD_tensor_yz]"))
                || compact.contains(QStringLiteral("正定义惯性积"))) {
                return QStringLiteral("products");
            }

            int productsOnly = 0;
            int tensorOnly = 0;
            for (const auto& entry : doc.collection("bodies")) {
                const auto b = entry.toObject();
                if (b.value("isFixed").toBool(false))
                    continue;
                const QString rawConvVal = b.value("inertiaConvention").toString("auto").trimmed();
                if (!rawConvVal.isEmpty() && rawConvVal != QLatin1String("auto"))
                    continue;
                const auto arr = b.value("inertia").toArray();
                if (arr.size() != 6)
                    continue;
                const double ixx = arr[0].toDouble(NAN), iyy = arr[1].toDouble(NAN), izz = arr[2].toDouble(NAN);
                const double ixy = arr[3].toDouble(NAN), ixz = arr[4].toDouble(NAN), iyz = arr[5].toDouble(NAN);
                if (!(ixx > 0.0 && iyy > 0.0 && izz > 0.0))
                    continue;
                if (std::abs(ixy) + std::abs(ixz) + std::abs(iyz) <= 0.0)
                    continue;
                const bool okTensor = isValidInertiaTensor(ixx, iyy, izz, ixy, ixz, iyz, 1e-8);
                const bool okProducts = isValidInertiaTensor(ixx, iyy, izz, -ixy, -ixz, -iyz, 1e-8);
                if (okProducts && !okTensor)
                    ++productsOnly;
                else if (okTensor && !okProducts)
                    ++tensorOnly;
            }
            if (productsOnly > 0 && tensorOnly == 0)
                return QStringLiteral("products");
            return QStringLiteral("tensor");
        }

        BodyProperties prepareBodyProperties(GeoServer::mGeoEngineHandle* geoEngine,
                                             const NativeMotionDocument& doc,
                                             const QJsonObject& source,
                                             const QString& autoDocConvention,
                                             QString& diagnostic)
        {
            BodyProperties props;
            const int id = source.value("id").toInt(-1);
            props.massKg = source.value("mass").toDouble();
            props.centerMm = parseVec3(source.value("centerOfMass"));
            const auto inertia = source.value("inertia").toArray();
            bool needGeometry = inertia.size() != 6;
            for (int i = 0; i < inertia.size() && i < 6; ++i)
                props.inertiaKgM2[i] = inertia[i].toDouble() * 1e-6;
            if (!needGeometry)
                needGeometry = props.inertiaKgM2[0] <= 0 || props.inertiaKgM2[1] <= 0 || props.inertiaKgM2[2] <= 0;

            const bool fixed = source.value("isFixed").toBool();
            if (needGeometry && !fixed) {
                const auto partIds = doc.bodyPartBindings.value(id);
                if (!geoEngine || partIds.isEmpty()) {
                    if (!tryReadMnfBodyProperties(doc, id, props))
                        fail(QStringLiteral("运动体 %1 没有有效惯量；请分配几何部件、绑定 MNF 或填写完整质量属性。").arg(id));
                } else {
                    const std::vector<int> stdParts(partIds.begin(), partIds.end());
                    const auto geoMass = geoEngine->calcCalculatePartMass(stdParts, 7.85e-6);
                    if (geoMass.mass <= 1e-12)
                        fail(QStringLiteral("运动体 %1 无法由几何自动计算质量属性，请检查封闭实体或手动指定质量与惯量。").arg(id));
                    const double massRatio = props.massKg > 0 ? (props.massKg / geoMass.mass) : 1.0;
                    if (props.massKg <= 0)
                        props.massKg = geoMass.mass;
                    props.centerMm = {geoMass.centroid.x(), geoMass.centroid.y(), geoMass.centroid.z()};
                    const double scale = massRatio * 1e-6;
                    props.inertiaKgM2 = {
                        geoMass.Ixx * scale, geoMass.Iyy * scale, geoMass.Izz * scale,
                        geoMass.Ixy * scale, geoMass.Ixz * scale, geoMass.Iyz * scale
                    };
                }
            } else if (!needGeometry) {
                QString rawConv = source.value("inertiaConvention").toString("auto").trimmed();
                if (rawConv.isEmpty())
                    rawConv = QStringLiteral("auto");
                QString convention = (rawConv == QLatin1String("auto")) ? autoDocConvention : rawConv;

                const bool okAsTensor = isValidInertiaTensor(
                    props.inertiaKgM2[0], props.inertiaKgM2[1], props.inertiaKgM2[2],
                    props.inertiaKgM2[3], props.inertiaKgM2[4], props.inertiaKgM2[5], 1e-6);
                const bool okAsProducts = isValidInertiaTensor(
                    props.inertiaKgM2[0], props.inertiaKgM2[1], props.inertiaKgM2[2],
                    -props.inertiaKgM2[3], -props.inertiaKgM2[4], -props.inertiaKgM2[5], 1e-6);

                if (convention != QLatin1String("products") && !okAsTensor && okAsProducts) {
                    convention = QStringLiteral("products");
                    diagnostic = QStringLiteral("运动体 %1 自动按正定义惯性积符号约定转换交叉项。").arg(id);
                } else if (convention == QLatin1String("products") && !okAsProducts && okAsTensor) {
                    convention = QStringLiteral("tensor");
                    diagnostic = QStringLiteral("运动体 %1 自动按惯量张量符号约定保留交叉项。").arg(id);
                }

                if (convention == QLatin1String("products")) {
                    for (int i = 3; i < 6; ++i)
                        props.inertiaKgM2[i] = -props.inertiaKgM2[i];
                    if (rawConv == QLatin1String("products") && diagnostic.isEmpty())
                        diagnostic = QStringLiteral("运动体 %1 按显式 inertiaConvention=products 转换惯量积符号。").arg(id);
                }
            }

            if (!fixed) {
                if (!std::isfinite(props.massKg) || props.massKg <= 0)
                    fail(QStringLiteral("运动体 %1 的质量必须为正数。").arg(id));
                const auto& a = props.inertiaKgM2;
                if (!isValidInertiaTensor(a[0], a[1], a[2], a[3], a[4], a[5], 1e-6)) {
                    fail(QStringLiteral("运动体 %1 的惯量张量不满足正定性或主惯量三角不等式（kg·mm²）。").arg(id));
                }
            }
            return props;
        }

        bool collectOrGenerateTetraMesh(ModelData::mModelData* model,
                                        const QVector<int>& partIds,
                                        double elementSize,
                                        std::vector<double>& coords,
                                        std::vector<int>& tets,
                                        std::map<int, int>& globalToLocal,
                                        const std::function<void(const QString&)>& log)
        {
            if (!model || partIds.isEmpty())
                return false;
            std::set<int> partSet;
            for (int pid : partIds)
                if (pid > 0) partSet.insert(pid);
            if (partSet.empty())
                return false;
            if (mMotionFlexBridge::collectExistingPartTetraMesh(model, partSet, coords, tets, globalToLocal))
                return true;
            if (!mMotionFlexBridge::ensureTetraMesh(model, partSet, elementSize, log, /*forceRemesh=*/false))
                return false;
            return mMotionFlexBridge::collectExistingPartTetraMesh(model, partSet, coords, tets, globalToLocal, log);
        }

        NativeFlexGeometry prepareBaseFlex(ModelData::mModelData* model,
                                           const NativeMotionDocument& doc,
                                           const QJsonObject& definition,
                                           const std::function<void(const QString&)>& log)
        {
            NativeFlexGeometry out;
            out.id = definition.value("id").toInt();
            out.bodyId = definition.value("targetBodyId").toInt(-1);
            out.definition = definition;
            if (definition.value("attachmentMeshChanged").toBool())
                fail(QStringLiteral("自动柔性体 %1 的体网格或目标几何已改变，请重新选择附着节点。").arg(out.id));

            QJsonObject material = definition.value("material").toObject();
            if (material.isEmpty())
                material = doc.entity("materials", definition.value("materialId").toInt(-1));
            if (material.isEmpty() && model) {
                const int matId = definition.value("materialId").toInt(-1);
                if (auto mat = model->getManager<MaterialData::mMaterialManager>(Physical_Material).getMaterialData(matId))
                    material = writeBaseMaterial(*mat);
            }
            if (material.isEmpty()) {
                material = QJsonObject{{"youngModulus", 2.1e5}, {"poissonRatio", 0.3}, {"density", 7.85e-6}};
                if (log)
                    log(QStringLiteral("  [自动柔性体] %1 未配置材料属性，默认采用结构钢（E=2.1e5 MPa, ν=0.3, ρ=7.85e-6 kg/mm³）。")
                            .arg(definition.value("name").toString()));
            }

            out.youngModulus = material.value("youngModulus").toDouble(NAN) * 1000.0;
            out.poissonRatio = material.value("poissonRatio").toDouble(NAN);
            out.density = material.value("density").toDouble(NAN);
            if (!std::isfinite(out.youngModulus) || !std::isfinite(out.density) || !std::isfinite(out.poissonRatio)
                || !(out.youngModulus > 0) || !(out.density > 0) || out.poissonRatio <= -1.0 || out.poissonRatio >= 0.5) {
                fail(QStringLiteral("自动柔性体 %1 的材料参数无效（需 E>0, -1<ν<0.5, ρ>0）。").arg(out.id));
            }

            std::map<int, int> globalToLocal;
            const auto plan = MotionOcc::planFlexInterfaces(doc, definition);
            if (!plan.error.isEmpty())
                fail(QStringLiteral("自动柔性体 %1 的接口设置无效。%2").arg(out.id).arg(plan.error));

            const auto mesh = definition.value("mesh").toObject();
            if (!definition.value("meshFile").toString().isEmpty()) {
                FemMesh parsed;
                QString err;
                const QString path = doc.assetPath(definition.value("meshFile").toString());
                if (!MotionOcc::readNetgenMesh(path, MeshKind::Volume, parsed, err))
                    fail(err);
                for (const auto& node : parsed.nodes)
                    out.nodes.insert(out.nodes.end(), node.begin(), node.end());
                for (const auto& tet : parsed.tetrahedra)
                    for (auto i : tet)
                        out.tetrahedra.push_back(static_cast<int>(i));
            } else if (!mesh.value("nodes").toArray().isEmpty() && !mesh.value("tetrahedra").toArray().isEmpty()) {
                for (const auto& node : mesh.value("nodes").toArray()) {
                    const auto p = parseVec3(node);
                    out.nodes.insert(out.nodes.end(), p.begin(), p.end());
                }
                for (const auto& tet : mesh.value("tetrahedra").toArray()) {
                    const auto indices = tet.toArray();
                    if (indices.size() != 4)
                        fail(QStringLiteral("柔性体体网格必须使用四节点四面体。"));
                    for (const auto& i : indices)
                        out.tetrahedra.push_back(i.toInt(-1));
                }
                const auto ids = mesh.value("nodeIds").toArray();
                for (int i = 0; i < ids.size(); ++i)
                    globalToLocal[ids[i].toInt(-1)] = i;
            } else {
                const auto partIds = doc.bodyPartBindings.value(out.bodyId);
                double elemSize = definition.value("elementSize").toDouble(0.0);
                if (elemSize <= 0.0 && model)
                    elemSize = mMotionFlexBridge::recommendBodyElementSize(model, out.bodyId);
                if (!collectOrGenerateTetraMesh(model, partIds, elemSize, out.nodes, out.tetrahedra, globalToLocal, log))
                    fail(QStringLiteral("自动柔性体 %1 无法获取或自动生成四面体体网格。").arg(out.id));
            }

            const int nNodes = static_cast<int>(out.nodes.size() / 3);
            if (mesh.isEmpty() && globalToLocal.size() == static_cast<size_t>(nNodes)) {
                // 保留项目网格的真实编号，在线缩减与显式导出按同一节点顺序生成接口。
                std::vector<int> ids(nNodes);
                for (const auto& entry : globalToLocal) ids.at(entry.second) = entry.first;
                QJsonArray ordered;
                for (int id : ids) ordered.append(id);
                out.definition["mesh"] = QJsonObject{{"nodeIds", ordered}};
            }
            for (int idx : out.tetrahedra)
                if (idx < 0 || idx >= nNodes)
                    fail(QStringLiteral("自动柔性体 %1 的体网格节点索引越界。").arg(out.id));

            const auto patches = definition.value("attachGroups").toArray();
            if (!patches.isEmpty() && definition.value("interfaceMode") == "Independent") {
                const QString issue = MotionOcc::validateInterfaceNodes(patches, out.nodes);
                if (!issue.isEmpty())
                    fail(QStringLiteral("自动柔性体 %1 的附着节点无效。%2").arg(out.id).arg(issue));
            }
            for (const auto& entry : patches) {
                if (!entry.isArray() || entry.toArray().isEmpty())
                    fail(QStringLiteral("自动柔性体 %1 的附着节点组不能为空。").arg(out.id));
                std::vector<int> group;
                for (const auto& index : entry.toArray()) {
                    const int i = index.toInt(-1);
                    if (i < 0 || i >= nNodes)
                        fail(QStringLiteral("柔性体附着节点索引无效。"));
                    group.push_back(i);
                }
                if (!group.empty())
                    out.attachGroups.push_back(std::move(group));
            }

            const auto originalAttachments = definition.value("attachPoints").toArray();
            const auto attachmentPositions = definition.value("attachPointPositions").toArray();
            if (out.attachGroups.empty()) {
                for (const auto& value : attachmentPositions) {
                    const auto p = parseVec3(value);
                    out.attachPositions.insert(out.attachPositions.end(), p.begin(), p.end());
                }
            }

            if (!originalAttachments.isEmpty() && out.attachGroups.empty() && attachmentPositions.isEmpty()) {
                std::set<int> selected;
                mMeshData* meshData = model ? model->getMeshData() : nullptr;
                for (const auto& idVal : originalAttachments) {
                    const int gid = idVal.toInt(-1);
                    int local = -1;
                    auto found = globalToLocal.find(gid);
                    if (found != globalToLocal.end()) {
                        local = found->second;
                    } else if (meshData) {
                        const QVector3D p = meshData->getVectorById(gid);
                        double bestD2 = std::numeric_limits<double>::infinity();
                        for (int i = 0; i < nNodes; ++i) {
                            const double dx = out.nodes[3 * i] - p.x();
                            const double dy = out.nodes[3 * i + 1] - p.y();
                            const double dz = out.nodes[3 * i + 2] - p.z();
                            const double d2 = dx * dx + dy * dy + dz * dz;
                            if (d2 < bestD2) { bestD2 = d2; local = i; }
                        }
                    }
                    if (local < 0)
                        fail(QStringLiteral("自动柔性体 %1 的附着节点 %2 在体网格中不存在。").arg(out.id).arg(gid));
                    selected.insert(local);
                }

                const double radius = definition.value("connectionRadius").toDouble(0.0);
                // 仅当用户仅拾取少量种子节点（<=4）时按影响半径向外扩展蜘蛛节点；
                // 若面板已按半径自动收集了完整节点片（>4），不再二次膨胀以免双倍锁定跨中网格
                if (radius > 0.0 && selected.size() <= 4) {
                    const auto centers = selected;
                    for (int c : centers) {
                        for (int i = 0; i < nNodes; ++i) {
                            const double dist = std::hypot(out.nodes[3 * i] - out.nodes[3 * c],
                                                           out.nodes[3 * i + 1] - out.nodes[3 * c + 1],
                                                           out.nodes[3 * i + 2] - out.nodes[3 * c + 2]);
                            if (dist <= radius)
                                selected.insert(i);
                        }
                    }
                }

                // 优先收集连接在本运动体上的不同运动副作用点：若存在 >=2 个空间分离副点，
                // 按最近副点 Voronoi 分区归组（避免圆孔周边节点因局部四面体边不连通被拆出 1~2 节点的孤立碎片组）
                std::vector<Vector3d> jointCenters;
                for (const auto& value : doc.collection("joints")) {
                    const auto joint = value.toObject();
                    if (joint.value("actionBodyId").toInt(-1) != out.bodyId &&
                        joint.value("baseBodyId").toInt(-1) != out.bodyId)
                        continue;
                    const auto p = parseVec3(joint.value("origin"));
                    if (std::none_of(jointCenters.begin(), jointCenters.end(), [&](const Vector3d& c) {
                            return std::hypot(c[0] - p[0], c[1] - p[1], c[2] - p[2]) < 1e-4;
                        })) {
                        jointCenters.push_back(p);
                    }
                }

                if (jointCenters.size() >= 2) {
                    std::vector<std::vector<int>> groups(jointCenters.size());
                    for (int nodeIdx : selected) {
                        std::size_t bestJ = 0;
                        double bestD = std::numeric_limits<double>::infinity();
                        for (std::size_t j = 0; j < jointCenters.size(); ++j) {
                            const double d = std::hypot(out.nodes[3 * nodeIdx] - jointCenters[j][0],
                                                        out.nodes[3 * nodeIdx + 1] - jointCenters[j][1],
                                                        out.nodes[3 * nodeIdx + 2] - jointCenters[j][2]);
                            if (d < bestD) { bestD = d; bestJ = j; }
                        }
                        groups[bestJ].push_back(nodeIdx);
                    }
                    // 确保每个运动副接口至少拥有足够的非共线节点（不足时从该副点最近邻补齐至 8 个）
                    for (std::size_t j = 0; j < jointCenters.size(); ++j) {
                        if (groups[j].size() < 6) {
                            std::vector<std::pair<double, int>> cand;
                            cand.reserve(static_cast<std::size_t>(nNodes));
                            for (int i = 0; i < nNodes; ++i) {
                                const double d = std::hypot(out.nodes[3 * i] - jointCenters[j][0],
                                                            out.nodes[3 * i + 1] - jointCenters[j][1],
                                                            out.nodes[3 * i + 2] - jointCenters[j][2]);
                                bool closerOther = false;
                                for (std::size_t o = 0; o < jointCenters.size(); ++o) {
                                    if (o == j) continue;
                                    const double do2 = std::hypot(out.nodes[3 * i] - jointCenters[o][0],
                                                                  out.nodes[3 * i + 1] - jointCenters[o][1],
                                                                  out.nodes[3 * i + 2] - jointCenters[o][2]);
                                    if (do2 <= d + 1e-10) { closerOther = true; break; }
                                }
                                if (!closerOther)
                                    cand.emplace_back(d, i);
                            }
                            std::sort(cand.begin(), cand.end());
                            for (std::size_t k = 0; k < cand.size() && groups[j].size() < 8; ++k) {
                                if (std::find(groups[j].begin(), groups[j].end(), cand[k].second) == groups[j].end())
                                    groups[j].push_back(cand[k].second);
                            }
                        }
                        std::sort(groups[j].begin(), groups[j].end());
                        if (!groups[j].empty())
                            out.attachGroups.push_back(std::move(groups[j]));
                    }
                } else {
                    std::map<int, std::set<int>> neighbours;
                    for (std::size_t t = 0; t + 3 < out.tetrahedra.size(); t += 4) {
                        for (int a = 0; a < 4; ++a) {
                            for (int b = a + 1; b < 4; ++b) {
                                const int lhs = out.tetrahedra[t + a], rhs = out.tetrahedra[t + b];
                                if (selected.count(lhs) && selected.count(rhs)) {
                                    neighbours[lhs].insert(rhs);
                                    neighbours[rhs].insert(lhs);
                                }
                            }
                        }
                    }
                    while (!selected.empty()) {
                        std::vector<int> group{*selected.begin()};
                        selected.erase(group.front());
                        for (std::size_t i = 0; i < group.size(); ++i)
                            for (int adj : neighbours[group[i]])
                                if (selected.erase(adj))
                                    group.push_back(adj);
                        std::sort(group.begin(), group.end());
                        out.attachGroups.push_back(std::move(group));
                    }
                }
            }

            if (out.attachGroups.empty() && out.attachPositions.empty()) {
                // 共点接口只搜索一次节点。显式端口的中心按组内副的精确位置计算。
                std::set<int> seen;
                for (const auto& attachment : plan.attachments) {
                    if (!seen.insert(attachment.suggestedGroup).second)
                        continue;
                    const auto p = parseVec3(doc.entity("joints", attachment.joint).value("origin"));
                    out.attachPositions.insert(out.attachPositions.end(), p.begin(), p.end());
                }
            }
            return out;
        }

        void prepareIndependentInterfaces(const NativeMotionInput& input, NativeMotionGeometry& geometry)
        {
            const auto data = input.document.root.value("motionData").toObject();
            std::set<int> targets;
            const auto distance = [](const Vector3d& a, const Vector3d& b) {
                return std::hypot(a[0] - b[0], a[1] - b[1], a[2] - b[2]);
            };

            for (auto& flex : geometry.flexBodies) {
                const auto resolvedPlan=MotionOcc::planFlexInterfaces(input.document, flex.definition);
                if(!resolvedPlan.error.isEmpty())fail(resolvedPlan.error);
                geometry.diagnostics.append(resolvedPlan.diagnostics);
                if (!targets.insert(flex.bodyId).second)
                    fail(QStringLiteral("一个运动体不能被重复转换为多个自动柔性体。"));
                const auto mode = flex.definition.value("interfaceMode").toString("SharedBody");
                if (mode != "SharedBody" && mode != "Independent")
                    fail(QStringLiteral("自动柔性体接口模式无效。"));
                if (mode == "SharedBody")
                    continue;

                flex.independentInterfaces = true;
                const auto originalIt = std::find_if(input.bodies.begin(), input.bodies.end(),
                    [&](const PreparedBody& b) { return b.body.id == flex.bodyId; });
                if (originalIt == input.bodies.end())
                    fail(QStringLiteral("独立接口的原运动体不存在。"));
                auto joints = data.value("joints").toArray();
                std::map<int, QJsonObject> bodyJoints;
                for (const auto& value : joints) {
                    const auto joint = value.toObject();
                    if(!joint.value("enabled").toBool(true)) continue;
                    const bool action = joint.value("actionBodyId").toInt(-1) == flex.bodyId;
                    const bool base = joint.value("baseBodyId").toInt(-1) == flex.bodyId;
                    if (!action && !base)
                        continue;
                    const auto type = joint.value("jointType").toString();
                    if ((base && (type == "PointOnCurve" || type == "PointOnSurface")) || type == "CurveOnCurve")
                        fail(QStringLiteral("柔性体 %1 的几何曲线/曲面副不可作为独立接口约束面。").arg(flex.id));
                    bodyJoints.emplace(joint.value("id").toInt(), joint);
                }
                for (const auto& value : data.value("contacts").toArray()) {
                    const auto contact = value.toObject();
                    if (contact.value("enabled").toBool(true) &&
                        (contact.value("actionBodyId").toInt(-1) == flex.bodyId ||
                         contact.value("baseBodyId").toInt(-1) == flex.bodyId)) {
                        fail(QStringLiteral("柔性体 %1 的独立柔性接口目前不支持刚体接触壳。").arg(flex.id));
                    }
                }

                std::vector<Vector3d> centers;
                std::map<int, int> jointPort;
                // 自动共点组与手动分组共用同一条缩减和导出路径。映射保留每个副的标识。
                const auto explicitGroups = resolvedPlan.ports;
                if (!explicitGroups.isEmpty()) {
                    for (const auto& value : explicitGroups) {
                        if (!value.isArray() || value.toArray().isEmpty())
                            fail(QStringLiteral("interfaceJointGroups 每组需要至少一个有效运动副 ID。"));
                        std::vector<int> group;
                        Vector3d center{};
                        for (const auto& item : value.toArray()) {
                            const int id = item.toInt(-1);
                            if (id < 0 || !bodyJoints.count(id) || jointPort.count(id))
                                fail(QStringLiteral("独立接口副分组包含无效或重复的运动副 ID。"));
                            jointPort[id] = static_cast<int>(centers.size());
                            group.push_back(id);
                            const auto p = parseVec3(bodyJoints.at(id).value("origin"));
                            for (int d = 0; d < 3; ++d)
                                center[d] += p[d];
                        }
                        for (double& v : center)
                            v /= group.size();
                        centers.push_back(center);
                        flex.interfaceJointGroups.push_back(std::move(group));
                    }
                    if (jointPort.size() != bodyJoints.size())
                        fail(QStringLiteral("interfaceJointGroups 必须覆盖目标运动体的全部运动副端点。"));
                    if (flex.attachGroups.empty()) {
                        flex.attachPositions.clear();
                        for (const auto& p : centers)
                            flex.attachPositions.insert(flex.attachPositions.end(), p.begin(), p.end());
                    }
                } else if (!flex.attachGroups.empty()) {
                    for (const auto& group : flex.attachGroups) {
                        Vector3d center{};
                        for (int node : group)
                            for (int d = 0; d < 3; ++d)
                                center[d] += flex.nodes[3 * node + d];
                        for (double& v : center)
                            v /= group.size();
                        centers.push_back(center);
                    }
                } else {
                    for (std::size_t i = 0; i + 2 < flex.attachPositions.size(); i += 3) {
                        const Vector3d p{flex.attachPositions[i], flex.attachPositions[i + 1], flex.attachPositions[i + 2]};
                        if (std::none_of(centers.begin(), centers.end(), [&](const Vector3d& c) { return distance(c, p) < 1e-8; }))
                            centers.push_back(p);
                    }
                    flex.attachPositions.clear();
                    for (const auto& p : centers)
                        flex.attachPositions.insert(flex.attachPositions.end(), p.begin(), p.end());
                }

                // 无附着时仍能检查自由模态，运动求解会在生成缩减输入时报告缺少接口。
                if (centers.empty()) continue;

                const auto nearest = [&](const Vector3d& p, const QJsonObject& object, const QString& field) {
                    const QString overrideKey = field + "InterfaceIndex";
                    const auto overrideVal = object.contains(overrideKey) ? object.value(overrideKey) : object.value("flexInterfaceIndex");
                    if (!overrideVal.isUndefined()) {
                        const int index = overrideVal.toInt(-1);
                        if (index < 0 || index >= static_cast<int>(centers.size()))
                            fail(QStringLiteral("独立柔性接口索引无效。"));
                        return index;
                    }
                    int best = 0;
                    double bestD = std::numeric_limits<double>::infinity();
                    for (std::size_t i = 0; i < centers.size(); ++i) {
                        const double d = distance(centers[i], p);
                        if (d < bestD) { bestD = d; best = static_cast<int>(i); }
                    }
                    return best;
                };

                if (explicitGroups.isEmpty()) {
                    flex.interfaceJointGroups.resize(centers.size());
                    for (const auto& item : bodyJoints) {
                        const int port = nearest(parseVec3(item.second.value("origin")), item.second, "joint");
                        jointPort[item.first] = port;
                        flex.interfaceJointGroups[port].push_back(item.first);
                    }
                }

            }
        }
    } // namespace

    std::vector<MotionOcc::CablePartSnapshot> cableRoutingParts(
        ModelData::mModelData* model, const MotionOcc::NativeMotionDocument& doc,
        const std::vector<int>& requested, QString& error)
    {
        auto* mesh = model ? model->getMeshData() : nullptr;
        auto* engine = engineOf(model);
        if (!mesh || !engine) {
            error = QStringLiteral("尚未载入装配几何。");
            return {};
        }
        return MotionOcc::CableRoutingDetail::collect(doc, requested, error, [&](auto add) {
            const auto exchange = doc.root.value("geometryExchange").toObject();
            const auto names = exchange.value("parts").toArray();
            const bool byOrder = !names.isEmpty() && exchange.value("instanceOrder") == "step";
            const std::set<int> selected(requested.begin(), requested.end());
            auto& calc = engine->geoCalculate();
            QVector<int> leaves;
            for (int id : mesh->getAllPartIds()) {
                if (id < 0 || (!byOrder && !selected.empty() && !selected.count(id))) continue;
                if (!calc.getAllGeoIDByPart(id,3).empty() || !calc.getAllGeoIDByPart(id,2).empty())
                    leaves.append(id);
            }
            for (int i = 0; i < leaves.size(); ++i) {
                const int id = leaves.at(i);
                if (!selected.empty() && !selected.count(id)) continue;
                auto* pd = mesh->_partdata.value(id,nullptr);
                QString label = pd ? pd->getPartName().trimmed() : QString();
                if (label.startsWith("Open CASCADE STEP translator")) label.clear();
                if (byOrder && names.size() == leaves.size()) {
                    const auto saved=names.at(i).toObject();
                    const auto title=saved.value("name").toString().trimmed();
                    // STEP 实例名仅作映射。保留已在树中重命名的零件。
                    if (!title.isEmpty() && (label.isEmpty() || label==saved.value("occurrence").toString()))
                        label=title;
                }
                add(id, label);
            }
        }, [&](int id, MotionOcc::CableRoutingDetail::Surface& surface) {
            EventDispatcher::mGeoTessellationRequest request;
            request.partID = static_cast<uint64_t>(id);
            request.linearDeflection = 0.02;
            request.angularDeflection = 0.25;
            const auto result = engine->partTessellation(request);
            if (!result.succeeded()) throw QStringLiteral("零件表面离散失败。");
            // 几何引擎直接给出安装位置的全局点，无需再应用实例变换。
            const auto& data = result.mesh;
            std::map<int,int> indices;
            const auto vertex = [&](int key) {
                auto found = indices.find(key);
                if (found != indices.end()) return found->second;
                const auto it = data.globalPoints.find(key);
                if (it == data.globalPoints.end()) throw QStringLiteral("三角面顶点缺失。");
                const auto& p = it->second;
                const int value = surface.point(p.x(),p.y(),p.z());
                indices.emplace(key,value);
                return value;
            };
            const auto append = [&](const auto& faces) {
                for (const auto& face : faces) {
                    const auto& ids = face.second;
                    if (ids.empty() || ids.size()%3) throw QStringLiteral("三角面数据不完整。");
                    for (std::size_t i = 0; i < ids.size(); i += 3) {
                        const int a = vertex(ids[i]);
                        const int b = vertex(ids[i+1]);
                        surface.triangle(a,b,vertex(ids[i+2]));
                    }
                }
            };
            append(data.facePoints);
            append(data.isolatedFaces);
        });
    }

    bool prepareBaseNativeMotion(ModelData::mModelData* model,
                                 MotionModelRecord& rec,
                                 int scenarioId,
                                 MotionOcc::NativeMotionInput& input,
                                 QString& error,
                                 const std::function<void(const QString&)>& log)
    {
        try {
            syncRecordToDocument(model, rec);
            // 按需将内存内嵌资产释放到临时资产目录，确保外部清理临时目录或加载 .mxmotion 后求解零丢失
            if (!rec.embeddedAssets.isEmpty()) {
                if (!rec.extDoc.projectAssetDirectory || !rec.extDoc.projectAssetDirectory->isValid())
                    rec.extDoc.projectAssetDirectory = std::make_shared<QTemporaryDir>();
                if (rec.extDoc.projectAssetDirectory->isValid()) {
                    for (auto it = rec.embeddedAssets.constBegin(); it != rec.embeddedAssets.constEnd(); ++it) {
                        const QString existingPath = rec.extDoc.assetPath(it.key());
                        if (!existingPath.isEmpty() && QFileInfo::exists(existingPath))
                            continue;
                        const QString target = QDir(rec.extDoc.projectAssetDirectory->path()).filePath(QFileInfo(it.key()).fileName());
                        QFile out(target);
                        if (out.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                            out.write(it.value());
                            out.close();
                            rec.extDoc.projectAssetNames.insert(QFileInfo(it.key()).fileName());
                        }
                    }
                }
            }
            NativeMotionDocument workingDoc = rec.extDoc;
            QStringList oneDimLogs;
            const int syncedOneDim = MotionOneDimModelBridge::applyOneDimParametersToDocument(workingDoc, &oneDimLogs);
            if(syncedOneDim<0){
                error=oneDimLogs.join("\n");
                return false;
            }
            if (syncedOneDim > 0 && log) {
                for(const auto& line:oneDimLogs)if(line.contains("未标单位"))log(line);
                log(QStringLiteral("已同步 %1 项一维模型参数至三维机电求解器。").arg(syncedOneDim));
            }
            const auto& document = workingDoc;

            QStringList issues;
            if (!MotionOcc::validateNativeMotionDocument(document, issues))
                fail(issues.join('\n'));

            // 只过滤求解快照。保留工程中的停用约束和编号，重新启用后可原样求解。
            if (!MotionOcc::prepareActiveConstraints(workingDoc, error))
                return false;
            if (scenarioId < 0 && !document.collection("scenarios").isEmpty())
                scenarioId = document.collection("scenarios").first().toObject().value("id").toInt(-1);
            const auto sourceScenario = document.entity("scenarios", scenarioId);
            if (sourceScenario.isEmpty())
                fail(QStringLiteral("仿真方案 %1 不存在。").arg(scenarioId));

            NativeMotionInput next;
            next.document = document;
            next.scenario.id = scenarioId;
            next.scenario.name = sourceScenario.value("name").toString();
            next.scenario.duration = sourceScenario.value("endTime").toDouble(1.0);
            next.scenario.step = sourceScenario.value("stepSize").toDouble(0.01);
            const auto gravity = parseVec3(sourceScenario.value("gravity"), {0.0, 0.0, -9810.0});
            for (int i = 0; i < 3; ++i)
                next.scenario.gravityMS2[i] = gravity[i] * 0.001;
            if (!(next.scenario.duration > 0) || !(next.scenario.step > 0) ||
                std::ceil(next.scenario.duration / next.scenario.step) > 1000000)
                fail(QStringLiteral("仿真时长、步长无效或超过 1000000 步。"));

            auto* geoEngine = engineOf(model);
            auto geometry = std::make_shared<NativeMotionGeometry>();
            const QString autoDocConvention = detectDocumentAutoInertiaConvention(document);
            std::map<int, Vector3d> centers;
            for (const auto& value : document.collection("bodies")) {
                const auto source = value.toObject();
                PreparedBody body;
                body.body.id = source.value("id").toInt(-1);
                body.body.name = source.value("name").toString();
                body.body.fixed = source.value("isFixed").toBool();
                body.body.partId = document.bodyPartBindings.value(body.body.id).value(0, -1);
                QString diagnostic;
                body.properties = prepareBodyProperties(geoEngine, document, source, autoDocConvention, diagnostic);
                if (!diagnostic.isEmpty())
                    geometry->diagnostics.append(diagnostic);
                body.body.massKg = body.properties.massKg;
                centers[body.body.id] = body.properties.centerMm;
                next.bodies.push_back(body);
            }

            // 标记点表达式与动力学装配共用实际质心，几何积分结果仅写入快照。
            if (!next.document.collection("markers").isEmpty()) {
                auto data = next.document.root.value("motionData").toObject();
                auto bodies = data.value("bodies").toArray();
                for (int i = 0; i < bodies.size(); ++i) {
                    auto item = bodies.at(i).toObject();
                    const auto found = centers.find(item.value("id").toInt(-1));
                    if (found == centers.end())
                        continue;
                    const auto& c = found->second;
                    item["centerOfMass"] = QJsonObject{{"x", c[0]}, {"y", c[1]}, {"z", c[2]}};
                    bodies[i] = item;
                }
                data["bodies"] = bodies;
                next.document.root["motionData"] = data;
            }

            // STEP 导入器可能只给出翻译器名称。仅在完整、按实例排序的交换表中查找叶件。
            QMap<int,QString> instanceNames;
            const auto gx=next.document.root.value("geometryExchange").toObject();
            const auto parts=gx.value("parts").toArray();
            if (!next.document.collection("flexibleCables").isEmpty() && !parts.isEmpty() &&
                gx.value("instanceOrder")=="step" && model && model->getMeshData() && geoEngine) {
                auto& calc=geoEngine->geoCalculate();
                QVector<int> leaves;
                for (int part:model->getMeshData()->getAllPartIds()) {
                    if (!calc.getAllGeoIDByPart(part,3).empty() || !calc.getAllGeoIDByPart(part,2).empty())
                        leaves.append(part);
                }
                if (leaves.size()==parts.size()) for (int k=0;k<leaves.size();++k) {
                    const auto item=parts.at(k).toObject();
                    instanceNames.insert(leaves.at(k),item.value("name").toString().trimmed());
                }
            }
            MotionOcc::captureCableParts(*geometry,next.document,centers,
                [geoEngine](int part,const Vector3d& center) {
                    return buildWeldedMeshFromParts(geoEngine,QVector<int>{part},center);
                },[model,&instanceNames](int part) {
                    auto* mesh=model?model->getMeshData():nullptr;
                    auto* pd=mesh?mesh->_partdata.value(part,nullptr):nullptr;
                    auto label=pd?pd->getPartName().trimmed():QString();
                    const auto mapped=instanceNames.value(part);
                    if ((label.isEmpty() || label.startsWith("Open CASCADE STEP translator")) && !mapped.isEmpty())
                        label=mapped;
                    return label;
                });
            const auto ensureContactMesh = [&](int bodyId, const ContactFacetOptions& opts) -> const NativeTriangleMesh& {
                const auto existing = geometry->bodyMeshes.find(bodyId);
                if (existing != geometry->bodyMeshes.end())
                    return existing->second;
                const auto center = centers.find(bodyId);
                if (center == centers.end())
                    fail(QStringLiteral("几何约束或接触引用的运动体 %1 不存在。").arg(bodyId));
                return geometry->bodyMeshes.emplace(
                    bodyId,
                    buildWeldedMeshFromParts(geoEngine, document.bodyPartBindings.value(bodyId), center->second,
                                             nullptr, &opts, bodyId, &geometry->diagnostics)
                ).first->second;
            };

            const auto buildHighResSurfaceMesh = [&](int bodyId) -> NativeTriangleMesh {
                const auto center = centers.find(bodyId);
                if (center == centers.end())
                    fail(QStringLiteral("几何约束引用的运动体 %1 不存在。").arg(bodyId));
                return buildWeldedMeshFromParts(geoEngine, document.bodyPartBindings.value(bodyId), center->second);
            };

            std::set<int> fixedBodyIds;
            for (const auto& pb : next.bodies) {
                if (pb.body.fixed)
                    fixedBodyIds.insert(pb.body.id);
            }

            for (const auto& value : document.collection("contacts")) {
                const auto c = value.toObject();
                if (!c.value("enabled").toBool(true)) continue;
                if (c.contains("analyticContact")) continue;
                const int actionId = c.value("actionBodyId").toInt(-1);
                const int baseId = c.value("baseBodyId").toInt(-1);
                const QString geomMode = c.contains("geometryMode")
                    ? c.value("geometryMode").toString(QStringLiteral("Auto"))
                    : QStringLiteral("Auto");
                const bool forceConvexOnly = (geomMode == QLatin1String("ConvexHull"));

                ContactFacetOptions actionOpts;
                actionOpts.isContactMesh = true;
                actionOpts.isConvex = forceConvexOnly;
                actionOpts.isStatic = fixedBodyIds.count(actionId) != 0;
                actionOpts.distanceToleranceMm = c.value("actionDistanceTolerance").toDouble(0.0);
                actionOpts.angleToleranceDeg = c.value("angleTolerance").toDouble(0.0);
                actionOpts.useMaxFacetSize = c.value("actionUseMaxFacetSize").toBool(false);
                actionOpts.maxFacetSizeMm = c.value("actionMaxFacetSize").toDouble(0.0);

                ContactFacetOptions baseOpts;
                baseOpts.isContactMesh = true;
                baseOpts.isConvex = forceConvexOnly;
                baseOpts.isStatic = fixedBodyIds.count(baseId) != 0;
                baseOpts.distanceToleranceMm = c.value("baseDistanceTolerance").toDouble(0.0);
                baseOpts.angleToleranceDeg = c.value("angleTolerance").toDouble(0.0);
                baseOpts.useMaxFacetSize = c.value("baseUseMaxFacetSize").toBool(false);
                baseOpts.maxFacetSizeMm = c.value("baseMaxFacetSize").toDouble(0.0);

                ensureContactMesh(actionId, actionOpts);
                ensureContactMesh(baseId, baseOpts);
            }

            // 线缆可单独接触三维表面，无需为目标体另外创建刚体接触对。
            for (const auto& v : document.collection("flexibleCables")) {
                const auto cable = v.toObject();
                if (!cable.value("enabled").toBool(true) || !cable.value("contactEnabled").toBool(false)) continue;
                for (const auto& entry : centers) {
                    const int id = entry.first;
                    if (document.bodyPartBindings.value(id).isEmpty() || !MotionOcc::cableUsesContactBody(cable, id)) continue;
                    ensureContactMesh(id, ContactFacetOptions{});
                }
            }

            for (const auto& value : document.collection("joints")) {
                const auto joint = value.toObject();
                const auto type = joint.value("jointType").toString();
                const int id = joint.value("id").toInt();
                const int a = joint.value("actionBodyId").toInt(-1);
                const int b = joint.value("baseBodyId").toInt(-1);

                if (type == "PointOnSurface") {
                    if (!centers.count(b))
                        fail(QStringLiteral("点在面上副 %1 未指定有效基本体。").arg(id));
                    auto& prepared = geometry->joints[id];
                    const auto p = parseVec3(joint.value("origin"));
                    const auto faceArr = joint.value("surfaceFaceIds").toArray();
                    if (faceArr.isEmpty()) {
                        prepared.surface = buildHighResSurfaceMesh(b);
                    } else {
                        const std::set<int> faceFilter = resolveBodySurfaceFaces(
                            geoEngine, document.bodyPartBindings.value(b), faceArr, centers.at(b), p);
                        prepared.surface = buildWeldedMeshFromParts(geoEngine, document.bodyPartBindings.value(b), centers.at(b), &faceFilter);
                    }
                    double maxEdge = 0.0;
                    const auto& mesh = prepared.surface;
                    for (std::size_t t = 0; t + 2 < mesh.triangles.size(); t += 3) {
                        for (int e = 0; e < 3; ++e) {
                            const int i = 3 * mesh.triangles[t + e];
                            const int j = 3 * mesh.triangles[t + (e + 1) % 3];
                            maxEdge = std::max(maxEdge, std::hypot(mesh.nodes[i] - mesh.nodes[j],
                                                                   mesh.nodes[i + 1] - mesh.nodes[j + 1],
                                                                   mesh.nodes[i + 2] - mesh.nodes[j + 2]));
                        }
                    }
                    const double dist = pointToMeshDistance(p, centers.at(b), mesh);
                    checkInitialDistance(id, QStringLiteral("点在面上"), dist, std::max(0.5, 0.5 * maxEdge));
                } else if (type == "PointOnCurve") {
                    if (!centers.count(b))
                        fail(QStringLiteral("点在线上副 %1 未指定有效基本体。").arg(id));
                    const auto p = parseVec3(joint.value("origin"));
                    const QJsonArray resolvedEdges = resolveBodyCurveEdges(
                        geoEngine, document.bodyPartBindings.value(b), joint.value("curveEdgeIds").toArray(), p);
                    double length = 0.0;
                    std::vector<Eigen::Vector3d> poly;
                    geometry->joints[id].curveJ = sampleCurveFromEdges(geoEngine, resolvedEdges, centers.at(b), length, poly);
                    checkInitialDistance(id, QStringLiteral("点在线上"), pointToPolylineDistance(p, poly), std::max(0.1, 0.002 * length));
                } else if (type == "CurveOnCurve") {
                    if (!centers.count(a) || !centers.count(b))
                        fail(QStringLiteral("线在线上副 %1 未指定有效的动作体和基本体。").arg(id));
                    const auto p = parseVec3(joint.value("origin"));
                    const QJsonArray resolvedI = resolveBodyCurveEdges(
                        geoEngine, document.bodyPartBindings.value(a), joint.value("curveIEdgeIds").toArray(), p);
                    const QJsonArray resolvedJ = resolveBodyCurveEdges(
                        geoEngine, document.bodyPartBindings.value(b), joint.value("curveJEdgeIds").toArray(), p);
                    double lenI = 0.0, lenJ = 0.0;
                    std::vector<Eigen::Vector3d> polyI, polyJ;
                    auto& prepared = geometry->joints[id];
                    prepared.curveI = sampleCurveFromEdges(geoEngine, resolvedI, centers.at(a), lenI, polyI);
                    prepared.curveJ = sampleCurveFromEdges(geoEngine, resolvedJ, centers.at(b), lenJ, polyJ);
                    checkInitialDistance(id, QStringLiteral("线在线上"), polylineToPolylineDistance(polyI, polyJ), 0.2);
                }
            }

            for (const auto& value : document.collection("autoFlexBodies")) {
                const auto definition = value.toObject();
                if (definition.value("enabled").toBool(true))
                    geometry->flexBodies.push_back(prepareBaseFlex(model, document, definition, log));
            }
            prepareIndependentInterfaces(next, *geometry);
            next.geometry = std::move(geometry);
            if (!prepareAdvanced(model, next, error)) return false;
            input = std::move(next);
            error.clear();
            return true;
        } catch (const std::exception& e) {
            error = QString::fromUtf8(e.what());
        } catch (...) {
            error = QStringLiteral("运动模型前处理准备失败。");
        }
        return false;
    }

    bool prepareSingleAutoFlexInput(ModelData::mModelData* model,
                                    MotionModelRecord& rec,
                                    int flexId,
                                    MotionOcc::NativeMotionInput& input,
                                    QString& error,
                                    const std::function<void(const QString&)>& log)
    {
        syncRecordToDocument(model, rec);
        return prepareAutoFlexDefinition(model, rec.extDoc, rec.extDoc.entity("autoFlexBodies", flexId), input, error, log);
    }

    bool prepareAutoFlexDefinition(ModelData::mModelData* model, const MotionOcc::NativeMotionDocument& document,
                                   const QJsonObject& definition, MotionOcc::NativeMotionInput& input, QString& error,
                                   const std::function<void(const QString&)>& log)
    {
        try {
            if (definition.isEmpty())
                fail(QStringLiteral("自动柔性体不存在。"));

            NativeMotionInput next;
            next.document = document;
            if (!MotionOcc::prepareActiveConstraints(next.document, error))
                return false;
            auto* geoEngine = engineOf(model);
            auto geometry = std::make_shared<NativeMotionGeometry>();
            const QString autoDocConvention = detectDocumentAutoInertiaConvention(document);
            for (const auto& value : document.collection("bodies")) {
                const auto source = value.toObject();
                PreparedBody body;
                body.body.id = source.value("id").toInt(-1);
                body.body.name = source.value("name").toString();
                body.body.fixed = source.value("isFixed").toBool();
                body.body.partId = document.bodyPartBindings.value(body.body.id).value(0, -1);
                QString diag;
                body.properties = prepareBodyProperties(geoEngine, document, source, autoDocConvention, diag);
                body.body.massKg = body.properties.massKg;
                next.bodies.push_back(body);
            }
            geometry->flexBodies.push_back(prepareBaseFlex(model, next.document, definition, log));
            prepareIndependentInterfaces(next, *geometry);
            next.geometry = std::move(geometry);
            input = std::move(next);
            error.clear();
            return true;
        } catch (const std::exception& e) {
            error = QString::fromUtf8(e.what());
        } catch (...) {
            error = QStringLiteral("模态检查前处理失败。");
        }
        return false;
    }

    QStringList syncSolvedResultToScenario(ModelData::mModelData* model,
                                           MotionModelRecord& rec,
                                           int scenarioId,
                                           const MotionOcc::NativeMotionInput& input,
                                           const MotionOcc::RigidResult& result)
    {
        Q_UNUSED(model);
        if (result.frames.empty()) return {};
        auto prev = rec.solvedResults.find(scenarioId);
        auto oldInput = rec.solvedInputs.find(scenarioId);
        if (prev != rec.solvedResults.end() && prev->second && oldInput != rec.solvedInputs.end() &&
            oldInput->second && !prev->second->frames.empty() && prev->second.get() != &result &&
            (result.runId.isEmpty() || prev->second->runId != result.runId)) {
            rec.history.push_back({prev->second, oldInput->second});
        }
        auto* scenario = rec.scenarios.getData(scenarioId);
        if (!scenario)
            return {};

        constexpr double kDegToRad = 3.14159265358979323846 / 180.0;
        const auto qvec3 = [](const Vector3d& v) { return QVector3D(v[0], v[1], v[2]); };

        using ChannelKey = std::tuple<QString, int, QString>;
        std::map<ChannelKey, const ResultChannel*> channels;
        for (const auto& c : result.channels) {
            const ChannelKey key{c.sourceType, c.sourceId, c.variable};
            const auto ins = channels.emplace(key, &c);
            if (!ins.second)
                ins.first->second = nullptr;
        }

        const std::size_t frameCount = result.frames.size();
        QSet<QString> unavailable;
        const auto findChannel = [&](const QString& source, int id, const QString& var) -> const ResultChannel* {
            const auto it = channels.find({source, id, var});
            return it == channels.end() ? nullptr : it->second;
        };
        struct BoundChan {
            const double* data = nullptr;
            int comps = 1;
            QString keyText;
        };
        const auto bindChan = [&](const QString& source, int id, const QString& var,
                                  int comps = 1, const QString& unit = {}) -> BoundChan {
            BoundChan bc;
            bc.comps = comps;
            bc.keyText = QStringLiteral("%1/%2/%3").arg(source).arg(id).arg(var);
            const auto* c = findChannel(source, id, var);
            if (!c || comps <= 0 || c->components != comps ||
                c->values.size() != frameCount * std::size_t(comps) ||
                (!unit.isEmpty() && c->unit != unit)) {
                if (frameCount > 0)
                    unavailable.insert(bc.keyText);
                return bc;
            }
            bc.data = c->values.data();
            return bc;
        };
        const auto evalScalar = [&](const BoundChan& bc, std::size_t frame, int comp = 0) -> double {
            if (!bc.data)
                return std::numeric_limits<double>::quiet_NaN();
            const double val = bc.data[frame * std::size_t(bc.comps) + comp];
            if (!std::isfinite(val)) {
                unavailable.insert(bc.keyText);
                return std::numeric_limits<double>::quiet_NaN();
            }
            return val;
        };
        const auto evalVec3 = [&](const BoundChan& bc, std::size_t frame) -> QVector3D {
            if (!bc.data) {
                const float nanF = std::numeric_limits<float>::quiet_NaN();
                return QVector3D(nanF, nanF, nanF);
            }
            const std::size_t base = frame * 3;
            const double x = bc.data[base], y = bc.data[base + 1], z = bc.data[base + 2];
            if (!std::isfinite(x) || !std::isfinite(y) || !std::isfinite(z)) {
                unavailable.insert(bc.keyText);
                return QVector3D(std::isfinite(x) ? float(x) : std::numeric_limits<float>::quiet_NaN(),
                                 std::isfinite(y) ? float(y) : std::numeric_limits<float>::quiet_NaN(),
                                 std::isfinite(z) ? float(z) : std::numeric_limits<float>::quiet_NaN());
            }
            return QVector3D(float(x), float(y), float(z));
        };
        const QString uDeg = QString::fromUtf8("\xC2\xB0");
        const QString uDegS = QString::fromUtf8("\xC2\xB0/s");
        const QString uDegS2 = QString::fromUtf8("\xC2\xB0/s\xC2\xB2");
        const QString uMmS2 = QString::fromUtf8("mm/s\xC2\xB2");
        const QString uNmm = QString::fromUtf8("N\xC2\xB7mm");
        struct BoundMarkerChans {
            int id = -1;
            BoundChan pos, rot, vel, acc, angVel, angAcc;
        };
        const auto bindMarker = [&](const QString& source, int id, const QString& suffix = {}) -> BoundMarkerChans {
            BoundMarkerChans bm;
            bm.id = id;
            bm.pos = bindChan(source, id, QStringLiteral("Position") + suffix, 3, QStringLiteral("mm"));
            bm.rot = bindChan(source, id, QStringLiteral("Rotation") + suffix, 3, uDeg);
            bm.vel = bindChan(source, id, QStringLiteral("Velocity") + suffix, 3, QStringLiteral("mm/s"));
            bm.acc = bindChan(source, id, QStringLiteral("Acceleration") + suffix, 3, uMmS2);
            bm.angVel = bindChan(source, id, QStringLiteral("AngularVelocity") + suffix, 3, uDegS);
            bm.angAcc = bindChan(source, id, QStringLiteral("AngularAcceleration") + suffix, 3, uDegS2);
            return bm;
        };
        const auto evalMarker = [&](const BoundMarkerChans& bm, std::size_t frame) -> mMotionMarkerFrame {
            mMotionMarkerFrame m;
            m.m_markerId = bm.id;
            m.m_worldPosition = evalVec3(bm.pos, frame);
            m.m_worldRotation = QQuaternion::fromEulerAngles(evalVec3(bm.rot, frame));
            m.m_linearVelocity = evalVec3(bm.vel, frame);
            m.m_linearAcceleration = evalVec3(bm.acc, frame);
            m.m_angularVelocity = evalVec3(bm.angVel, frame) * float(kDegToRad);
            m.m_angularAcceleration = evalVec3(bm.angAcc, frame) * float(kDegToRad);
            return m;
        };
        const auto readScalar = [&](const QString& source, int id, const QString& var,
                                    std::size_t frame, int comp = 0, int comps = 1, const QString& unit = {}) -> double {
            const auto* c = findChannel(source, id, var);
            if (!c || comp < 0 || c->components != comps || comp >= comps ||
                frame >= frameCount || c->values.size() != frameCount * std::size_t(comps) ||
                (!unit.isEmpty() && c->unit != unit)) {
                unavailable.insert(QStringLiteral("%1/%2/%3").arg(source).arg(id).arg(var));
                return std::numeric_limits<double>::quiet_NaN();
            }
            const double val = c->values[frame * std::size_t(comps) + comp];
            if (!std::isfinite(val)) {
                unavailable.insert(QStringLiteral("%1/%2/%3").arg(source).arg(id).arg(var));
                return std::numeric_limits<double>::quiet_NaN();
            }
            return val;
        };
        const auto readVec3 = [&](const QString& source, int id, const QString& var,
                                  std::size_t frame, const QString& unit = {}) -> QVector3D {
            return QVector3D(readScalar(source, id, var, frame, 0, 3, unit),
                             readScalar(source, id, var, frame, 1, 3, unit),
                             readScalar(source, id, var, frame, 2, 3, unit));
        };
        const auto readMarker = [&](const QString& source, int id, std::size_t frame, const QString& suffix = {}) -> mMotionMarkerFrame {
            mMotionMarkerFrame m;
            m.m_markerId = id;
            m.m_worldPosition = readVec3(source, id, "Position" + suffix, frame, "mm");
            m.m_worldRotation = QQuaternion::fromEulerAngles(readVec3(source, id, "Rotation" + suffix, frame, QStringLiteral("°")));
            m.m_linearVelocity = readVec3(source, id, "Velocity" + suffix, frame, "mm/s");
            m.m_linearAcceleration = readVec3(source, id, "Acceleration" + suffix, frame, QStringLiteral("mm/s²"));
            m.m_angularVelocity = readVec3(source, id, "AngularVelocity" + suffix, frame, QStringLiteral("°/s")) * kDegToRad;
            m.m_angularAcceleration = readVec3(source, id, "AngularAcceleration" + suffix, frame, QStringLiteral("°/s²")) * kDegToRad;
            return m;
        };
        const auto idsOf = [&](const QString& source) {
            std::set<int> out;
            for (const auto& kv : channels)
                if (std::get<0>(kv.first) == source)
                    out.insert(std::get<1>(kv.first));
            return out;
        };

        auto typed = std::make_unique<mMotionResultData>();
        struct BoundBodyChans {
            bool hasInitial = false;
            QVector3D initial;
            BoundChan acc, angAcc, pe, ke;
        };
        std::map<int, BoundBodyChans> bodyChans;
        for (const auto& prepared : input.bodies) {
            BoundBodyChans bbc;
            bbc.hasInitial = true;
            bbc.initial = qvec3(prepared.properties.centerMm);
            bbc.acc = bindChan(QStringLiteral("bodies"), prepared.body.id, QStringLiteral("Acceleration"), 3, uMmS2);
            bbc.angAcc = bindChan(QStringLiteral("bodies"), prepared.body.id, QStringLiteral("AngularAcceleration"), 3, uDegS2);
            bbc.pe = bindChan(QStringLiteral("bodies"), prepared.body.id, QStringLiteral("PotentialEnergy"), 1, QStringLiteral("J"));
            bbc.ke = bindChan(QStringLiteral("bodies"), prepared.body.id, QStringLiteral("KineticEnergy"), 1, QStringLiteral("J"));
            bodyChans.emplace(prepared.body.id, std::move(bbc));
        }

        const auto markerIds = idsOf("markers"), jointIds = idsOf("joints"),
                   couplingIds = idsOf("couplings"), driveIds = idsOf("drives");
        std::vector<BoundMarkerChans> boundMarkers;
        boundMarkers.reserve(markerIds.size());
        for (int id : markerIds)
            boundMarkers.push_back(bindMarker(QStringLiteral("markers"), id));

        struct BoundJointChans {
            int id = -1;
            BoundMarkerChans nodeI, nodeJ;
            BoundChan reactF, reactT;
        };
        const auto bindJointSet = [&](const QString& col, const std::set<int>& ids) {
            std::vector<BoundJointChans> out;
            out.reserve(ids.size());
            for (int id : ids) {
                BoundJointChans bjc;
                bjc.id = id;
                bjc.nodeI = bindMarker(col, id);
                bjc.nodeJ = bindMarker(col, id, QStringLiteral("J"));
                bjc.reactF = bindChan(col, id, QStringLiteral("ReactionForce"), 3, QStringLiteral("N"));
                bjc.reactT = bindChan(col, id, QStringLiteral("ReactionTorque"), 3, uNmm);
                out.push_back(std::move(bjc));
            }
            return out;
        };
        const auto boundJoints = bindJointSet(QStringLiteral("joints"), jointIds);
        const auto boundCouplings = bindJointSet(QStringLiteral("couplings"), couplingIds);

        struct BoundDriveChans {
            int id = -1;
            bool isRot = false;
            BoundMarkerChans absCoord;
            BoundChan val, spd, acc, actF, actT, reactF, reactT;
        };
        std::vector<BoundDriveChans> boundDrives;
        boundDrives.reserve(driveIds.size());
        for (int id : driveIds) {
            BoundDriveChans bdc;
            bdc.id = id;
            bdc.isRot = input.document.entity("drives", id).value("motionType").toString() == QLatin1String("Rotation");
            bdc.absCoord = bindMarker(QStringLiteral("drives"), id);
            bdc.val = bindChan(QStringLiteral("drives"), id,
                               findChannel("drives", id, "ImposedValue") ? QStringLiteral("ImposedValue") : QStringLiteral("Coordinate"),
                               1, bdc.isRot ? uDeg : QStringLiteral("mm"));
            bdc.spd = bindChan(QStringLiteral("drives"), id,
                               findChannel("drives", id, "ImposedSpeed") ? QStringLiteral("ImposedSpeed") : QStringLiteral("Rate"),
                               1, bdc.isRot ? uDegS : QStringLiteral("mm/s"));
            bdc.acc = bindChan(QStringLiteral("drives"), id,
                               findChannel("drives", id, "ImposedAcc") ? QStringLiteral("ImposedAcc") : QStringLiteral("CoordinateAcceleration"),
                               1, bdc.isRot ? uDegS2 : uMmS2);
            bdc.actF = bindChan(QStringLiteral("drives"), id, QStringLiteral("ActuationForce"), 3, QStringLiteral("N"));
            bdc.actT = bindChan(QStringLiteral("drives"), id, QStringLiteral("ActuationTorque"), 3, uNmm);
            bdc.reactF = bindChan(QStringLiteral("drives"), id, QStringLiteral("ReactionForce"), 3, QStringLiteral("N"));
            bdc.reactT = bindChan(QStringLiteral("drives"), id, QStringLiteral("ReactionTorque"), 3, uNmm);
            boundDrives.push_back(std::move(bdc));
        }

        typed->m_frames.reserve(frameCount);

        for (std::size_t idx = 0; idx < frameCount; ++idx) {
            const auto& srcFrame = result.frames[idx];
            mMotionFrame frame;
            frame.m_time = srcFrame.seconds;

            for (const auto& body : srcFrame.bodies) {
                const int id = body.bodyId;
                auto bcIt = bodyChans.find(id);
                if (bcIt == bodyChans.end()) {
                    BoundBodyChans bbc;
                    const float nanF = std::numeric_limits<float>::quiet_NaN();
                    bbc.initial = QVector3D(nanF, nanF, nanF);
                    bbc.acc = bindChan(QStringLiteral("bodies"), id, QStringLiteral("Acceleration"), 3, uMmS2);
                    bbc.angAcc = bindChan(QStringLiteral("bodies"), id, QStringLiteral("AngularAcceleration"), 3, uDegS2);
                    bbc.pe = bindChan(QStringLiteral("bodies"), id, QStringLiteral("PotentialEnergy"), 1, QStringLiteral("J"));
                    bbc.ke = bindChan(QStringLiteral("bodies"), id, QStringLiteral("KineticEnergy"), 1, QStringLiteral("J"));
                    bcIt = bodyChans.emplace(id, std::move(bbc)).first;
                }
                const auto& bbc = bcIt->second;
                const QVector3D initial = bbc.initial;
                const auto q = body.rotation;
                const QQuaternion rot(q[0], q[1], q[2], q[3]);
                if (bbc.hasInitial) {
                    QMatrix4x4 xf;
                    xf.translate(qvec3(body.positionMm));
                    xf.rotate(rot);
                    xf.translate(-initial);
                    frame.m_bodyTransforms.emplace_hint(frame.m_bodyTransforms.end(), id, xf);
                }

                mMotionBodyFrame bf;
                bf.m_position = qvec3(body.positionMm);
                bf.m_rotation = rot;
                bf.m_velocity = qvec3(body.velocityMmS);
                bf.m_acceleration = evalVec3(bbc.acc, idx);
                bf.m_displacement = bf.m_position - initial;
                bf.m_angularVelocity = qvec3(body.angularVelocityDegS) * float(kDegToRad);
                bf.m_angularAcceleration = evalVec3(bbc.angAcc, idx) * float(kDegToRad);
                bf.m_potentialEnergy = evalScalar(bbc.pe, idx);
                bf.m_kineticEnergy = evalScalar(bbc.ke, idx);
                frame.m_bodyFrames.emplace_hint(frame.m_bodyFrames.end(), id, bf);
            }

            for (const auto& bm : boundMarkers)
                frame.m_markerFrames.emplace_hint(frame.m_markerFrames.end(), bm.id, evalMarker(bm, idx));

            const auto fillJointFrames = [&](const std::vector<BoundJointChans>& src, std::map<int, mMotionJointFrame>& dst) {
                for (const auto& bjc : src) {
                    mMotionJointFrame jf;
                    jf.m_nodeI = evalMarker(bjc.nodeI, idx);
                    jf.m_nodeJ = evalMarker(bjc.nodeJ, idx);
                    jf.m_reactionForce = evalVec3(bjc.reactF, idx);
                    jf.m_reactionTorque = evalVec3(bjc.reactT, idx);
                    dst.emplace_hint(dst.end(), bjc.id, jf);
                }
            };
            fillJointFrames(boundJoints, frame.m_jointFrames);
            fillJointFrames(boundCouplings, frame.m_couplingFrames);

            for (const auto& bdc : boundDrives) {
                mMotionDriveFrame df;
                df.m_absCoord = evalMarker(bdc.absCoord, idx);
                df.m_isRotation = bdc.isRot;
                df.m_imposedValue = evalScalar(bdc.val, idx);
                df.m_imposedSpeed = evalScalar(bdc.spd, idx);
                df.m_imposedAcc = evalScalar(bdc.acc, idx);
                df.m_actuationForce = evalVec3(bdc.actF, idx);
                df.m_actuationTorque = evalVec3(bdc.actT, idx);
                df.m_reactionForce = evalVec3(bdc.reactF, idx);
                df.m_reactionTorque = evalVec3(bdc.reactT, idx);
                frame.m_driveFrames.emplace_hint(frame.m_driveFrames.end(), bdc.id, df);
            }

            typed->m_frames.push_back(std::move(frame));
        }

        for (int id : idsOf("controllers")) {
            for (std::size_t i = 0; i < frameCount; ++i) {
                mMotionPidSample p;
                p.m_time = result.frames[i].seconds;
                p.m_target = readScalar("controllers", id, "PidTarget", i);
                p.m_feedback = readScalar("controllers", id, "PidFeedback", i);
                p.m_error = readScalar("controllers", id, "PidError", i);
                p.m_output = readScalar("controllers", id, "PidOutput", i);
                typed->m_pidHistories[id].push_back(p);
            }
        }

        for (const auto& source : result.flexBodies) {
            const auto autoSource = rec.extDoc.entity("autoFlexBodies", source.flexId);
            const bool ownAuto = autoSource.value("enabled").toBool(true)
                && autoSource.value("targetBodyId").toInt(-1) == source.bodyId;
            const QString col = source.modalBasis.kind == "MNF" && !ownAuto ? "importedMnfBodies" : "autoFlexBodies";
            mMotionFlexBodyData f;
            f.m_bodyId = source.bodyId;
            if (source.bodyId <= -30000) {
                const int cableId = -30000 - source.bodyId;
                const auto tc = rec.extDoc.entity(QStringLiteral("tensionCables"), cableId);
                f.m_name = tc.value("name").toString().trimmed();
                if (f.m_name.isEmpty())
                    f.m_name = QStringLiteral("只拉绳索_%1").arg(cableId);
            } else if (source.bodyId <= -20000) {
                const int cableId = -20000 - source.bodyId;
                const auto pc = rec.extDoc.entity(QStringLiteral("pulleyCables"), cableId);
                f.m_name = pc.value("name").toString().trimmed();
                if (f.m_name.isEmpty())
                    f.m_name = QStringLiteral("滑轮拉索_%1").arg(cableId);
            } else if (source.bodyId <= -10000) {
                const int cableId = -10000 - source.bodyId;
                const auto fc = rec.extDoc.entity(QStringLiteral("flexibleCables"), cableId);
                f.m_name = fc.value("name").toString().trimmed();
                if (f.m_name.isEmpty())
                    f.m_name = QStringLiteral("柔性线缆_%1").arg(cableId);
            } else {
                const auto directEntity = rec.extDoc.entity(col, source.flexId);
                if (directEntity.value("enabled").toBool(true)
                    && directEntity.value("targetBodyId").toInt(-1) == source.bodyId) {
                    f.m_name = directEntity.value("name").toString().trimmed();
                }
                if (f.m_name.isEmpty()) {
                    for (const char* fallbackCol : { "autoFlexBodies", "importedMnfBodies" }) {
                        for (const auto& val : rec.extDoc.collection(QLatin1String(fallbackCol))) {
                            const auto obj = val.toObject();
                            if (obj.value("enabled").toBool(true)
                                && obj.value("targetBodyId").toInt(-1) == source.bodyId) {
                                f.m_name = obj.value("name").toString().trimmed();
                                if (!f.m_name.isEmpty())
                                    break;
                            }
                        }
                        if (!f.m_name.isEmpty())
                            break;
                    }
                }
                if (f.m_name.isEmpty())
                    f.m_name = rec.extDoc.entity("bodies", source.bodyId).value("name").toString().trimmed();
            }
            f.m_nodeX0 = QVector<double>::fromStdVector(source.referenceNodes);
            f.m_tetIds = QVector<int>::fromStdVector(source.tetrahedra);
            f.m_surfaceTris = QVector<int>::fromStdVector(source.surfaceTriangles);
            f.m_psi = QVector<double>::fromStdVector(source.psiInternal);
            f.m_nModes = source.modeCount;
            f.m_nInterfaces = source.interfaceCount;
            f.m_interfacePose0 = QVector<double>::fromStdVector(source.initialInterfacePoses);
            const bool renderModalValues=MotionOcc::supportsCableStress(result,source.bodyId,input.document);
            const std::size_t flexFrames = std::max(source.modalCoordinates.size(), source.nodePositions.size());
            for (std::size_t i = 0; i < flexFrames && i < frameCount; ++i) {
                mMotionFlexFrame ff;
                ff.m_time = result.frames[i].seconds;
                if (renderModalValues && i < source.modalCoordinates.size())
                    ff.m_modalQ = QVector<double>::fromStdVector(source.modalCoordinates[i]);
                if (i < source.interfacePoses.size())
                    ff.m_interfacePose = QVector<double>::fromStdVector(source.interfacePoses[i]);
                if (i < source.nodePositions.size())
                    ff.m_nodePositions = QVector<double>::fromStdVector(source.nodePositions[i]);
                f.m_frames.append(ff);
            }
            typed->m_flexBodies.append(f);
        }

        rec.solvedResults[scenario->getId()] = std::make_shared<MotionOcc::RigidResult>(result);
        rec.solvedInputs[scenario->getId()] = std::make_shared<MotionOcc::NativeMotionInput>(input);
        scenario->attachResult(typed.release());
        QStringList missing = unavailable.values();
        missing.sort();
        return missing;
    }
}
