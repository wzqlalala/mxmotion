#pragma execution_character_set("utf-8")

#include "MotionContactBatchBuilder.h"

#include "MotionJsonBridge.h"
#include "MotionModelStore.h"
#include "MotionWorkbenchSignals.h"
#include "mMotionRefMap.h"

#include "mGeoEngineData.h"
#include "mGeoEngineHandle.h"
#include "mGeoNPDPart.h"
#include "mGeoPartManager.h"
#include "mMapRelationManager.h"
#include "mMeshData.h"
#include "mModelData.h"

#include "mMotionBody.h"
#include "mMotionBodyManager.h"
#include "mMotionContact.h"
#include "mMotionContactManager.h"
#include "mMotionJointManager.h"

#include <Eigen/Dense>

#include <QJsonArray>
#include <QJsonObject>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <set>

using namespace MxFunctions;
using namespace MechMotionData;

namespace MxMotionExt
{
    namespace
    {
        constexpr double kEps = 1e-12;

        inline GeoNeutralData::GN_Point toGnPt(const Eigen::Vector3d& p)
        {
            return GeoNeutralData::GN_Point(p.x(), p.y(), p.z());
        }

        inline Eigen::Vector3d toEigVec(const GeoNeutralData::GN_Point& p)
        {
            return Eigen::Vector3d(p.x(), p.y(), p.z());
        }

        struct TriBvhNode
        {
            Eigen::Vector3d aabbMin{0.0, 0.0, 0.0};
            Eigen::Vector3d aabbMax{0.0, 0.0, 0.0};
            int left = -1;
            int right = -1;
            int start = 0;
            int count = 0;
        };

        struct BodyProximityShape
        {
            int bodyId = -1;
            QString bodyName;
            bool isFixed = false;
            std::vector<int> partIds;
            std::vector<int> solidIds;
            Eigen::Vector3d aabbMin{1e300, 1e300, 1e300};
            Eigen::Vector3d aabbMax{-1e300, -1e300, -1e300};
            std::vector<Eigen::Vector3d> vertices;
            std::vector<std::array<int, 3>> triangles;
            std::vector<int> triangleFaceIds;
            std::vector<int> primOrder;
            std::vector<TriBvhNode> bvh;

            bool validBounds() const
            {
                return aabbMin.x() <= aabbMax.x() && aabbMin.y() <= aabbMax.y() && aabbMin.z() <= aabbMax.z();
            }
        };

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

        Eigen::Vector3d closestPointOnTriangle3D(const Eigen::Vector3d& p,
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

            const double denom = va + vb + vc;
            if (std::abs(denom) <= kEps)
                return a;
            const double inv = 1.0 / denom;
            return a + ab * (vb * inv) + ac * (vc * inv);
        }

        void buildBodyBvh(BodyProximityShape& shape)
        {
            shape.bvh.clear();
            shape.primOrder.clear();
            const int nTris = static_cast<int>(shape.triangles.size());
            if (nTris <= 0)
                return;

            shape.primOrder.resize(static_cast<std::size_t>(nTris));
            std::iota(shape.primOrder.begin(), shape.primOrder.end(), 0);
            std::vector<Eigen::Vector3d> tMin(static_cast<std::size_t>(nTris));
            std::vector<Eigen::Vector3d> tMax(static_cast<std::size_t>(nTris));
            std::vector<Eigen::Vector3d> tCtr(static_cast<std::size_t>(nTris));
            for (int i = 0; i < nTris; ++i)
            {
                const auto& tri = shape.triangles[static_cast<std::size_t>(i)];
                const Eigen::Vector3d& v0 = shape.vertices[static_cast<std::size_t>(tri[0])];
                const Eigen::Vector3d& v1 = shape.vertices[static_cast<std::size_t>(tri[1])];
                const Eigen::Vector3d& v2 = shape.vertices[static_cast<std::size_t>(tri[2])];
                tMin[static_cast<std::size_t>(i)] = v0.cwiseMin(v1).cwiseMin(v2);
                tMax[static_cast<std::size_t>(i)] = v0.cwiseMax(v1).cwiseMax(v2);
                tCtr[static_cast<std::size_t>(i)] = (v0 + v1 + v2) / 3.0;
            }

            shape.bvh.reserve(static_cast<std::size_t>(2 * nTris));
            auto buildRec = [&](auto& self, int begin, int end) -> int {
                const int nodeIdx = static_cast<int>(shape.bvh.size());
                shape.bvh.push_back(TriBvhNode{});

                Eigen::Vector3d bLo(1e300, 1e300, 1e300), bHi(-1e300, -1e300, -1e300);
                Eigen::Vector3d cLo(1e300, 1e300, 1e300), cHi(-1e300, -1e300, -1e300);
                for (int i = begin; i < end; ++i)
                {
                    const int tid = shape.primOrder[static_cast<std::size_t>(i)];
                    bLo = bLo.cwiseMin(tMin[static_cast<std::size_t>(tid)]);
                    bHi = bHi.cwiseMax(tMax[static_cast<std::size_t>(tid)]);
                    cLo = cLo.cwiseMin(tCtr[static_cast<std::size_t>(tid)]);
                    cHi = cHi.cwiseMax(tCtr[static_cast<std::size_t>(tid)]);
                }
                shape.bvh[static_cast<std::size_t>(nodeIdx)].aabbMin = bLo;
                shape.bvh[static_cast<std::size_t>(nodeIdx)].aabbMax = bHi;

                const int count = end - begin;
                if (count <= 6)
                {
                    shape.bvh[static_cast<std::size_t>(nodeIdx)].start = begin;
                    shape.bvh[static_cast<std::size_t>(nodeIdx)].count = count;
                    return nodeIdx;
                }

                const Eigen::Vector3d span = cHi - cLo;
                int axis = 0;
                if (span.y() > span.x()) axis = 1;
                if (span.z() > span[axis]) axis = 2;
                const int mid = begin + count / 2;
                std::nth_element(
                    shape.primOrder.begin() + begin,
                    shape.primOrder.begin() + mid,
                    shape.primOrder.begin() + end,
                    [&](int a, int b) {
                        return tCtr[static_cast<std::size_t>(a)][axis] < tCtr[static_cast<std::size_t>(b)][axis];
                    });
                const int lc = self(self, begin, mid);
                const int rc = self(self, mid, end);
                shape.bvh[static_cast<std::size_t>(nodeIdx)].left = lc;
                shape.bvh[static_cast<std::size_t>(nodeIdx)].right = rc;
                return nodeIdx;
            };
            buildRec(buildRec, 0, nTris);
        }

        double queryClosestPointOnBvh(const BodyProximityShape& shape,
                                      const Eigen::Vector3d& queryPt,
                                      Eigen::Vector3d& outClosest,
                                      int* outFaceId = nullptr)
        {
            if (shape.bvh.empty() || shape.triangles.empty())
            {
                // 仅包围盒兜底：点到 AABB 最近点
                Eigen::Vector3d clamped = queryPt.cwiseMax(shape.aabbMin).cwiseMin(shape.aabbMax);
                outClosest = clamped;
                if (outFaceId) *outFaceId = -1;
                return (queryPt - clamped).norm();
            }

            auto ptBoxDistSq = [](const Eigen::Vector3d& p, const Eigen::Vector3d& lo, const Eigen::Vector3d& hi) {
                double d2 = 0.0;
                for (int k = 0; k < 3; ++k)
                {
                    if (p[k] < lo[k]) { const double d = lo[k] - p[k]; d2 += d * d; }
                    else if (p[k] > hi[k]) { const double d = p[k] - hi[k]; d2 += d * d; }
                }
                return d2;
            };

            double bestD2 = std::numeric_limits<double>::infinity();
            Eigen::Vector3d bestQ = shape.vertices.front();
            int bestTri = -1;

            int stackBuf[96];
            int sp = 0;
            stackBuf[sp++] = 0;
            while (sp > 0)
            {
                const int idx = stackBuf[--sp];
                const TriBvhNode& nd = shape.bvh[static_cast<std::size_t>(idx)];
                if (ptBoxDistSq(queryPt, nd.aabbMin, nd.aabbMax) > bestD2)
                    continue;
                if (nd.count > 0)
                {
                    for (int i = 0; i < nd.count; ++i)
                    {
                        const int tid = shape.primOrder[static_cast<std::size_t>(nd.start + i)];
                        const auto& tri = shape.triangles[static_cast<std::size_t>(tid)];
                        const Eigen::Vector3d q = closestPointOnTriangle3D(
                            queryPt,
                            shape.vertices[static_cast<std::size_t>(tri[0])],
                            shape.vertices[static_cast<std::size_t>(tri[1])],
                            shape.vertices[static_cast<std::size_t>(tri[2])]);
                        const double d2 = (queryPt - q).squaredNorm();
                        if (d2 < bestD2)
                        {
                            bestD2 = d2;
                            bestQ = q;
                            bestTri = tid;
                        }
                    }
                }
                else
                {
                    const int lc = nd.left, rc = nd.right;
                    if (lc >= 0 && rc >= 0 && sp + 2 <= 96)
                    {
                        const double dl = ptBoxDistSq(queryPt, shape.bvh[static_cast<std::size_t>(lc)].aabbMin, shape.bvh[static_cast<std::size_t>(lc)].aabbMax);
                        const double dr = ptBoxDistSq(queryPt, shape.bvh[static_cast<std::size_t>(rc)].aabbMin, shape.bvh[static_cast<std::size_t>(rc)].aabbMax);
                        if (dl < dr)
                        {
                            if (dr <= bestD2) stackBuf[sp++] = rc;
                            if (dl <= bestD2) stackBuf[sp++] = lc;
                        }
                        else
                        {
                            if (dl <= bestD2) stackBuf[sp++] = lc;
                            if (dr <= bestD2) stackBuf[sp++] = rc;
                        }
                    }
                    else
                    {
                        if (lc >= 0 && sp < 96) stackBuf[sp++] = lc;
                        if (rc >= 0 && sp < 96) stackBuf[sp++] = rc;
                    }
                }
            }
            outClosest = bestQ;
            if (outFaceId)
            {
                *outFaceId = (bestTri >= 0 && static_cast<std::size_t>(bestTri) < shape.triangleFaceIds.size())
                                 ? shape.triangleFaceIds[static_cast<std::size_t>(bestTri)]
                                 : -1;
            }
            return std::sqrt(bestD2);
        }

        bool projectPointOntoFaceExact(GeoServer::mGeoEngineHandle* engine,
                                       int faceId,
                                       const Eigen::Vector3d& queryPt,
                                       Eigen::Vector3d& outNearest,
                                       double& outDist)
        {
            if (!engine || faceId <= 0)
                return false;
            try
            {
                const EventDispatcher::mGeoObjectRef faceRef(GeoNeutralData::GN_ShapeType::Face, faceId);
                const GeoNeutralData::GN_Point gnPt = toGnPt(queryPt);
                const auto proj = engine->projectPointOnSurface(faceRef, gnPt);
                if (proj.ok && proj.distance >= 0.0)
                {
                    const auto cls = engine->classifyUVInFace(faceRef, proj.u, proj.v);
                    if (cls == EventDispatcher::mGeoClassification::In
                        || cls == EventDispatcher::mGeoClassification::On)
                    {
                        outNearest = toEigVec(proj.nearest);
                        outDist = (queryPt - outNearest).norm();
                        return std::isfinite(outDist);
                    }
                }
                const auto edges = engine->subShapes(faceRef, GeoNeutralData::GN_ShapeType::Edge);
                double bestD2 = std::numeric_limits<double>::infinity();
                Eigen::Vector3d bestPt = queryPt;
                for (const auto& edgeRef : edges)
                {
                    if (!edgeRef.isValid())
                        continue;
                    const Eigen::Vector3d cand = toEigVec(engine->nearestPointOnEdge(edgeRef, gnPt));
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

        bool buildBodyProximityShape(ModelData::mModelData* model,
                                     const MotionModelRecord& rec,
                                     GeoServer::mGeoEngineHandle* geoEngine,
                                     mMotionBody* body,
                                     BodyProximityShape& out)
        {
            if (!body)
                return false;
            out = BodyProximityShape{};
            out.bodyId = body->getId();
            out.bodyName = body->getName().trimmed();
            if (out.bodyName.isEmpty())
                out.bodyName = QStringLiteral("运动体_%1").arg(out.bodyId);
            out.isFixed = body->getIsFixed();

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

            std::map<std::array<long long, 3>, int> welded;
            auto addVtx = [&](double x, double y, double z) -> int {
                const Eigen::Vector3d p(x, y, z);
                out.aabbMin = out.aabbMin.cwiseMin(p);
                out.aabbMax = out.aabbMax.cwiseMax(p);
                const std::array<long long, 3> key{
                    std::llround(x * 1e5),
                    std::llround(y * 1e5),
                    std::llround(z * 1e5)};
                const auto ins = welded.emplace(key, static_cast<int>(out.vertices.size()));
                if (ins.second)
                    out.vertices.push_back(p);
                return ins.first->second;
            };
            auto addTri = [&](const GeoNeutralData::GN_Point& a,
                              const GeoNeutralData::GN_Point& b,
                              const GeoNeutralData::GN_Point& c,
                              int faceId) {
                if (!std::isfinite(a.x()) || !std::isfinite(b.x()) || !std::isfinite(c.x()))
                    return;
                const int ia = addVtx(a.x(), a.y(), a.z());
                const int ib = addVtx(b.x(), b.y(), b.z());
                const int ic = addVtx(c.x(), c.y(), c.z());
                if (ia != ib && ib != ic && ic != ia)
                {
                    out.triangles.push_back({ia, ib, ic});
                    out.triangleFaceIds.push_back(faceId);
                }
            };

            std::set<int> solidSet;
            std::set<int> faceSet;
            if (geoEngine && !out.partIds.empty())
            {
                auto& partMgr = geoEngine->context().PartManager();
                for (int pid : out.partIds)
                {
                    if (pid <= 0)
                        continue;
                    try
                    {
                        for (int sid : geoEngine->geoCalculate().getAllGeoIDByPart(pid, 3))
                            if (sid > 0) solidSet.insert(sid);
                        for (int fid : geoEngine->geoCalculate().getAllGeoIDByPart(pid, 2))
                            if (fid > 0) faceSet.insert(fid);
                    }
                    catch (...)
                    {
                    }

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
                            req.partID = static_cast<uint64_t>(pid);
                            req.linearDeflection = 0.12;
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

                    if (hasDisc)
                    {
                        auto ingest = [&](const std::map<int, std::vector<int>>& fmap) {
                            for (const auto& kv : fmap)
                            {
                                const int fid = kv.first;
                                const auto& idx = kv.second;
                                for (std::size_t i = 0; i + 2 < idx.size(); i += 3)
                                {
                                    const auto p0 = disc.globalPoints.find(idx[i]);
                                    const auto p1 = disc.globalPoints.find(idx[i + 1]);
                                    const auto p2 = disc.globalPoints.find(idx[i + 2]);
                                    if (p0 == disc.globalPoints.end() || p1 == disc.globalPoints.end() || p2 == disc.globalPoints.end())
                                        continue;
                                    addTri(p0->second, p1->second, p2->second, fid);
                                }
                            }
                        };
                        ingest(disc.facePoints);
                        ingest(disc.isolatedFaces);
                    }
                }

                if (out.triangles.empty() && !faceSet.empty())
                {
                    for (int fid : faceSet)
                    {
                        try
                        {
                            const EventDispatcher::mGeoObjectRef faceRef(GeoNeutralData::GN_ShapeType::Face, fid);
                            const auto ft = geoEngine->faceTessellation(faceRef, 0.12);
                            if (!ft.ok || ft.points.empty() || ft.triangles.empty())
                                continue;
                            for (std::size_t i = 0; i + 2 < ft.triangles.size(); i += 3)
                            {
                                const int i0 = ft.triangles[i], i1 = ft.triangles[i + 1], i2 = ft.triangles[i + 2];
                                if (i0 < 0 || i1 < 0 || i2 < 0 ||
                                    static_cast<std::size_t>(i0) >= ft.points.size() ||
                                    static_cast<std::size_t>(i1) >= ft.points.size() ||
                                    static_cast<std::size_t>(i2) >= ft.points.size())
                                    continue;
                                addTri(ft.points[static_cast<std::size_t>(i0)],
                                       ft.points[static_cast<std::size_t>(i1)],
                                       ft.points[static_cast<std::size_t>(i2)],
                                       fid);
                            }
                        }
                        catch (...)
                        {
                        }
                    }
                }

                for (int sid : solidSet)
                {
                    out.solidIds.push_back(sid);
                    try
                    {
                        const EventDispatcher::mGeoObjectRef sRef(GeoNeutralData::GN_ShapeType::Solid, sid);
                        const auto obb = geoEngine->optimalBoundingBox(sRef);
                        if (obb.valid)
                        {
                            out.aabbMin = out.aabbMin.cwiseMin(toEigVec(obb.minCorner));
                            out.aabbMax = out.aabbMax.cwiseMax(toEigVec(obb.maxCorner));
                        }
                    }
                    catch (...)
                    {
                    }
                }
            }

            // 合成部件/质心包围兜底（兼容无 STEP 纯 JSON 导入自测算例）
            if (!out.validBounds())
            {
                const QJsonArray synthParts = rec.extDoc.root.value(QStringLiteral("_mxmotionParts")).toArray();
                for (const auto& spVal : synthParts)
                {
                    const QJsonObject sp = spVal.toObject();
                    const int spId = sp.value(QStringLiteral("partId")).toInt(sp.value(QStringLiteral("id")).toInt(-1));
                    if (partSet.find(spId) == partSet.end())
                        continue;
                    const QJsonArray posArr = sp.value(QStringLiteral("origin")).toArray();
                    const Eigen::Vector3d org(
                        posArr.size() > 0 ? posArr[0].toDouble() : 0.0,
                        posArr.size() > 1 ? posArr[1].toDouble() : 0.0,
                        posArr.size() > 2 ? posArr[2].toDouble() : 0.0);
                    const QString kind = sp.value(QStringLiteral("kind")).toString();
                    if (kind.compare(QStringLiteral("Sphere"), Qt::CaseInsensitive) == 0)
                    {
                        const double r = std::max(0.5, sp.value(QStringLiteral("radius")).toDouble(10.0));
                        out.aabbMin = out.aabbMin.cwiseMin(org - Eigen::Vector3d::Constant(r));
                        out.aabbMax = out.aabbMax.cwiseMax(org + Eigen::Vector3d::Constant(r));
                    }
                    else
                    {
                        const QJsonArray sz = sp.value(QStringLiteral("size")).toArray();
                        const Eigen::Vector3d half(
                            0.5 * (sz.size() > 0 ? sz[0].toDouble(20.0) : 20.0),
                            0.5 * (sz.size() > 1 ? sz[1].toDouble(20.0) : 20.0),
                            0.5 * (sz.size() > 2 ? sz[2].toDouble(20.0) : 20.0));
                        out.aabbMin = out.aabbMin.cwiseMin(org - half);
                        out.aabbMax = out.aabbMax.cwiseMax(org + half);
                    }
                }
            }

            if (!out.triangles.empty())
                buildBodyBvh(out);
            return out.validBounds();
        }

        double evaluateExactPairGap(GeoServer::mGeoEngineHandle* geoEngine,
                                    const BodyProximityShape& a,
                                    const BodyProximityShape& b,
                                    double aabbGap,
                                    double thresholdMm,
                                    Eigen::Vector3d& outWitnessA,
                                    Eigen::Vector3d& outWitnessB)
        {
            if (a.triangles.empty() || b.triangles.empty())
            {
                const Eigen::Vector3d midA = 0.5 * (a.aabbMin + a.aabbMax);
                const Eigen::Vector3d midB = 0.5 * (b.aabbMin + b.aabbMax);
                outWitnessA = midB.cwiseMax(a.aabbMin).cwiseMin(a.aabbMax);
                outWitnessB = outWitnessA.cwiseMax(b.aabbMin).cwiseMin(b.aabbMax);
                outWitnessA = outWitnessB.cwiseMax(a.aabbMin).cwiseMin(a.aabbMax);
                return aabbGap;
            }

            double bestDist = std::numeric_limits<double>::infinity();
            Eigen::Vector3d bestA = a.vertices.front();
            Eigen::Vector3d bestB = b.vertices.front();
            int bestFaceA = -1;
            int bestFaceB = -1;

            const double pad = thresholdMm + 5.0;
            const Eigen::Vector3d overlapLo = a.aabbMin.cwiseMax(b.aabbMin) - Eigen::Vector3d::Constant(pad);
            const Eigen::Vector3d overlapHi = a.aabbMax.cwiseMin(b.aabbMax) + Eigen::Vector3d::Constant(pad);
            auto inBand = [&](const Eigen::Vector3d& p) {
                return (p.array() >= overlapLo.array()).all() && (p.array() <= overlapHi.array()).all();
            };

            // 1. 采样 A 的近邻表面顶点、三角面形心与边中点对 B 的 BVH 查最短距离
            auto scanAgainst = [&](const BodyProximityShape& src,
                                   const BodyProximityShape& dst,
                                   bool srcIsA) {
                const int stride = std::max(1, static_cast<int>(src.vertices.size()) / 1200);
                for (std::size_t i = 0; i < src.vertices.size(); i += static_cast<std::size_t>(stride))
                {
                    const Eigen::Vector3d& p = src.vertices[i];
                    if (!inBand(p))
                        continue;
                    Eigen::Vector3d q;
                    int fid = -1;
                    const double d = queryClosestPointOnBvh(dst, p, q, &fid);
                    if (d < bestDist)
                    {
                        bestDist = d;
                        if (srcIsA) { bestA = p; bestB = q; bestFaceB = fid; }
                        else { bestB = p; bestA = q; bestFaceA = fid; }
                    }
                }
                const int tStride = std::max(1, static_cast<int>(src.triangles.size()) / 800);
                for (std::size_t ti = 0; ti < src.triangles.size(); ti += static_cast<std::size_t>(tStride))
                {
                    const auto& tri = src.triangles[ti];
                    const Eigen::Vector3d& v0 = src.vertices[static_cast<std::size_t>(tri[0])];
                    const Eigen::Vector3d& v1 = src.vertices[static_cast<std::size_t>(tri[1])];
                    const Eigen::Vector3d& v2 = src.vertices[static_cast<std::size_t>(tri[2])];
                    const Eigen::Vector3d ctr = (v0 + v1 + v2) / 3.0;
                    if (!inBand(ctr))
                        continue;
                    Eigen::Vector3d q;
                    int fid = -1;
                    const double d = queryClosestPointOnBvh(dst, ctr, q, &fid);
                    if (d < bestDist)
                    {
                        bestDist = d;
                        if (srcIsA)
                        {
                            bestA = ctr;
                            bestB = q;
                            bestFaceA = (ti < src.triangleFaceIds.size()) ? src.triangleFaceIds[ti] : -1;
                            bestFaceB = fid;
                        }
                        else
                        {
                            bestB = ctr;
                            bestA = q;
                            bestFaceB = (ti < src.triangleFaceIds.size()) ? src.triangleFaceIds[ti] : -1;
                            bestFaceA = fid;
                        }
                    }
                }
            };

            scanAgainst(a, b, true);
            scanAgainst(b, a, false);

            // 若全部顶点落在扩充带外（极稀疏大平面网格），用全量无过滤交替收敛求最近点
            if (!std::isfinite(bestDist))
            {
                Eigen::Vector3d curA = 0.5 * (a.aabbMin + a.aabbMax);
                Eigen::Vector3d curB = 0.5 * (b.aabbMin + b.aabbMax);
                for (int iter = 0; iter < 5; ++iter)
                {
                    queryClosestPointOnBvh(b, curA, curB, &bestFaceB);
                    bestDist = queryClosestPointOnBvh(a, curB, curA, &bestFaceA);
                }
                bestA = curA;
                bestB = curB;
            }
            else
            {
                // 在离散网格上做 3 步交替投影收敛（消除大三角面片对球面/小特征投影误差）
                Eigen::Vector3d curA = bestA;
                Eigen::Vector3d curB = bestB;
                for (int iter = 0; iter < 3; ++iter)
                {
                    int fB = -1, fA = -1;
                    queryClosestPointOnBvh(b, curA, curB, &fB);
                    const double d = queryClosestPointOnBvh(a, curB, curA, &fA);
                    if (d <= bestDist + 1e-9)
                    {
                        bestDist = d;
                        bestA = curA;
                        bestB = curB;
                        if (fA > 0) bestFaceA = fA;
                        if (fB > 0) bestFaceB = fB;
                    }
                }
            }

            // 2. 利用中性几何曲面投影与实体距离服务精化曲面（球/柱/圆角）真实间隙
            if (geoEngine)
            {
                Eigen::Vector3d exactA = bestA;
                Eigen::Vector3d exactB = bestB;
                bool improved = false;
                for (int iter = 0; iter < 2; ++iter)
                {
                    double dB = 0.0;
                    Eigen::Vector3d npB;
                    if (bestFaceB > 0 && projectPointOntoFaceExact(geoEngine, bestFaceB, exactA, npB, dB))
                    {
                        exactB = npB;
                        improved = true;
                    }
                    double dA = 0.0;
                    Eigen::Vector3d npA;
                    if (bestFaceA > 0 && projectPointOntoFaceExact(geoEngine, bestFaceA, exactB, npA, dA))
                    {
                        exactA = npA;
                        improved = true;
                    }
                }
                if (improved)
                {
                    const double candDist = (exactA - exactB).norm();
                    if (std::isfinite(candDist) && std::abs(candDist - bestDist) <= std::max(1.5, 0.2 * bestDist))
                    {
                        bestA = exactA;
                        bestB = exactB;
                        bestDist = candDist;
                    }
                }
                for (int sidB : b.solidIds)
                {
                    try
                    {
                        const EventDispatcher::mGeoObjectRef sRefB(GeoNeutralData::GN_ShapeType::Solid, sidB);
                        const double dShape = geoEngine->distancePointToShape(sRefB, toGnPt(bestA));
                        if (std::isfinite(dShape) && dShape >= 0.0 && dShape < bestDist && (bestDist - dShape) <= 1.5)
                            bestDist = dShape;
                    }
                    catch (...)
                    {
                    }
                }
            }

            outWitnessA = bestA;
            outWitnessB = bestB;
            return std::max(0.0, bestDist);
        }
    } // namespace

    QString MotionContactBatchBuilder::presetDisplayName(ContactMaterialPresetId preset)
    {
        switch (preset)
        {
        case ContactMaterialPresetId::SteelDry:
            return QStringLiteral("钢-钢干摩擦");
        case ContactMaterialPresetId::SteelLubricated:
            return QStringLiteral("钢-钢润滑");
        case ContactMaterialPresetId::AluminumAlloy:
            return QStringLiteral("铝合金");
        case ContactMaterialPresetId::RubberBuffer:
            return QStringLiteral("橡胶缓冲");
        case ContactMaterialPresetId::Custom:
        default:
            return QStringLiteral("自定义");
        }
    }

    ContactBatchParams MotionContactBatchBuilder::presetParameters(ContactMaterialPresetId preset)
    {
        ContactBatchParams p;
        p.presetId = preset;
        switch (preset)
        {
        case ContactMaterialPresetId::SteelDry:
            p.stiffness = 100000.0;
            p.materialDamping = 0.50;
            p.restitution = 0.55;
            p.forceExponent = 1.5;
            p.penetrationDepth = 0.1;
            p.frictionEnabled = true;
            p.staticFriction = 0.30;
            p.dynamicFriction = 0.22;
            break;
        case ContactMaterialPresetId::SteelLubricated:
            p.stiffness = 100000.0;
            p.materialDamping = 0.80;
            p.restitution = 0.45;
            p.forceExponent = 1.5;
            p.penetrationDepth = 0.1;
            p.frictionEnabled = true;
            p.staticFriction = 0.08;
            p.dynamicFriction = 0.05;
            break;
        case ContactMaterialPresetId::AluminumAlloy:
            p.stiffness = 65000.0;
            p.materialDamping = 0.40;
            p.restitution = 0.60;
            p.forceExponent = 1.5;
            p.penetrationDepth = 0.1;
            p.frictionEnabled = true;
            p.staticFriction = 0.35;
            p.dynamicFriction = 0.25;
            break;
        case ContactMaterialPresetId::RubberBuffer:
            p.stiffness = 1200.0;
            p.materialDamping = 1.20;
            p.restitution = 0.35;
            p.forceExponent = 1.35;
            p.penetrationDepth = 0.5;
            p.frictionEnabled = true;
            p.staticFriction = 0.80;
            p.dynamicFriction = 0.65;
            break;
        case ContactMaterialPresetId::Custom:
        default:
            break;
        }
        return p;
    }

    double MotionContactBatchBuilder::dampingFromRestitution(double stiffnessNPerMm,
                                                             double effectiveMassKg,
                                                             double restitution)
    {
        const double k = std::max(1.0, stiffnessNPerMm);
        const double m = std::max(0.01, effectiveMassKg);
        const double er = std::max(0.01, std::min(0.999, restitution));
        const double lnEr = std::log(er);
        const double zeta = -lnEr / std::sqrt(3.14159265358979323846 * 3.14159265358979323846 + lnEr * lnEr);
        // 临界阻尼 c_crit (N·s/mm): k[N/mm]=1000*k[N/m], c[N·s/mm]=1e-3 * 2*zeta*sqrt(k_Nm * m)
        const double cNsPerMm = 2.0 * zeta * std::sqrt(k * 1000.0 * m) * 1e-3;
        return std::max(0.001, cNsPerMm);
    }

    bool MotionContactBatchBuilder::discoverCandidatePairs(ModelData::mModelData* model,
                                                           const ContactBatchSearchOptions& options,
                                                           std::vector<ContactBatchCandidatePair>& outPairs,
                                                           QString* outError)
    {
        outPairs.clear();
        if (!model)
        {
            if (outError)
                *outError = QStringLiteral("当前未打开有效模型，无法搜寻候选接触对。");
            return false;
        }

        auto& rec = MotionModelStore::instance().ensure(model);
        syncRecordToDocument(model, rec);

        auto& bodyMgr = mxMotionModel(model)->getManager<mMotionBodyManager>(Physical_MotionBody);
        const std::vector<int> allBodyIds = bodyMgr.getAllIDs();
        if (allBodyIds.size() < 2)
        {
            if (outError)
                *outError = QStringLiteral("当前模型中刚体数量少于 2 个，请先完成建体。");
            return false;
        }

        const std::set<int> selectedSet(options.selectedBodyIds.begin(), options.selectedBodyIds.end());
        const bool hasFilter = !selectedSet.empty();

        // 收集已存在的接触体对与直接建副连接的体对
        std::set<std::pair<int, int>> existingContacts;
        auto& contactMgr = mxMotionModel(model)->getManager<mMotionContactManager>(Physical_MotionContact);
        for (int cid : contactMgr.getAllIDs())
        {
            const int a = MechMainWindow::mMotionRefMap::get(Physical_MotionContact, cid, Physical_MotionBody, MapRelation_MotionActionBody);
            const int b = MechMainWindow::mMotionRefMap::get(Physical_MotionContact, cid, Physical_MotionBody, MapRelation_MotionBaseBody);
            if (a >= 0 && b >= 0 && a != b)
                existingContacts.insert(std::minmax(a, b));
        }
        for (const auto& cv : rec.extDoc.collection(QStringLiteral("contacts")))
        {
            const QJsonObject co = cv.toObject();
            const int a = co.value(QStringLiteral("actionBodyId")).toInt(-1);
            const int b = co.value(QStringLiteral("baseBodyId")).toInt(-1);
            if (a >= 0 && b >= 0 && a != b)
                existingContacts.insert(std::minmax(a, b));
        }

        std::set<std::pair<int, int>> jointedPairs;
        auto& jointMgr = mxMotionModel(model)->getManager<mMotionJointManager>(Physical_MotionJoint);
        for (int jid : jointMgr.getAllIDs())
        {
            const int a = MechMainWindow::mMotionRefMap::get(Physical_MotionJoint, jid, Physical_MotionBody, MapRelation_MotionActionBody);
            const int b = MechMainWindow::mMotionRefMap::get(Physical_MotionJoint, jid, Physical_MotionBody, MapRelation_MotionBaseBody);
            if (a >= 0 && b >= 0 && a != b)
                jointedPairs.insert(std::minmax(a, b));
        }
        for (const auto& jv : rec.extDoc.collection(QStringLiteral("joints")))
        {
            const QJsonObject jo = jv.toObject();
            const int a = jo.value(QStringLiteral("actionBodyId")).toInt(-1);
            const int b = jo.value(QStringLiteral("baseBodyId")).toInt(-1);
            if (a >= 0 && b >= 0 && a != b)
                jointedPairs.insert(std::minmax(a, b));
        }

        GeoServer::mGeoEngineHandle* geoEngine =
            (model->getGeoEngineDataMgr()) ? &model->getGeoEngineDataMgr()->engine() : nullptr;

        std::vector<BodyProximityShape> shapes;
        shapes.reserve(allBodyIds.size());
        for (int bid : allBodyIds)
        {
            if (hasFilter && !options.selectedAgainstAll && selectedSet.find(bid) == selectedSet.end())
                continue;
            auto* body = bodyMgr.getData(bid);
            if (!body)
                continue;
            BodyProximityShape sh;
            if (buildBodyProximityShape(model, rec, geoEngine, body, sh))
                shapes.push_back(std::move(sh));
        }

        if (shapes.size() < 2)
        {
            if (outError)
                *outError = QStringLiteral("带有效几何边界的运动体不足 2 个，无法搜寻接触对。");
            return false;
        }

        const double gapTol = std::max(0.0, options.gapThresholdMm);
        for (std::size_t i = 0; i < shapes.size(); ++i)
        {
            for (std::size_t j = i + 1; j < shapes.size(); ++j)
            {
                const auto& s1 = shapes[i];
                const auto& s2 = shapes[j];
                if (hasFilter && options.selectedAgainstAll)
                {
                    if (selectedSet.find(s1.bodyId) == selectedSet.end()
                        && selectedSet.find(s2.bodyId) == selectedSet.end())
                        continue;
                }
                if (options.skipFixedFixedPairs && s1.isFixed && s2.isFixed)
                    continue;

                const auto pairKey = std::minmax(s1.bodyId, s2.bodyId);
                const bool isJointed = jointedPairs.count(pairKey) > 0;
                if (options.skipJointConnectedPairs && isJointed)
                    continue;
                const bool exists = existingContacts.count(pairKey) > 0;
                if (options.excludeExistingPairs && exists)
                    continue;

                const double aabbGap = aabbGapDistance(s1.aabbMin, s1.aabbMax, s2.aabbMin, s2.aabbMax);
                if (aabbGap > gapTol + 0.5)
                    continue;

                Eigen::Vector3d wit1(0, 0, 0), wit2(0, 0, 0);
                const double exactGap = evaluateExactPairGap(geoEngine, s1, s2, aabbGap, gapTol, wit1, wit2);
                if (exactGap > gapTol + 1e-6)
                    continue;

                // 优先将可动体置为动作体、固定体置为基本体
                const bool swapOrder = (s1.isFixed && !s2.isFixed);
                const auto& act = swapOrder ? s2 : s1;
                const auto& bas = swapOrder ? s1 : s2;
                const Eigen::Vector3d& wAct = swapOrder ? wit2 : wit1;
                const Eigen::Vector3d& wBas = swapOrder ? wit1 : wit2;

                ContactBatchCandidatePair cand;
                cand.actionBodyId = act.bodyId;
                cand.baseBodyId = bas.bodyId;
                cand.actionBodyName = act.bodyName;
                cand.baseBodyName = bas.bodyName;
                cand.minGapMm = exactGap;
                cand.aabbGapMm = aabbGap;
                cand.witnessActionWorld = QVector3D(static_cast<float>(wAct.x()), static_cast<float>(wAct.y()), static_cast<float>(wAct.z()));
                cand.witnessBaseWorld = QVector3D(static_cast<float>(wBas.x()), static_cast<float>(wBas.y()), static_cast<float>(wBas.z()));
                cand.actionIsFixed = act.isFixed;
                cand.baseIsFixed = bas.isFixed;
                cand.directlyJointed = isJointed;
                cand.alreadyExists = exists;
                cand.checked = !exists && !isJointed;
                outPairs.push_back(std::move(cand));
            }
        }

        std::sort(outPairs.begin(), outPairs.end(), [](const ContactBatchCandidatePair& a, const ContactBatchCandidatePair& b) {
            if (a.alreadyExists != b.alreadyExists)
                return !a.alreadyExists;
            if (std::abs(a.minGapMm - b.minGapMm) > 1e-6)
                return a.minGapMm < b.minGapMm;
            if (a.actionBodyId != b.actionBodyId)
                return a.actionBodyId < b.actionBodyId;
            return a.baseBodyId < b.baseBodyId;
        });

        return true;
    }

    int MotionContactBatchBuilder::createBatchContacts(ModelData::mModelData* model,
                                                       const std::vector<ContactBatchCandidatePair>& pairs,
                                                       const ContactBatchParams& params,
                                                       std::vector<int>* outCreatedIds,
                                                       QString* outError)
    {
        if (outCreatedIds)
            outCreatedIds->clear();
        if (!model)
        {
            if (outError)
                *outError = QStringLiteral("当前没有活动模型，无法创建接触。");
            return 0;
        }

        auto proxy = mxMotionModel(model);
        auto& contactMgr = proxy->getManager<mMotionContactManager>(Physical_MotionContact);
        auto& rec = MotionModelStore::instance().ensure(model);
        syncRecordToDocument(model, rec);

        std::set<std::pair<int, int>> existingPairs;
        for (int cid : contactMgr.getAllIDs())
        {
            const int a = MechMainWindow::mMotionRefMap::get(Physical_MotionContact, cid, Physical_MotionBody, MapRelation_MotionActionBody);
            const int b = MechMainWindow::mMotionRefMap::get(Physical_MotionContact, cid, Physical_MotionBody, MapRelation_MotionBaseBody);
            if (a >= 0 && b >= 0 && a != b)
                existingPairs.insert(std::minmax(a, b));
        }

        int createdCount = 0;
        const QString presetName = presetDisplayName(params.presetId);

        for (const auto& cand : pairs)
        {
            if (!cand.checked)
                continue;
            if (cand.actionBodyId < 0 || cand.baseBodyId < 0 || cand.actionBodyId == cand.baseBodyId)
                continue;

            const auto key = std::minmax(cand.actionBodyId, cand.baseBodyId);
            if (existingPairs.count(key) > 0)
                continue;

            const int newId = contactMgr.createID();
            auto* contact = new mMotionContact(newId);
            contact->setContactType(MotionContactType::CADContact);

            QString baseCandidateName = QStringLiteral("接触_%1_%2").arg(cand.actionBodyName, cand.baseBodyName);
            if (baseCandidateName.size() > 36)
                baseCandidateName = proxy->createNameByType(Physical_MotionContact, QStringLiteral("接触"));
            else if (contactMgr.existName(baseCandidateName))
                baseCandidateName = proxy->createNameByType(Physical_MotionContact, baseCandidateName);
            contact->setName(baseCandidateName);

            contact->setStiffness(std::max(1.0, params.stiffness));
            contact->setMaterialDamping(std::max(0.0, params.materialDamping));
            contact->setForceExponent(params.forceExponent > 0.0 ? params.forceExponent : 1.5);
            contact->setPenetrationDepth(params.penetrationDepth > 0.0 ? params.penetrationDepth : 0.1);
            contact->setFrictionEnabled(params.frictionEnabled);
            contact->setStaticFriction(std::max(0.0, params.staticFriction));
            contact->setDynamicFriction(std::max(0.0, params.dynamicFriction));
            contact->setGeometryMode(params.useConvexHull
                                         ? MotionContactGeometryMode::ConvexHull
                                         : MotionContactGeometryMode::Auto);

            proxy->addPhysicalField<mMotionContact>(contact);
            MechMainWindow::mMotionRefMap::set(Physical_MotionContact, newId, Physical_MotionBody, MapRelation_MotionActionBody, cand.actionBodyId);
            MechMainWindow::mMotionRefMap::set(Physical_MotionContact, newId, Physical_MotionBody, MapRelation_MotionBaseBody, cand.baseBodyId);

            QJsonObject extFields;
            extFields.insert(QStringLiteral("restitution"), std::max(0.0, std::min(1.0, params.restitution)));
            extFields.insert(QStringLiteral("materialPreset"), presetName);
            extFields.insert(QStringLiteral("initialGapMm"), cand.minGapMm);
            setRecordExtensionFields(model, rec, QStringLiteral("contacts"), newId, extFields);

            existingPairs.insert(key);
            if (outCreatedIds)
                outCreatedIds->push_back(newId);
            ++createdCount;

            emit MotionWorkbenchSignals::instance()->createUpdateMotionContactSig(true, newId);
        }

        return createdCount;
    }
} // namespace MxMotionExt
