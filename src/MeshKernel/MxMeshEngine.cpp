#include "MeshKernel/MxMeshEngine.h"
#include "MeshKernel/MxExactPredicates.h"

#include <BRepAdaptor_Curve.hxx>
#include <BRepAdaptor_Surface.hxx>
#include <BRepBuilderAPI_Copy.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRepTools.hxx>
#include <BRep_Tool.hxx>
#include <GeomAPI_ProjectPointOnCurve.hxx>
#include <GeomAPI_ProjectPointOnSurf.hxx>
#include <Poly_PolygonOnTriangulation.hxx>
#include <Poly_Triangulation.hxx>
#include <TColStd_Array1OfInteger.hxx>
#include <TopExp.hxx>
#include <TopLoc_Location.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Vertex.hxx>
#include <gp_Cone.hxx>
#include <gp_Cylinder.hxx>
#include <gp_Lin.hxx>
#include <gp_Pln.hxx>
#include <gp_Pnt.hxx>
#include <gp_Sphere.hxx>
#include <gp_Torus.hxx>
#include <gp_Vec.hxx>

#include <QElapsedTimer>
#include <QFile>
#include <QTextStream>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <future>
#include <numeric>
#include <queue>
#include <unordered_map>
#include <unordered_set>

namespace MxMesh
{
    QString MeshQualityReport::summaryLine() const
    {
        return QStringLiteral("节点 %1 | 面单元 Tri %2 · Quad %3 | 体单元 Tet %4 | RBE %5 | 水密自由边 %6 | 反转单元 %7 | 均值比 avg %8 · min %9 | 最小二面角 %10° | RCM带宽 %11 -> %12 | %13 ms")
            .arg(nodeCount)
            .arg(triCount)
            .arg(quadCount)
            .arg(tetCount)
            .arg(rbeCount)
            .arg(freeBoundaryEdgeCount)
            .arg(invertedElementCount)
            .arg(avgTetMeanRatio, 0, 'f', 3)
            .arg(minTetMeanRatio, 0, 'f', 3)
            .arg(minDihedralAngleDeg, 0, 'f', 1)
            .arg(rcmBandwidthBefore)
            .arg(rcmBandwidthAfter)
            .arg(elapsedMs, 0, 'f', 1);
    }

    namespace
    {
        constexpr double kPi = 3.14159265358979323846;

        uint64_t edgeKey(uint32_t a, uint32_t b)
        {
            const uint32_t lo = std::min(a, b);
            const uint32_t hi = std::max(a, b);
            return (static_cast<uint64_t>(lo) << 32) | static_cast<uint64_t>(hi);
        }

        struct TriFaceKey
        {
            int a, b, c;
            bool operator==(const TriFaceKey& o) const { return a == o.a && b == o.b && c == o.c; }
        };

        struct TriFaceKeyHash
        {
            std::size_t operator()(const TriFaceKey& k) const noexcept
            {
                std::size_t h = static_cast<std::size_t>(k.a) * 73856093u;
                h ^= static_cast<std::size_t>(k.b) * 19349663u;
                h ^= static_cast<std::size_t>(k.c) * 83492791u;
                return h;
            }
        };

        TriFaceKey makeSortedFaceKey(int i, int j, int k)
        {
            if (i > j) std::swap(i, j);
            if (j > k) std::swap(j, k);
            if (i > j) std::swap(i, j);
            return {i, j, k};
        }

        uint32_t packAbgr(const QColor& c, uint8_t alpha = 255)
        {
            return (static_cast<uint32_t>(alpha) << 24)
                 | (static_cast<uint32_t>(c.blue()) << 16)
                 | (static_cast<uint32_t>(c.green()) << 8)
                 | static_cast<uint32_t>(c.red());
        }

        // 归一化正三角形质量 η_tri = 4*sqrt(3)*Area / (l0^2 + l1^2 + l2^2) in [0, 1]
        double computeTriQuality(const QVector3D& p0, const QVector3D& p1, const QVector3D& p2)
        {
            const QVector3D e0 = p1 - p0;
            const QVector3D e1 = p2 - p1;
            const QVector3D e2 = p0 - p2;
            const double sumL2 = double(e0.lengthSquared()) + double(e1.lengthSquared()) + double(e2.lengthSquared());
            if (sumL2 < 1.0e-18)
                return 0.0;
            const double area2 = double(QVector3D::crossProduct(e0, p2 - p0).length());
            return std::clamp((2.0 * 1.7320508075688772 * area2) / sumL2, 0.0, 1.0);
        }

        // 四边形综合等角+长宽比质量与翘曲角
        double computeQuadQuality(const QVector3D& p0,
                                  const QVector3D& p1,
                                  const QVector3D& p2,
                                  const QVector3D& p3,
                                  double* outWarpDeg = nullptr)
        {
            const QVector3D pts[4] = {p0, p1, p2, p3};
            double minSin = 1.0;
            double minLen = 1e30, maxLen = 0.0;
            for (int i = 0; i < 4; ++i)
            {
                const QVector3D prev = (pts[(i + 3) % 4] - pts[i]);
                const QVector3D next = (pts[(i + 1) % 4] - pts[i]);
                const double lp = prev.length();
                const double ln = next.length();
                if (lp < 1e-7 || ln < 1e-7)
                    return 0.0;
                minLen = std::min(minLen, ln);
                maxLen = std::max(maxLen, ln);
                const double sinA = QVector3D::crossProduct(next / float(ln), prev / float(lp)).length();
                const double cosA = QVector3D::dotProduct(next / float(ln), prev / float(lp));
                if (cosA > 0.92 || cosA < -0.92) // 严重退化锐角或钝角 (> ~157° or < ~23°)
                    minSin = std::min(minSin, sinA * 0.5);
                else
                    minSin = std::min(minSin, sinA);
            }

            const QVector3D nA = QVector3D::crossProduct(p1 - p0, p2 - p0).normalized();
            const QVector3D nB = QVector3D::crossProduct(p2 - p0, p3 - p0).normalized();
            const double cosWarp = std::clamp(double(QVector3D::dotProduct(nA, nB)), -1.0, 1.0);
            const double warpDeg = std::acos(cosWarp) * (180.0 / kPi);
            if (outWarpDeg)
                *outWarpDeg = warpDeg;
            if (cosWarp < 0.70) // 凹折或反转四边形不予合并
                return 0.0;

            const double aspect = (maxLen > 1e-9) ? std::sqrt(minLen / maxLen) : 0.0;
            const double warpFactor = std::max(0.0, 1.0 - warpDeg / 45.0);
            return std::clamp(minSin * (0.35 + 0.65 * aspect) * warpFactor, 0.0, 1.0);
        }

        // 右手有向体积 6V = ((p1 - p0) x (p2 - p0)) . (p3 - p0)
        double signedTet6Volume(const QVector3D& p0, const QVector3D& p1, const QVector3D& p2, const QVector3D& p3)
        {
            const double ax = double(p1.x()) - double(p0.x());
            const double ay = double(p1.y()) - double(p0.y());
            const double az = double(p1.z()) - double(p0.z());
            const double bx = double(p2.x()) - double(p0.x());
            const double by = double(p2.y()) - double(p0.y());
            const double bz = double(p2.z()) - double(p0.z());
            const double cx = double(p3.x()) - double(p0.x());
            const double cy = double(p3.y()) - double(p0.y());
            const double cz = double(p3.z()) - double(p0.z());
            return (ay * bz - az * by) * cx
                 + (az * bx - ax * bz) * cy
                 + (ax * by - ay * bx) * cz;
        }

        // Joe-Liu 四面体均值比质量 η = 12 * (3V)^(2/3) / sum_{i<j} l_ij^2 in (0, 1]（正四面体 = 1.0）
        void evaluateTetMetrics(const QVector3D& p0,
                                const QVector3D& p1,
                                const QVector3D& p2,
                                const QVector3D& p3,
                                double& outSignedVol,
                                double& outMeanRatio,
                                double& outMinDihedralDeg,
                                double& outMaxDihedralDeg,
                                double& outLinearScaledJac)
        {
            const double v6 = signedTet6Volume(p0, p1, p2, p3);
            outSignedVol = v6 / 6.0;
            if (v6 <= 1.0e-18)
            {
                outMeanRatio = 0.0;
                outMinDihedralDeg = 0.0;
                outMaxDihedralDeg = 180.0;
                outLinearScaledJac = (v6 < 0.0) ? -1.0 : 0.0;
                return;
            }

            const QVector3D pts[4] = {p0, p1, p2, p3};
            double sumL2 = 0.0;
            for (int i = 0; i < 4; ++i)
            {
                for (int j = i + 1; j < 4; ++j)
                    sumL2 += double((pts[j] - pts[i]).lengthSquared());
            }

            const double threeV = 0.5 * v6; // 3 * V
            outMeanRatio = (sumL2 > 1e-18)
                ? std::clamp((12.0 * std::pow(threeV, 2.0 / 3.0)) / sumL2, 0.0, 1.0)
                : 0.0;

            // 4 个外向面单位法向 -> 6 条棱二面角 θ = 180° - arccos(n_a . n_b)
            static constexpr int kFaces[4][3] = {{1, 3, 2}, {0, 2, 3}, {0, 3, 1}, {0, 1, 2}};
            QVector3D nrms[4];
            for (int f = 0; f < 4; ++f)
            {
                nrms[f] = QVector3D::crossProduct(
                    pts[kFaces[f][1]] - pts[kFaces[f][0]],
                    pts[kFaces[f][2]] - pts[kFaces[f][0]]).normalized();
            }

            double minDih = 180.0;
            double maxDih = 0.0;
            for (int i = 0; i < 4; ++i)
            {
                for (int j = i + 1; j < 4; ++j)
                {
                    const double c = std::clamp(double(QVector3D::dotProduct(nrms[i], nrms[j])), -1.0, 1.0);
                    const double dih = 180.0 - std::acos(c) * (180.0 / kPi);
                    minDih = std::min(minDih, dih);
                    maxDih = std::max(maxDih, dih);
                }
            }
            outMinDihedralDeg = minDih;
            outMaxDihedralDeg = maxDih;

            // 四个顶角处归一化线性雅可比行列式最小值
            double minSj = 1.0;
            static constexpr int kCornerEdges[4][3] = {{1, 2, 3}, {0, 3, 2}, {0, 1, 3}, {0, 2, 1}};
            for (int c = 0; c < 4; ++c)
            {
                const QVector3D e1 = pts[kCornerEdges[c][0]] - pts[c];
                const QVector3D e2 = pts[kCornerEdges[c][1]] - pts[c];
                const QVector3D e3 = pts[kCornerEdges[c][2]] - pts[c];
                const double denom = double(e1.length()) * double(e2.length()) * double(e3.length());
                const double sj = (denom > 1e-18) ? (v6 / (denom * 0.7071067811865475)) : 0.0;
                minSj = std::min(minSj, std::clamp(sj, -1.0, 1.0));
            }
            outLinearScaledJac = minSj;
        }

        // 二阶曲边四面体 Tet10 精确形函数雅可比正定性采样评估（4 顶点 + 6 边中点 + 体心共 11 个参考采样点）
        // 节点顺序约定：[0:p0(0,0,0), 1:p1(1,0,0), 2:p2(0,1,0), 3:p3(0,0,1),
        //               4:p01, 5:p12, 6:p20, 7:p03, 8:p13, 9:p23]
        double evaluateTet10MinScaledJacobian(const std::array<QVector3D, 10>& x)
        {
            static constexpr double kSamples[11][3] = {
                {0.0,  0.0,  0.0},
                {1.0,  0.0,  0.0},
                {0.0,  1.0,  0.0},
                {0.0,  0.0,  1.0},
                {0.5,  0.0,  0.0},
                {0.5,  0.5,  0.0},
                {0.0,  0.5,  0.0},
                {0.0,  0.0,  0.5},
                {0.5,  0.0,  0.5},
                {0.0,  0.5,  0.5},
                {0.25, 0.25, 0.25}
            };

            double minScaledJac = 1.0e30;
            for (const auto& rst : kSamples)
            {
                const double r = rst[0], s = rst[1], t = rst[2];
                const double l0 = 1.0 - r - s - t;
                const double l1 = r;
                const double l2 = s;
                const double l3 = t;

                // dL/dr = (-1, 1, 0, 0), dL/ds = (-1, 0, 1, 0), dL/dt = (-1, 0, 0, 1)
                double dNdr[10], dNds[10], dNdt[10];
                // 顶点形函数 N_i = L_i * (2*L_i - 1), dN_i/dL_i = 4*L_i - 1
                dNdr[0] = -(4.0 * l0 - 1.0); dNds[0] = -(4.0 * l0 - 1.0); dNdt[0] = -(4.0 * l0 - 1.0);
                dNdr[1] =  (4.0 * l1 - 1.0); dNds[1] = 0.0;               dNdt[1] = 0.0;
                dNdr[2] = 0.0;               dNds[2] =  (4.0 * l2 - 1.0); dNdt[2] = 0.0;
                dNdr[3] = 0.0;               dNds[3] = 0.0;               dNdt[3] =  (4.0 * l3 - 1.0);

                // 边中点形函数：4:[0,1]=4*L0*L1, 5:[1,2]=4*L1*L2, 6:[2,0]=4*L2*L0, 7:[0,3]=4*L0*L3, 8:[1,3]=4*L1*L3, 9:[2,3]=4*L2*L3
                dNdr[4] = 4.0 * (l0 - l1); dNds[4] = -4.0 * l1;       dNdt[4] = -4.0 * l1;
                dNdr[5] = 4.0 * l2;        dNds[5] =  4.0 * l1;       dNdt[5] = 0.0;
                dNdr[6] = -4.0 * l2;       dNds[6] =  4.0 * (l0 - l2);dNdt[6] = -4.0 * l2;
                dNdr[7] = -4.0 * l3;       dNds[7] = -4.0 * l3;       dNdt[7] =  4.0 * (l0 - l3);
                dNdr[8] = 4.0 * l3;        dNds[8] = 0.0;             dNdt[8] =  4.0 * l1;
                dNdr[9] = 0.0;             dNds[9] =  4.0 * l3;       dNdt[9] =  4.0 * l2;

                double jr[3] = {0, 0, 0}, js[3] = {0, 0, 0}, jt[3] = {0, 0, 0};
                for (int k = 0; k < 10; ++k)
                {
                    jr[0] += dNdr[k] * x[k].x(); jr[1] += dNdr[k] * x[k].y(); jr[2] += dNdr[k] * x[k].z();
                    js[0] += dNds[k] * x[k].x(); js[1] += dNds[k] * x[k].y(); js[2] += dNds[k] * x[k].z();
                    jt[0] += dNdt[k] * x[k].x(); jt[1] += dNdt[k] * x[k].y(); jt[2] += dNdt[k] * x[k].z();
                }

                const double detJ = (jr[1] * js[2] - jr[2] * js[1]) * jt[0]
                                  + (jr[2] * js[0] - jr[0] * js[2]) * jt[1]
                                  + (jr[0] * js[1] - jr[1] * js[0]) * jt[2];
                const double nr = std::sqrt(jr[0] * jr[0] + jr[1] * jr[1] + jr[2] * jr[2]);
                const double ns = std::sqrt(js[0] * js[0] + js[1] * js[1] + js[2] * js[2]);
                const double nt = std::sqrt(jt[0] * jt[0] + jt[1] * jt[1] + jt[2] * jt[2]);
                const double denom = nr * ns * nt;
                const double sj = (denom > 1.0e-18) ? (detJ / denom) : -1.0;
                minScaledJac = std::min(minScaledJac, sj);
            }
            return minScaledJac;
        }

        // 背景八叉树/距离分级尺寸场（融合全局尺寸、局部面/边种子、空间加密球与解析曲率尺寸）
        class BackgroundSizingField
        {
        public:
            struct Seed
            {
                QVector3D pos;
                float radius = 0.0f;
                double targetSize = 5.0;
            };

            BackgroundSizingField(const MxGeo::PartPrototype& proto, const MeshSizingConfig& cfg)
            {
                m_minSize = std::max(0.25, cfg.globalMinSizeMm);
                m_maxSize = std::max(m_minSize, cfg.globalMaxSizeMm);
                m_growth  = std::clamp(cfg.growthRate, 1.05, 2.0);
                m_localFaces = cfg.localFaceSizesMm;
                m_localEdges = cfg.localEdgeSizesMm;

                const double halfAngleRad = std::clamp(cfg.curvatureAngleDeg, 5.0, 65.0) * 0.5 * (kPi / 180.0);
                const double chordFactor  = 2.0 * std::sin(halfAngleRad);

                m_faceCurvSize.assign(proto.faceMeta.size(), m_maxSize);
                for (std::size_t fi = 1; fi < proto.faceMeta.size(); ++fi)
                {
                    const auto& fm = proto.faceMeta[fi];
                    double hFace = m_maxSize;
                    if (fm.radius > 0.1 && (fm.kind == MxGeo::AnalyticFeatureMeta::FeatureKind::Cylinder
                                         || fm.kind == MxGeo::AnalyticFeatureMeta::FeatureKind::Cone
                                         || fm.kind == MxGeo::AnalyticFeatureMeta::FeatureKind::Sphere
                                         || fm.kind == MxGeo::AnalyticFeatureMeta::FeatureKind::Torus))
                    {
                        hFace = std::clamp(fm.radius * chordFactor, m_minSize, m_maxSize);
                    }
                    auto itLocal = m_localFaces.find(static_cast<uint32_t>(fi));
                    if (itLocal != m_localFaces.end())
                        hFace = std::clamp(itLocal->second, m_minSize, m_maxSize);

                    m_faceCurvSize[fi] = hFace;
                    if (hFace < m_maxSize * 0.92)
                    {
                        m_seeds.push_back({fm.origin, static_cast<float>(std::max(fm.radius, 1.0)), hFace});
                    }
                }

                for (const auto& kv : m_localEdges)
                {
                    if (kv.first >= 1 && kv.first < proto.edgeMeta.size())
                    {
                        const double he = std::clamp(kv.second, m_minSize, m_maxSize);
                        m_seeds.push_back({proto.edgeMeta[kv.first].origin, 1.5f, he});
                    }
                }

                for (const auto& rz : cfg.refinementZones)
                {
                    m_seeds.push_back({rz.centerLocal, std::max(rz.radiusMm, 0.5f), std::clamp(rz.targetSizeMm, m_minSize, m_maxSize)});
                }
            }

            double eval(const QVector3D& pt, uint32_t faceId = 0, uint32_t edgeId = 0) const
            {
                double h = m_maxSize;
                if (edgeId > 0)
                {
                    auto it = m_localEdges.find(edgeId);
                    if (it != m_localEdges.end())
                        h = std::min(h, std::clamp(it->second, m_minSize, m_maxSize));
                }
                if (faceId > 0 && faceId < m_faceCurvSize.size())
                    h = std::min(h, m_faceCurvSize[faceId]);

                for (const Seed& s : m_seeds)
                {
                    const double d = std::max(0.0, double((pt - s.pos).length()) - double(s.radius));
                    const double hs = s.targetSize + (m_growth - 1.0) * d;
                    if (hs < h)
                        h = hs;
                }
                return std::clamp(h, m_minSize, m_maxSize);
            }

            double minSize() const { return m_minSize; }
            double maxSize() const { return m_maxSize; }

        private:
            double m_minSize = 1.5;
            double m_maxSize = 8.0;
            double m_growth  = 1.25;
            std::unordered_map<uint32_t, double> m_localFaces;
            std::unordered_map<uint32_t, double> m_localEdges;
            std::vector<double> m_faceCurvSize;
            std::vector<Seed> m_seeds;
        };

        // 精确投影点至 OCCT 1D 拓扑边（优先走解析直线/圆弧快速投影，回退通用正交投影）
        QVector3D projectPointToOcctEdge(const QVector3D& p, const TopTools_IndexedMapOfShape& edgeMap, uint32_t edgeId)
        {
            if (edgeId == 0 || static_cast<int>(edgeId) > edgeMap.Extent())
                return p;
            try
            {
                const TopoDS_Edge edge = TopoDS::Edge(edgeMap(static_cast<int>(edgeId)));
                BRepAdaptor_Curve crv(edge);
                const gp_Pnt gp(p.x(), p.y(), p.z());
                if (crv.GetType() == GeomAbs_Line)
                {
                    const gp_Lin lin = crv.Line();
                    const gp_Vec v(lin.Location(), gp);
                    const double t = v.Dot(gp_Vec(lin.Direction()));
                    const gp_Pnt prj = lin.Location().Translated(gp_Vec(lin.Direction()) * t);
                    return QVector3D(float(prj.X()), float(prj.Y()), float(prj.Z()));
                }
                if (crv.GetType() == GeomAbs_Circle)
                {
                    const gp_Circ circ = crv.Circle();
                    const gp_Pnt c = circ.Location();
                    const gp_Dir n = circ.Axis().Direction();
                    gp_Vec rel(c, gp);
                    rel.Subtract(gp_Vec(n) * rel.Dot(gp_Vec(n)));
                    if (rel.Magnitude() > 1e-8)
                    {
                        rel.Normalize();
                        const gp_Pnt prj = c.Translated(rel * circ.Radius());
                        return QVector3D(float(prj.X()), float(prj.Y()), float(prj.Z()));
                    }
                }
                double f = 0.0, l = 0.0;
                Handle(Geom_Curve) gc = BRep_Tool::Curve(edge, f, l);
                if (!gc.IsNull())
                {
                    GeomAPI_ProjectPointOnCurve proj(gp, gc, f, l);
                    if (proj.NbPoints() >= 1)
                    {
                        const gp_Pnt prj = proj.NearestPoint();
                        return QVector3D(float(prj.X()), float(prj.Y()), float(prj.Z()));
                    }
                }
            }
            catch (...) {}
            return p;
        }

        // 精确投影点至 OCCT 2D B-Rep 曲面（平面/圆柱/球面/圆锥/圆环闭式 O(1) 投影 + NURBS 自由曲面正交投影）
        QVector3D projectPointToOcctFace(const QVector3D& p, const TopTools_IndexedMapOfShape& faceMap, uint32_t faceId)
        {
            if (faceId == 0 || static_cast<int>(faceId) > faceMap.Extent())
                return p;
            try
            {
                const TopoDS_Face face = TopoDS::Face(faceMap(static_cast<int>(faceId)));
                BRepAdaptor_Surface surf(face, false);
                const gp_Pnt gp(p.x(), p.y(), p.z());

                switch (surf.GetType())
                {
                case GeomAbs_Plane:
                {
                    const gp_Pln pln = surf.Plane();
                    const gp_Dir n = pln.Axis().Direction();
                    const double dist = gp_Vec(pln.Location(), gp).Dot(gp_Vec(n));
                    const gp_Pnt prj = gp.Translated(gp_Vec(n) * (-dist));
                    return QVector3D(float(prj.X()), float(prj.Y()), float(prj.Z()));
                }
                case GeomAbs_Cylinder:
                {
                    const gp_Cylinder cyl = surf.Cylinder();
                    const gp_Pnt orig = cyl.Location();
                    const gp_Dir ax = cyl.Axis().Direction();
                    const gp_Vec v(orig, gp);
                    const double zComp = v.Dot(gp_Vec(ax));
                    gp_Vec radial = v - gp_Vec(ax) * zComp;
                    if (radial.Magnitude() > 1e-8)
                    {
                        radial.Normalize();
                        const gp_Pnt prj = orig.Translated(gp_Vec(ax) * zComp + radial * cyl.Radius());
                        return QVector3D(float(prj.X()), float(prj.Y()), float(prj.Z()));
                    }
                    break;
                }
                case GeomAbs_Sphere:
                {
                    const gp_Sphere sph = surf.Sphere();
                    gp_Vec radial(sph.Location(), gp);
                    if (radial.Magnitude() > 1e-8)
                    {
                        radial.Normalize();
                        const gp_Pnt prj = sph.Location().Translated(radial * sph.Radius());
                        return QVector3D(float(prj.X()), float(prj.Y()), float(prj.Z()));
                    }
                    break;
                }
                case GeomAbs_Torus:
                {
                    const gp_Torus tor = surf.Torus();
                    const gp_Pnt orig = tor.Location();
                    const gp_Dir ax = tor.Axis().Direction();
                    const gp_Vec v(orig, gp);
                    gp_Vec inPlane = v - gp_Vec(ax) * v.Dot(gp_Vec(ax));
                    if (inPlane.Magnitude() > 1e-8)
                    {
                        inPlane.Normalize();
                        const gp_Pnt tubeCenter = orig.Translated(inPlane * tor.MajorRadius());
                        gp_Vec minorVec(tubeCenter, gp);
                        if (minorVec.Magnitude() > 1e-8)
                        {
                            minorVec.Normalize();
                            const gp_Pnt prj = tubeCenter.Translated(minorVec * tor.MinorRadius());
                            return QVector3D(float(prj.X()), float(prj.Y()), float(prj.Z()));
                        }
                    }
                    break;
                }
                default:
                {
                    Handle(Geom_Surface) gs = BRep_Tool::Surface(face);
                    if (!gs.IsNull())
                    {
                        GeomAPI_ProjectPointOnSurf proj(gp, gs);
                        if (proj.NbPoints() >= 1)
                        {
                            const gp_Pnt prj = proj.NearestPoint();
                            return QVector3D(float(prj.X()), float(prj.Y()), float(prj.Z()));
                        }
                    }
                    break;
                }
                }
            }
            catch (...) {}
            return p;
        }

        // 二维 XY 桶加速的水密封闭表面内部点奇偶射线判定器（单次查询 < 0.2 微秒）
        class ClosedSurfaceInsideClassifier
        {
        public:
            struct TriData
            {
                QVector3D a, b, c;
                float minX, maxX, minY, maxY, maxZ;
            };

            static constexpr int kGridN = 24;

            ClosedSurfaceInsideClassifier(const std::vector<MeshNode>& nodes,
                                          const std::vector<std::array<uint32_t, 4>>& surfTris /*[n0,n1,n2,faceId] 0-based*/)
            {
                m_minX = m_minY = m_minZ =  1e30f;
                m_maxX = m_maxY = m_maxZ = -1e30f;

                m_tris.reserve(surfTris.size());
                for (const auto& t : surfTris)
                {
                    TriData td;
                    td.a = nodes[t[0]].pos;
                    td.b = nodes[t[1]].pos;
                    td.c = nodes[t[2]].pos;
                    td.minX = std::min({td.a.x(), td.b.x(), td.c.x()});
                    td.maxX = std::max({td.a.x(), td.b.x(), td.c.x()});
                    td.minY = std::min({td.a.y(), td.b.y(), td.c.y()});
                    td.maxY = std::max({td.a.y(), td.b.y(), td.c.y()});
                    td.maxZ = std::max({td.a.z(), td.b.z(), td.c.z()});
                    const float minTz = std::min({td.a.z(), td.b.z(), td.c.z()});

                    m_minX = std::min(m_minX, td.minX); m_maxX = std::max(m_maxX, td.maxX);
                    m_minY = std::min(m_minY, td.minY); m_maxY = std::max(m_maxY, td.maxY);
                    m_minZ = std::min(m_minZ, minTz);   m_maxZ = std::max(m_maxZ, td.maxZ);
                    m_tris.push_back(td);
                }

                const float spanX = std::max(m_maxX - m_minX, 1e-3f);
                const float spanY = std::max(m_maxY - m_minY, 1e-3f);
                m_invDx = float(kGridN) / (spanX * 1.002f);
                m_invDy = float(kGridN) / (spanY * 1.002f);
                m_minX -= spanX * 0.001f;
                m_minY -= spanY * 0.001f;

                for (uint32_t ti = 0; ti < static_cast<uint32_t>(m_tris.size()); ++ti)
                {
                    const TriData& td = m_tris[ti];
                    const int ix0 = std::clamp(int((td.minX - m_minX) * m_invDx), 0, kGridN - 1);
                    const int ix1 = std::clamp(int((td.maxX - m_minX) * m_invDx), 0, kGridN - 1);
                    const int iy0 = std::clamp(int((td.minY - m_minY) * m_invDy), 0, kGridN - 1);
                    const int iy1 = std::clamp(int((td.maxY - m_minY) * m_invDy), 0, kGridN - 1);
                    for (int iy = iy0; iy <= iy1; ++iy)
                        for (int ix = ix0; ix <= ix1; ++ix)
                            m_bins[iy * kGridN + ix].push_back(ti);
                }
            }

            bool isStrictlyInside(const QVector3D& pt) const
            {
                if (pt.x() <= m_minX || pt.x() >= m_maxX || pt.y() <= m_minY || pt.y() >= m_maxY || pt.z() <= m_minZ || pt.z() >= m_maxZ)
                    return false;

                // 最多 3 组微小确定性无理偏移消除射线擦碰棱/顶点的退化歧义
                static constexpr double kJitters[3][2] = {
                    { 1.37e-5,  2.93e-5},
                    {-2.71e-5,  1.61e-5},
                    { 3.11e-5, -2.19e-5}
                };

                for (const auto& jit : kJitters)
                {
                    const double qx = double(pt.x()) + jit[0];
                    const double qy = double(pt.y()) + jit[1];
                    const double qz = double(pt.z());

                    const int ix = std::clamp(int((float(qx) - m_minX) * m_invDx), 0, kGridN - 1);
                    const int iy = std::clamp(int((float(qy) - m_minY) * m_invDy), 0, kGridN - 1);
                    const auto& bin = m_bins[iy * kGridN + ix];

                    int hits = 0;
                    bool degenerate = false;
                    for (uint32_t ti : bin)
                    {
                        const TriData& t = m_tris[ti];
                        if (qx < double(t.minX) - 1e-6 || qx > double(t.maxX) + 1e-6 ||
                            qy < double(t.minY) - 1e-6 || qy > double(t.maxY) + 1e-6 ||
                            qz > double(t.maxZ))
                            continue;

                        const double ax = t.a.x(), ay = t.a.y(), az = t.a.z();
                        const double bx = t.b.x(), by = t.b.y(), bz = t.b.z();
                        const double cx = t.c.x(), cy = t.c.y(), cz = t.c.z();

                        const double det = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
                        if (std::abs(det) < 1.0e-12)
                            continue; // 竖直面与 +Z 射线平行

                        const double invDet = 1.0 / det;
                        const double u = ((qx - ax) * (cy - ay) - (qy - ay) * (cx - ax)) * invDet;
                        const double v = ((bx - ax) * (qy - ay) - (by - ay) * (qx - ax)) * invDet;
                        const double w = 1.0 - u - v;

                        if (u < -1.0e-7 || v < -1.0e-7 || w < -1.0e-7)
                            continue;
                        if (std::abs(u) < 1.0e-7 || std::abs(v) < 1.0e-7 || std::abs(w) < 1.0e-7)
                        {
                            degenerate = true;
                            break;
                        }

                        const double zHit = w * az + u * bz + v * cz;
                        if (std::abs(zHit - qz) < 1.0e-6)
                            return false; // 恰好落在边界上不算严格内部
                        if (zHit > qz)
                            ++hits;
                    }

                    if (!degenerate)
                        return (hits & 1) == 1;
                }
                return false;
            }

            float minDistanceToSurfaceSq(const QVector3D& pt, float searchRadius) const
            {
                float bestD2 = searchRadius * searchRadius;
                const int ix0 = std::clamp(int((pt.x() - searchRadius - m_minX) * m_invDx), 0, kGridN - 1);
                const int ix1 = std::clamp(int((pt.x() + searchRadius - m_minX) * m_invDx), 0, kGridN - 1);
                const int iy0 = std::clamp(int((pt.y() - searchRadius - m_minY) * m_invDy), 0, kGridN - 1);
                const int iy1 = std::clamp(int((pt.y() + searchRadius - m_minY) * m_invDy), 0, kGridN - 1);

                for (int iy = iy0; iy <= iy1; ++iy)
                {
                    for (int ix = ix0; ix <= ix1; ++ix)
                    {
                        for (uint32_t ti : m_bins[iy * kGridN + ix])
                        {
                            const TriData& t = m_tris[ti];
                            // 点到三角形精确最近距离平方
                            const QVector3D ab = t.b - t.a;
                            const QVector3D ac = t.c - t.a;
                            const QVector3D ap = pt - t.a;
                            const float d1 = QVector3D::dotProduct(ab, ap);
                            const float d2 = QVector3D::dotProduct(ac, ap);
                            if (d1 <= 0.0f && d2 <= 0.0f)
                            {
                                bestD2 = std::min(bestD2, ap.lengthSquared());
                                continue;
                            }
                            const QVector3D bp = pt - t.b;
                            const float d3 = QVector3D::dotProduct(ab, bp);
                            const float d4 = QVector3D::dotProduct(ac, bp);
                            if (d3 >= 0.0f && d4 <= d3)
                            {
                                bestD2 = std::min(bestD2, bp.lengthSquared());
                                continue;
                            }
                            const float vc = d1 * d4 - d3 * d2;
                            if (vc <= 0.0f && d1 >= 0.0f && d3 <= 0.0f)
                            {
                                const float v = d1 / std::max(d1 - d3, 1e-9f);
                                bestD2 = std::min(bestD2, (pt - (t.a + ab * v)).lengthSquared());
                                continue;
                            }
                            const QVector3D cp = pt - t.c;
                            const float d5 = QVector3D::dotProduct(ab, cp);
                            const float d6 = QVector3D::dotProduct(ac, cp);
                            if (d6 >= 0.0f && d5 <= d6)
                            {
                                bestD2 = std::min(bestD2, cp.lengthSquared());
                                continue;
                            }
                            const float vb = d5 * d2 - d1 * d6;
                            if (vb <= 0.0f && d2 >= 0.0f && d6 <= 0.0f)
                            {
                                const float w = d2 / std::max(d2 - d6, 1e-9f);
                                bestD2 = std::min(bestD2, (pt - (t.a + ac * w)).lengthSquared());
                                continue;
                            }
                            const float va = d3 * d6 - d5 * d4;
                            if (va <= 0.0f && (d4 - d3) >= 0.0f && (d5 - d6) >= 0.0f)
                            {
                                const float w = (d4 - d3) / std::max((d4 - d3) + (d5 - d6), 1e-9f);
                                bestD2 = std::min(bestD2, (pt - (t.b + (t.c - t.b) * w)).lengthSquared());
                                continue;
                            }
                            const float denom = 1.0f / std::max(va + vb + vc, 1e-9f);
                            const float v = vb * denom;
                            const float w = vc * denom;
                            bestD2 = std::min(bestD2, (pt - (t.a + ab * v + ac * w)).lengthSquared());
                        }
                    }
                }
                return bestD2;
            }

        private:
            std::vector<TriData> m_tris;
            std::array<std::vector<uint32_t>, kGridN * kGridN> m_bins;
            float m_minX = 0, m_maxX = 0, m_minY = 0, m_maxY = 0, m_minZ = 0, m_maxZ = 0;
            float m_invDx = 1.0f, m_invDy = 1.0f;
        };

        // =====================================================================
        // 基于 Shewchuk RobustPredicates 的三维 Bowyer-Watson Delaunay 四面体剖分器
        // =====================================================================
        class Delaunay3DTetrahedralizer
        {
        public:
            struct TetCell
            {
                std::array<int, 4> v{-1, -1, -1, -1};     // 严格满足 rightHandedOrient > 0
                std::array<int, 4> neigh{-1, -1, -1, -1}; // 对面邻接单元索引
                bool alive = false;
                int stamp = 0;
            };

            // 偶置换外向面索引表：将对面顶点 v[f] 替换为同侧内点 p 时保持 orient(v[a], v[b], v[c], p) > 0
            static constexpr int kOppFace[4][3] = {
                {1, 3, 2}, // f=0 (opp v0)
                {0, 2, 3}, // f=1 (opp v1)
                {0, 3, 1}, // f=2 (opp v2)
                {0, 1, 2}  // f=3 (opp v3)
            };

            explicit Delaunay3DTetrahedralizer(const MxGeo::BBox3D& bounds)
            {
                const double maxAbsX = std::max({std::abs(double(bounds.minPt.x())), std::abs(double(bounds.maxPt.x())), 10.0}) * 8.0;
                const double maxAbsY = std::max({std::abs(double(bounds.minPt.y())), std::abs(double(bounds.maxPt.y())), 10.0}) * 8.0;
                const double maxAbsZ = std::max({std::abs(double(bounds.minPt.z())), std::abs(double(bounds.maxPt.z())), 10.0}) * 8.0;
                m_pred.exactinit(1, maxAbsX, maxAbsY, maxAbsZ);

                // 运行期自动标定右手行列式与外接球内正负号约定，彻底杜绝任何库约定差异
                double p0[3]  = {0.0, 0.0, 0.0};
                double px[3]  = {1.0, 0.0, 0.0};
                double py[3]  = {0.0, 1.0, 0.0};
                double pz[3]  = {0.0, 0.0, 1.0};
                double pin[3] = {0.25, 0.25, 0.25};
                const double oRef = m_pred.orient3d(p0, px, py, pz);
                m_rhSign = (oRef > 0.0) ? 1.0 : -1.0;
                m_inSphereSign = (oRef * m_pred.insphere(p0, px, py, pz, pin) > 0.0) ? 1.0 : -1.0;

                // 构造包围整个模型的超级四面体 (顶点 0..3)
                const QVector3D c = bounds.center();
                const double R = std::max(double(bounds.diagonal()) * 4.5, 100.0);
                m_pts = {
                    {double(c.x()) - 1.6 * R, double(c.y()) - 1.2 * R, double(c.z()) - 1.2 * R},
                    {double(c.x()) + 2.2 * R, double(c.y()) - 1.2 * R, double(c.z()) - 1.2 * R},
                    {double(c.x()) - 0.3 * R, double(c.y()) + 2.4 * R, double(c.z()) - 1.2 * R},
                    {double(c.x()) - 0.1 * R, double(c.y()) - 0.1 * R, double(c.z()) + 2.5 * R}
                };

                TetCell superTet;
                superTet.v = {0, 1, 2, 3};
                if (rhOrient(0, 1, 2, 3) < 0.0)
                    std::swap(superTet.v[2], superTet.v[3]);
                superTet.alive = true;
                m_cells.push_back(superTet);
                m_lastCell = 0;
            }

            // 插入新点（返回内部顶点索引 >= 4）
            int insertPoint(const QVector3D& qpt)
            {
                const std::array<double, 3> p = {double(qpt.x()), double(qpt.y()), double(qpt.z())};
                const int pIdx = static_cast<int>(m_pts.size());
                m_pts.push_back(p);

                // 1. 可见性步行定位包含 p 的种子单元
                int seed = locateContainingCell(pIdx);
                if (seed < 0)
                {
                    m_pts.pop_back();
                    return -1;
                }

                // 防重合点（若与当前四面体任一顶点距离 < 1e-5 mm 则跳过）
                for (int k = 0; k < 4; ++k)
                {
                    const auto& vk = m_pts[static_cast<std::size_t>(m_cells[seed].v[k])];
                    const double d2 = (vk[0] - p[0]) * (vk[0] - p[0])
                                    + (vk[1] - p[1]) * (vk[1] - p[1])
                                    + (vk[2] - p[2]) * (vk[2] - p[2]);
                    if (d2 < 1.0e-10)
                    {
                        m_pts.pop_back();
                        return -1;
                    }
                }

                // 2. BFS 搜集所有外接球包含 p 的 Delaunay 空腔四面体
                const int curStamp = ++m_stampCounter;
                std::vector<int> cavity;
                cavity.reserve(48);
                std::queue<int> bfs;
                m_cells[seed].stamp = curStamp;
                bfs.push(seed);
                cavity.push_back(seed);

                while (!bfs.empty())
                {
                    const int cid = bfs.front();
                    bfs.pop();
                    for (int f = 0; f < 4; ++f)
                    {
                        const int nb = m_cells[cid].neigh[f];
                        if (nb >= 0 && m_cells[nb].alive && m_cells[nb].stamp != curStamp)
                        {
                            if (inCircumsphere(nb, pIdx))
                            {
                                m_cells[nb].stamp = curStamp;
                                cavity.push_back(nb);
                                bfs.push(nb);
                            }
                        }
                    }
                }

                // 3. 星形空腔可见性修剪：保证每一个外露空腔边界面对新点 pIdx 严格形成正体积四面体！
                bool pruned = true;
                while (pruned && cavity.size() > 1)
                {
                    pruned = false;
                    for (std::size_t i = 0; i < cavity.size(); ++i)
                    {
                        const int cid = cavity[i];
                        bool badBoundary = false;
                        for (int f = 0; f < 4; ++f)
                        {
                            const int nb = m_cells[cid].neigh[f];
                            if (nb < 0 || !m_cells[nb].alive || m_cells[nb].stamp != curStamp)
                            {
                                const int va = m_cells[cid].v[kOppFace[f][0]];
                                const int vb = m_cells[cid].v[kOppFace[f][1]];
                                const int vc = m_cells[cid].v[kOppFace[f][2]];
                                if (rhOrient(va, vb, vc, pIdx) <= 0.0)
                                {
                                    badBoundary = true;
                                    break;
                                }
                            }
                        }
                        if (badBoundary && cid != seed)
                        {
                            m_cells[cid].stamp = 0;
                            cavity[i] = cavity.back();
                            cavity.pop_back();
                            pruned = true;
                            break;
                        }
                    }
                }

                // 终极安全校验：确保修剪后所有空腔外边界面对 pIdx 严格正定（防止退化共面点破坏网格拓扑）
                struct BoundaryPatch
                {
                    int va, vb, vc;
                    int outerCell;
                    int outerFaceSlot;
                };
                std::vector<BoundaryPatch> patches;
                patches.reserve(cavity.size() * 2 + 4);

                for (int cid : cavity)
                {
                    for (int f = 0; f < 4; ++f)
                    {
                        const int nb = m_cells[cid].neigh[f];
                        if (nb < 0 || !m_cells[nb].alive || m_cells[nb].stamp != curStamp)
                        {
                            const int va = m_cells[cid].v[kOppFace[f][0]];
                            const int vb = m_cells[cid].v[kOppFace[f][1]];
                            const int vc = m_cells[cid].v[kOppFace[f][2]];
                            if (rhOrient(va, vb, vc, pIdx) <= 0.0)
                            {
                                // 极端共面退化：放弃插入该冗余内点，保持现有四面体 100% 合法
                                m_pts.pop_back();
                                return -1;
                            }
                            int outerSlot = -1;
                            if (nb >= 0 && m_cells[nb].alive)
                            {
                                for (int nf = 0; nf < 4; ++nf)
                                    if (m_cells[nb].neigh[nf] == cid) { outerSlot = nf; break; }
                            }
                            patches.push_back({va, vb, vc, nb, outerSlot});
                        }
                    }
                }

                // 4. 回收旧空腔单元并建立新星形四面体簇 + 内部邻接表缝合
                for (int cid : cavity)
                {
                    m_cells[cid].alive = false;
                    m_freeSlots.push_back(cid);
                }

                struct HalfSide { int cellId; int faceIdx; };
                std::unordered_map<TriFaceKey, HalfSide, TriFaceKeyHash> internalFaces;
                internalFaces.reserve(patches.size() * 3);

                for (const BoundaryPatch& bp : patches)
                {
                    const int newCid = allocCellSlot();
                    TetCell& tc = m_cells[newCid];
                    tc.v     = {bp.va, bp.vb, bp.vc, pIdx};
                    tc.neigh = {-1, -1, -1, bp.outerCell};
                    tc.alive = true;
                    tc.stamp = 0;

                    if (bp.outerCell >= 0 && bp.outerFaceSlot >= 0)
                        m_cells[bp.outerCell].neigh[bp.outerFaceSlot] = newCid;

                    // 缝合与 pIdx 相连的 3 个辐射内侧面 (f = 0, 1, 2)
                    for (int f = 0; f < 3; ++f)
                    {
                        const TriFaceKey fk = makeSortedFaceKey(
                            tc.v[kOppFace[f][0]], tc.v[kOppFace[f][1]], tc.v[kOppFace[f][2]]);
                        auto it = internalFaces.find(fk);
                        if (it == internalFaces.end())
                        {
                            internalFaces.emplace(fk, HalfSide{newCid, f});
                        }
                        else
                        {
                            tc.neigh[f] = it->second.cellId;
                            m_cells[it->second.cellId].neigh[it->second.faceIdx] = newCid;
                        }
                    }
                    m_lastCell = newCid;
                }

                return pIdx;
            }

            const std::vector<TetCell>& cells() const { return m_cells; }

        private:
            int allocCellSlot()
            {
                if (!m_freeSlots.empty())
                {
                    const int id = m_freeSlots.back();
                    m_freeSlots.pop_back();
                    return id;
                }
                m_cells.emplace_back();
                return static_cast<int>(m_cells.size() - 1);
            }

            double rhOrient(int ia, int ib, int ic, int id)
            {
                return m_rhSign * m_pred.orient3d(
                    m_pts[ia].data(), m_pts[ib].data(), m_pts[ic].data(), m_pts[id].data());
            }

            bool inCircumsphere(int cellId, int pIdx)
            {
                const auto& v = m_cells[cellId].v;
                const double o = m_pred.orient3d(
                    m_pts[v[0]].data(), m_pts[v[1]].data(), m_pts[v[2]].data(), m_pts[v[3]].data());
                const double s = m_pred.insphere(
                    m_pts[v[0]].data(), m_pts[v[1]].data(), m_pts[v[2]].data(), m_pts[v[3]].data(), m_pts[pIdx].data());
                return (m_inSphereSign * o * s) > 0.0;
            }

            int locateContainingCell(int pIdx)
            {
                int cur = (m_lastCell >= 0 && m_lastCell < static_cast<int>(m_cells.size()) && m_cells[m_lastCell].alive)
                          ? m_lastCell : -1;
                if (cur < 0)
                {
                    for (int i = 0; i < static_cast<int>(m_cells.size()); ++i)
                        if (m_cells[i].alive) { cur = i; break; }
                }
                if (cur < 0)
                    return -1;

                const int maxSteps = static_cast<int>(m_cells.size()) + 16;
                for (int step = 0; step < maxSteps; ++step)
                {
                    bool stepped = false;
                    // 偏移轮转起始面防止共面环路振荡
                    const int fOff = step & 3;
                    for (int k = 0; k < 4; ++k)
                    {
                        const int f = (k + fOff) & 3;
                        const int va = m_cells[cur].v[kOppFace[f][0]];
                        const int vb = m_cells[cur].v[kOppFace[f][1]];
                        const int vc = m_cells[cur].v[kOppFace[f][2]];
                        if (rhOrient(va, vb, vc, pIdx) < 0.0)
                        {
                            const int nb = m_cells[cur].neigh[f];
                            if (nb >= 0 && m_cells[nb].alive)
                            {
                                cur = nb;
                                stepped = true;
                                break;
                            }
                        }
                    }
                    if (!stepped)
                        return cur;
                }

                // 线性兜底扫描
                for (int i = 0; i < static_cast<int>(m_cells.size()); ++i)
                {
                    if (!m_cells[i].alive)
                        continue;
                    bool inside = true;
                    for (int f = 0; f < 4; ++f)
                    {
                        if (rhOrient(m_cells[i].v[kOppFace[f][0]],
                                     m_cells[i].v[kOppFace[f][1]],
                                     m_cells[i].v[kOppFace[f][2]], pIdx) < -1.0e-14)
                        {
                            inside = false;
                            break;
                        }
                    }
                    if (inside)
                        return i;
                }
                return -1;
            }

            MxMesh::ExactPredicates m_pred;
            double m_rhSign = -1.0;
            double m_inSphereSign = 1.0;
            std::vector<std::array<double, 3>> m_pts;
            std::vector<TetCell> m_cells;
            std::vector<int> m_freeSlots;
            int m_lastCell = -1;
            int m_stampCounter = 1;
        };

        // 计算稀疏节点邻接图的半带宽 max_{|i-j|}
        uint32_t computeMeshBandwidth(std::size_t numNodes, const std::vector<std::vector<uint32_t>>& adj)
        {
            uint32_t bw = 0;
            for (uint32_t i = 0; i < static_cast<uint32_t>(numNodes); ++i)
            {
                for (uint32_t nb : adj[i])
                {
                    const uint32_t diff = (i > nb) ? (i - nb) : (nb - i);
                    if (diff > bw)
                        bw = diff;
                }
            }
            return bw;
        }

        // Reverse Cuthill-McKee (RCM) 稀疏刚度矩阵带宽压缩重编号
        void applyRcmRenumbering(PartMeshData& mesh)
        {
            const std::size_t N = mesh.nodes.size();
            if (N <= 2)
                return;

            std::vector<std::vector<uint32_t>> adj(N);
            auto linkPair = [&](uint32_t a1, uint32_t b1) {
                if (a1 == 0 || b1 == 0 || a1 == b1 || a1 > N || b1 > N)
                    return;
                adj[a1 - 1].push_back(b1 - 1);
                adj[b1 - 1].push_back(a1 - 1);
            };

            const int triCnt  = (mesh.order == MeshElementOrder::QuadraticSecondOrder) ? 6 : 3;
            const int quadCnt = (mesh.order == MeshElementOrder::QuadraticSecondOrder) ? 8 : 4;
            const int tetCnt  = (mesh.order == MeshElementOrder::QuadraticSecondOrder) ? 10 : 4;

            for (const auto& t : mesh.tris)
                for (int i = 0; i < triCnt; ++i)
                    for (int j = i + 1; j < triCnt; ++j)
                        linkPair(t.nodes[i], t.nodes[j]);

            for (const auto& q : mesh.quads)
                for (int i = 0; i < quadCnt; ++i)
                    for (int j = i + 1; j < quadCnt; ++j)
                        linkPair(q.nodes[i], q.nodes[j]);

            for (const auto& tet : mesh.tets)
                for (int i = 0; i < tetCnt; ++i)
                    for (int j = i + 1; j < tetCnt; ++j)
                        linkPair(tet.nodes[i], tet.nodes[j]);

            for (auto& nbList : adj)
            {
                std::sort(nbList.begin(), nbList.end());
                nbList.erase(std::unique(nbList.begin(), nbList.end()), nbList.end());
            }

            mesh.report.rcmBandwidthBefore = computeMeshBandwidth(N, adj);

            std::vector<uint8_t> visited(N, 0);
            std::vector<uint32_t> order;
            order.reserve(N);

            for (uint32_t startSeed = 0; startSeed < static_cast<uint32_t>(N); ++startSeed)
            {
                if (visited[startSeed])
                    continue;

                // 在当前连通分量中选取最小度数边缘节点作为 RCM 起点
                uint32_t bestStart = startSeed;
                std::size_t bestDeg = adj[startSeed].size();
                for (uint32_t k = startSeed + 1; k < static_cast<uint32_t>(N); ++k)
                {
                    if (!visited[k] && adj[k].size() < bestDeg && !adj[k].empty())
                    {
                        bestDeg = adj[k].size();
                        bestStart = k;
                    }
                }

                const std::size_t compBegin = order.size();
                std::queue<uint32_t> q;
                visited[bestStart] = 1;
                q.push(bestStart);

                while (!q.empty())
                {
                    const uint32_t u = q.front();
                    q.pop();
                    order.push_back(u);

                    std::vector<uint32_t> nexts;
                    for (uint32_t v : adj[u])
                    {
                        if (!visited[v])
                        {
                            visited[v] = 1;
                            nexts.push_back(v);
                        }
                    }
                    std::sort(nexts.begin(), nexts.end(), [&](uint32_t a, uint32_t b) {
                        return adj[a].size() < adj[b].size();
                    });
                    for (uint32_t v : nexts)
                        q.push(v);
                }

                std::reverse(order.begin() + static_cast<std::ptrdiff_t>(compBegin), order.end());
            }

            // old0Based -> new1Based
            std::vector<uint32_t> oldToNew1(N, 0);
            std::vector<MeshNode> reorderedNodes(N);
            for (std::size_t newIdx = 0; newIdx < N; ++newIdx)
            {
                const uint32_t oldIdx = order[newIdx];
                oldToNew1[oldIdx] = static_cast<uint32_t>(newIdx + 1);
                reorderedNodes[newIdx] = mesh.nodes[oldIdx];
                reorderedNodes[newIdx].id = static_cast<uint32_t>(newIdx + 1);
            }

            // 校验 RCM 是否确实降低带宽，仅当更优时应用重排
            std::vector<std::vector<uint32_t>> newAdj(N);
            for (uint32_t u = 0; u < static_cast<uint32_t>(N); ++u)
            {
                const uint32_t nu = oldToNew1[u] - 1;
                for (uint32_t v : adj[u])
                    newAdj[nu].push_back(oldToNew1[v] - 1);
            }
            const uint32_t bwAfter = computeMeshBandwidth(N, newAdj);
            if (bwAfter >= mesh.report.rcmBandwidthBefore)
            {
                mesh.report.rcmBandwidthAfter = mesh.report.rcmBandwidthBefore;
                return;
            }

            mesh.nodes = std::move(reorderedNodes);
            auto remapId = [&](uint32_t& id) {
                if (id >= 1 && id <= N)
                    id = oldToNew1[id - 1];
            };
            for (auto& b : mesh.bars)  for (auto& nid : b.nodes)   remapId(nid);
            for (auto& t : mesh.tris)  for (auto& nid : t.nodes)   remapId(nid);
            for (auto& q : mesh.quads) for (auto& nid : q.nodes)   remapId(nid);
            for (auto& e : mesh.tets)  for (auto& nid : e.nodes)   remapId(nid);
            for (auto& r : mesh.rbeSpiders)
            {
                remapId(r.masterNodeId);
                for (auto& sn : r.slaveNodeIds)
                    remapId(sn);
            }
            mesh.report.rcmBandwidthAfter = bwAfter;
        }
    } // namespace

    bool MxMeshEngine::generatePrototypeMesh(const MxGeo::PartPrototype& proto,
                                             const MeshSizingConfig& config,
                                             PartMeshData& outMesh,
                                             QString& outError,
                                             const std::atomic<bool>* cancelFlag)
    {
        QElapsedTimer timer;
        timer.start();

        outMesh = PartMeshData{};
        outMesh.protoId       = proto.protoId;
        outMesh.order         = config.elementOrder;
        outMesh.surfacePolicy = config.surfacePolicy;

        if (proto.shape.IsNull())
        {
            outError = QStringLiteral("原型几何 B-Rep 为空，无法执行网格剖分。");
            return false;
        }

        // 1. 线程隔离深拷贝 B-Rep（彻底杜绝多线程并发离散时污染共享 OCCT Poly_Triangulation 句柄！）
        TopoDS_Shape localShape;
        try
        {
            localShape = BRepBuilderAPI_Copy(proto.shape, true, false).Shape();
            BRepTools::Clean(localShape);
        }
        catch (...)
        {
            outError = QStringLiteral("原型几何线程隔离深拷贝异常。");
            return false;
        }

        TopTools_IndexedMapOfShape vMap, eMap, fMap;
        TopExp::MapShapes(localShape, TopAbs_VERTEX, vMap);
        TopExp::MapShapes(localShape, TopAbs_EDGE,   eMap);
        TopExp::MapShapes(localShape, TopAbs_FACE,   fMap);

        const BackgroundSizingField sizing(proto, config);
        const double maxInitDefl = std::max(1.20, sizing.minSize() * 0.45);
        const double initDefl = std::clamp(sizing.minSize() * 0.26, 0.12, maxInitDefl);
        const double initAng  = std::clamp(config.curvatureAngleDeg * 1.15, 14.0, 68.0) * (kPi / 180.0);

        try
        {
            BRepMesh_IncrementalMesh(localShape, initDefl, false, initAng, false);
        }
        catch (...)
        {
            outError = QStringLiteral("初始共形曲面种子离散异常。");
            return false;
        }

        if (cancelFlag && cancelFlag->load(std::memory_order_relaxed))
        {
            outError = QStringLiteral("网格剖分任务已被用户取消。");
            return false;
        }

        // 2. 提取跨缝水密焊接种子表面三角网，并建立 0D/1D/2D 精确拓扑归属映射
        std::vector<MeshNode> nodes;
        std::vector<std::array<uint32_t, 4>> workTris; // [v0, v1, v2 (0-based), geomFaceId (1-based)]
        std::unordered_map<uint64_t, uint32_t> featureEdgeMap; // edgeKey(u0,v0) -> 1-based geomEdgeId

        constexpr double kWeldCell = 1.0e-3;
        struct GridKey
        {
            int64_t x, y, z;
            bool operator==(const GridKey& o) const { return x == o.x && y == o.y && z == o.z; }
        };
        struct GridHash
        {
            std::size_t operator()(const GridKey& k) const noexcept
            {
                return std::size_t(k.x * 73856093LL) ^ std::size_t(k.y * 19349663LL) ^ std::size_t(k.z * 83492791LL);
            }
        };
        std::unordered_map<GridKey, std::vector<uint32_t>, GridHash> weldBuckets;

        auto findOrInsertWeldedNode = [&](const QVector3D& pt, uint8_t dim, uint32_t subId) -> uint32_t {
            const int64_t gx = static_cast<int64_t>(std::llround(double(pt.x()) / kWeldCell));
            const int64_t gy = static_cast<int64_t>(std::llround(double(pt.y()) / kWeldCell));
            const int64_t gz = static_cast<int64_t>(std::llround(double(pt.z()) / kWeldCell));

            for (int64_t dz = -1; dz <= 1; ++dz)
            {
                for (int64_t dy = -1; dy <= 1; ++dy)
                {
                    for (int64_t dx = -1; dx <= 1; ++dx)
                    {
                        auto it = weldBuckets.find({gx + dx, gy + dy, gz + dz});
                        if (it == weldBuckets.end())
                            continue;
                        for (uint32_t idx : it->second)
                        {
                            if ((nodes[idx].pos - pt).lengthSquared() <= 2.5e-6f)
                            {
                                if (dim < nodes[idx].topoDim)
                                {
                                    nodes[idx].topoDim   = dim;
                                    nodes[idx].topoSubId = subId;
                                }
                                return idx;
                            }
                        }
                    }
                }
            }

            const uint32_t newIdx = static_cast<uint32_t>(nodes.size());
            MeshNode mn;
            mn.id        = newIdx + 1;
            mn.pos       = pt;
            mn.topoDim   = dim;
            mn.topoSubId = subId;
            nodes.push_back(mn);
            weldBuckets[{gx, gy, gz}].push_back(newIdx);
            return newIdx;
        };

        // 先注册全部 0D 拓扑顶点，锁定精确几何角点
        for (int vi = 1; vi <= vMap.Extent(); ++vi)
        {
            const gp_Pnt vp = BRep_Tool::Pnt(TopoDS::Vertex(vMap(vi)));
            findOrInsertWeldedNode(QVector3D(float(vp.X()), float(vp.Y()), float(vp.Z())), 0, static_cast<uint32_t>(vi));
        }

        for (int fi = 1; fi <= fMap.Extent(); ++fi)
        {
            const TopoDS_Face face = TopoDS::Face(fMap(fi));
            TopLoc_Location loc;
            const Handle(Poly_Triangulation) poly = BRep_Tool::Triangulation(face, loc);
            if (poly.IsNull() || poly->NbTriangles() == 0)
                continue;

            const gp_Trsf tr = loc.Transformation();
            const bool rev = (face.Orientation() == TopAbs_REVERSED);

            std::vector<uint32_t> localToGlobal(static_cast<std::size_t>(poly->NbNodes() + 1), 0);
            for (int ni = 1; ni <= poly->NbNodes(); ++ni)
            {
                const gp_Pnt p = poly->Node(ni).Transformed(tr);
                localToGlobal[static_cast<std::size_t>(ni)] = findOrInsertWeldedNode(
                    QVector3D(float(p.X()), float(p.Y()), float(p.Z())), 2, static_cast<uint32_t>(fi));
            }

            // 标记该面上所有 1D B-Rep 边界特征边
            TopTools_IndexedMapOfShape faceEdges;
            TopExp::MapShapes(face, TopAbs_EDGE, faceEdges);
            for (int fe = 1; fe <= faceEdges.Extent(); ++fe)
            {
                const TopoDS_Edge edge = TopoDS::Edge(faceEdges(fe));
                const int globalEdgeId = eMap.FindIndex(edge);
                if (globalEdgeId <= 0)
                    continue;
                const Handle(Poly_PolygonOnTriangulation) ePoly = BRep_Tool::PolygonOnTriangulation(edge, poly, loc);
                if (ePoly.IsNull())
                    continue;
                const TColStd_Array1OfInteger& eNodes = ePoly->Nodes();
                for (int k = eNodes.Lower(); k <= eNodes.Upper(); ++k)
                {
                    const int ln = eNodes(k);
                    if (ln >= 1 && ln <= poly->NbNodes())
                    {
                        const uint32_t gIdx = localToGlobal[static_cast<std::size_t>(ln)];
                        if (nodes[gIdx].topoDim > 1)
                        {
                            nodes[gIdx].topoDim   = 1;
                            nodes[gIdx].topoSubId = static_cast<uint32_t>(globalEdgeId);
                        }
                        if (k > eNodes.Lower())
                        {
                            const int prevLn = eNodes(k - 1);
                            if (prevLn >= 1 && prevLn <= poly->NbNodes())
                            {
                                const uint32_t prevG = localToGlobal[static_cast<std::size_t>(prevLn)];
                                if (prevG != gIdx)
                                    featureEdgeMap[edgeKey(prevG, gIdx)] = static_cast<uint32_t>(globalEdgeId);
                            }
                        }
                    }
                }
            }

            for (int ti = 1; ti <= poly->NbTriangles(); ++ti)
            {
                int i1 = 0, i2 = 0, i3 = 0;
                poly->Triangle(ti).Get(i1, i2, i3);
                if (rev)
                    std::swap(i2, i3);
                const uint32_t g1 = localToGlobal[static_cast<std::size_t>(i1)];
                const uint32_t g2 = localToGlobal[static_cast<std::size_t>(i2)];
                const uint32_t g3 = localToGlobal[static_cast<std::size_t>(i3)];
                if (g1 != g2 && g2 != g3 && g3 != g1)
                    workTris.push_back({g1, g2, g3, static_cast<uint32_t>(fi)});
            }
        }

        if (workTris.empty())
        {
            outError = QStringLiteral("未能从原型几何提取有效表面网格。");
            return false;
        }

        // 校验外表面整体朝向（若有向散度体积 < 0 则统一翻转为严格外向法线）
        {
            double signedSurfVol6 = 0.0;
            for (const auto& t : workTris)
            {
                signedSurfVol6 += double(QVector3D::dotProduct(
                    nodes[t[0]].pos, QVector3D::crossProduct(nodes[t[1]].pos, nodes[t[2]].pos)));
            }
            if (signedSurfVol6 < 0.0)
            {
                for (auto& t : workTris)
                    std::swap(t[1], t[2]);
            }
        }

        // 3. 共形标记边细分加密 (Conforming Marked-Edge Subdivision) + Delaunay 对角翻转 + 真实曲面切向光顺
        //    每轮严格以无向边键 (min, max) 唯一决定分裂中点，100% 保持 0 自由悬空边与跨缝水密流形性！
        auto runDelaunaySurfaceFlips = [&]() {
            struct AdjSlot { uint32_t triIdx; int localOpp; };
            for (int pass = 0; pass < 2; ++pass)
            {
                std::unordered_map<uint64_t, std::vector<AdjSlot>> edgeTris;
                edgeTris.reserve(workTris.size() * 2);
                for (uint32_t ti = 0; ti < static_cast<uint32_t>(workTris.size()); ++ti)
                {
                    const auto& t = workTris[ti];
                    edgeTris[edgeKey(t[1], t[2])].push_back({ti, 0});
                    edgeTris[edgeKey(t[2], t[0])].push_back({ti, 1});
                    edgeTris[edgeKey(t[0], t[1])].push_back({ti, 2});
                }

                std::vector<uint8_t> touched(workTris.size(), 0);
                int flipped = 0;
                for (const auto& kv : edgeTris)
                {
                    if (kv.second.size() != 2 || featureEdgeMap.count(kv.first))
                        continue;
                    const uint32_t tA = kv.second[0].triIdx;
                    const uint32_t tB = kv.second[1].triIdx;
                    if (touched[tA] || touched[tB])
                        continue;
                    if (workTris[tA][3] != workTris[tB][3])
                        continue;

                    const int oppA = kv.second[0].localOpp;
                    const uint32_t c  = workTris[tA][oppA];
                    const uint32_t a  = workTris[tA][(oppA + 1) % 3];
                    const uint32_t b  = workTris[tA][(oppA + 2) % 3];
                    const uint32_t d  = workTris[tB][kv.second[1].localOpp];
                    if (c == d)
                        continue;

                    // 避免生成已存在的重复内边
                    if (edgeTris.count(edgeKey(c, d)))
                        continue;

                    const QVector3D& pa = nodes[a].pos;
                    const QVector3D& pb = nodes[b].pos;
                    const QVector3D& pc = nodes[c].pos;
                    const QVector3D& pd = nodes[d].pos;

                    const QVector3D nOrig1 = QVector3D::crossProduct(pb - pa, pc - pa);
                    const QVector3D nOrig2 = QVector3D::crossProduct(pa - pb, pd - pb);
                    if (nOrig1.lengthSquared() < 1e-12f || nOrig2.lengthSquared() < 1e-12f)
                        continue;
                    const QVector3D uOrig1 = nOrig1.normalized();
                    const QVector3D uOrig2 = nOrig2.normalized();
                    // 已确认 tA 与 tB 同属一个解析 B-Rep 曲面且不跨任何特征边，放宽至 ~38° 允许圆柱/圆角面正常执行 Delaunay 翻边消除锯齿斜梯
                    if (QVector3D::dotProduct(uOrig1, uOrig2) < 0.78f)
                        continue;

                    // 翻转后两个新三角形：(c, a, d) 与 (c, d, b)
                    const QVector3D nNew1 = QVector3D::crossProduct(pa - pc, pd - pc);
                    const QVector3D nNew2 = QVector3D::crossProduct(pd - pc, pb - pc);
                    if (nNew1.lengthSquared() < 1e-12f || nNew2.lengthSquared() < 1e-12f)
                        continue;
                    const QVector3D refN = (uOrig1 + uOrig2).normalized();
                    if (QVector3D::dotProduct(nNew1.normalized(), refN) < 0.85f ||
                        QVector3D::dotProduct(nNew2.normalized(), refN) < 0.85f)
                        continue;

                    const double oldMinQ = std::min(computeTriQuality(pa, pb, pc), computeTriQuality(pb, pa, pd));
                    const double newMinQ = std::min(computeTriQuality(pc, pa, pd), computeTriQuality(pc, pd, pb));
                    if (newMinQ > oldMinQ + 0.015)
                    {
                        workTris[tA] = {c, a, d, workTris[tA][3]};
                        workTris[tB] = {c, d, b, workTris[tB][3]};
                        touched[tA] = touched[tB] = 1;
                        ++flipped;
                    }
                }
                if (flipped == 0)
                    break;
            }
        };

        auto runTangentialSurfaceSmooth = [&](int iterations) {
            for (int it = 0; it < iterations; ++it)
            {
                std::vector<QVector3D> accum(nodes.size(), QVector3D(0, 0, 0));
                std::vector<uint32_t> deg(nodes.size(), 0);
                std::vector<std::vector<uint32_t>> nodeTris(nodes.size());

                for (uint32_t ti = 0; ti < static_cast<uint32_t>(workTris.size()); ++ti)
                {
                    const auto& t = workTris[ti];
                    for (int k = 0; k < 3; ++k)
                    {
                        const uint32_t u = t[k];
                        const uint32_t v = t[(k + 1) % 3];
                        accum[u] += nodes[v].pos;
                        accum[v] += nodes[u].pos;
                        ++deg[u];
                        ++deg[v];
                        nodeTris[u].push_back(ti);
                    }
                }

                for (std::size_t ni = 0; ni < nodes.size(); ++ni)
                {
                    if (nodes[ni].topoDim != 2 || deg[ni] < 3)
                        continue;
                    const QVector3D oldPos = nodes[ni].pos;
                    const QVector3D target = oldPos * 0.45f + (accum[ni] / float(deg[ni])) * 0.55f;
                    const QVector3D prjPos = projectPointToOcctFace(target, fMap, nodes[ni].topoSubId);

                    // 质量与法向保护回滚校验
                    double oldMinQ = 1.0;
                    QVector3D avgN(0, 0, 0);
                    for (uint32_t ti : nodeTris[ni])
                    {
                        const auto& t = workTris[ti];
                        oldMinQ = std::min(oldMinQ, computeTriQuality(nodes[t[0]].pos, nodes[t[1]].pos, nodes[t[2]].pos));
                        avgN += QVector3D::crossProduct(nodes[t[1]].pos - nodes[t[0]].pos, nodes[t[2]].pos - nodes[t[0]].pos).normalized();
                    }
                    avgN.normalize();

                    nodes[ni].pos = prjPos;
                    bool accept = true;
                    double newMinQ = 1.0;
                    for (uint32_t ti : nodeTris[ni])
                    {
                        const auto& t = workTris[ti];
                        const QVector3D nn = QVector3D::crossProduct(nodes[t[1]].pos - nodes[t[0]].pos, nodes[t[2]].pos - nodes[t[0]].pos);
                        if (nn.lengthSquared() < 1e-12f || QVector3D::dotProduct(nn.normalized(), avgN) < 0.4f)
                        {
                            accept = false;
                            break;
                        }
                        newMinQ = std::min(newMinQ, computeTriQuality(nodes[t[0]].pos, nodes[t[1]].pos, nodes[t[2]].pos));
                    }
                    if (!accept || newMinQ < std::min(oldMinQ * 0.85, 0.20))
                        nodes[ni].pos = oldPos;
                }
            }
        };

        for (int refPass = 0; refPass < 10; ++refPass)
        {
            if (cancelFlag && cancelFlag->load(std::memory_order_relaxed))
            {
                outError = QStringLiteral("网格剖分任务已取消。");
                return false;
            }
            if (workTris.size() > 32000)
                break;

            // 收集所有超长无向边及其两侧所属几何面（共享特征边同时兼顾两侧面最小目标尺寸，确保孔口与端面环形过渡对称均匀）
            struct SharedEdgeFaces
            {
                uint32_t faceA = 0;
                uint32_t faceB = 0;
            };
            std::unordered_map<uint64_t, SharedEdgeFaces> edgeOwnerFace;
            edgeOwnerFace.reserve(workTris.size() * 2);
            auto recordEdgeFace = [&](uint32_t u, uint32_t v, uint32_t fid) {
                auto& slot = edgeOwnerFace[edgeKey(u, v)];
                if (slot.faceA == 0)
                    slot.faceA = fid;
                else if (slot.faceB == 0 && slot.faceA != fid)
                    slot.faceB = fid;
            };
            for (const auto& t : workTris)
            {
                recordEdgeFace(t[0], t[1], t[3]);
                recordEdgeFace(t[1], t[2], t[3]);
                recordEdgeFace(t[2], t[0], t[3]);
            }

            std::unordered_map<uint64_t, uint32_t> splitMidNode;
            for (const auto& kv : edgeOwnerFace)
            {
                const uint32_t u = static_cast<uint32_t>(kv.first >> 32);
                const uint32_t v = static_cast<uint32_t>(kv.first & 0xFFFFFFFFULL);
                const QVector3D mid = (nodes[u].pos + nodes[v].pos) * 0.5f;
                const double len = (nodes[v].pos - nodes[u].pos).length();
                auto itFeat = featureEdgeMap.find(kv.first);
                const uint32_t eid = (itFeat != featureEdgeMap.end()) ? itFeat->second : 0;
                double targetH = sizing.eval(mid, kv.second.faceA, eid);
                if (kv.second.faceB > 0)
                    targetH = std::min(targetH, sizing.eval(mid, kv.second.faceB, eid));

                if (len > targetH * 1.34)
                {
                    MeshNode mn;
                    mn.id = static_cast<uint32_t>(nodes.size() + 1);
                    if (eid > 0)
                    {
                        mn.pos       = projectPointToOcctEdge(mid, eMap, eid);
                        mn.topoDim   = 1;
                        mn.topoSubId = eid;
                    }
                    else
                    {
                        mn.pos       = projectPointToOcctFace(mid, fMap, kv.second.faceA);
                        mn.topoDim   = 2;
                        mn.topoSubId = kv.second.faceA;
                    }
                    const uint32_t midIdx = static_cast<uint32_t>(nodes.size());
                    nodes.push_back(mn);
                    splitMidNode.emplace(kv.first, midIdx);

                    if (eid > 0)
                    {
                        featureEdgeMap.erase(kv.first);
                        featureEdgeMap[edgeKey(u, midIdx)] = eid;
                        featureEdgeMap[edgeKey(midIdx, v)] = eid;
                    }
                }
            }

            if (splitMidNode.empty())
                break;

            std::vector<std::array<uint32_t, 4>> nextTris;
            nextTris.reserve(workTris.size() + splitMidNode.size() * 2);

            for (const auto& t : workTris)
            {
                const uint32_t v[3] = {t[0], t[1], t[2]};
                const uint32_t fid  = t[3];
                int m[3] = {-1, -1, -1}; // m[0]=edge(v0,v1), m[1]=edge(v1,v2), m[2]=edge(v2,v0)
                int splitCnt = 0;
                for (int k = 0; k < 3; ++k)
                {
                    auto it = splitMidNode.find(edgeKey(v[k], v[(k + 1) % 3]));
                    if (it != splitMidNode.end())
                    {
                        m[k] = static_cast<int>(it->second);
                        ++splitCnt;
                    }
                }

                if (splitCnt == 0)
                {
                    nextTris.push_back(t);
                }
                else if (splitCnt == 3)
                {
                    const uint32_t m0 = uint32_t(m[0]), m1 = uint32_t(m[1]), m2 = uint32_t(m[2]);
                    nextTris.push_back({v[0], m0, m2, fid});
                    nextTris.push_back({m0, v[1], m1, fid});
                    nextTris.push_back({m2, m1, v[2], fid});
                    nextTris.push_back({m0, m1, m2,   fid});
                }
                else if (splitCnt == 1)
                {
                    int k = (m[0] >= 0) ? 0 : ((m[1] >= 0) ? 1 : 2);
                    const uint32_t a = v[k], b = v[(k + 1) % 3], c = v[(k + 2) % 3];
                    const uint32_t mk = uint32_t(m[k]);
                    nextTris.push_back({a, mk, c, fid});
                    nextTris.push_back({mk, b, c, fid});
                }
                else // splitCnt == 2
                {
                    // 寻找唯一未分裂边 kUn (则分裂边为 (kUn+1)%3 与 (kUn+2)%3)
                    int kUn = (m[0] < 0) ? 0 : ((m[1] < 0) ? 1 : 2);
                    const uint32_t b = v[kUn];
                    const uint32_t c = v[(kUn + 1) % 3];
                    const uint32_t a = v[(kUn + 2) % 3];
                    const uint32_t mca = uint32_t(m[(kUn + 1) % 3]); // edge(c, a)
                    const uint32_t mab = uint32_t(m[(kUn + 2) % 3]); // edge(a, b)

                    nextTris.push_back({a, mab, mca, fid});
                    if ((nodes[mab].pos - nodes[c].pos).lengthSquared() <= (nodes[b].pos - nodes[mca].pos).lengthSquared())
                    {
                        nextTris.push_back({mab, b, c,   fid});
                        nextTris.push_back({mab, c, mca, fid});
                    }
                    else
                    {
                        nextTris.push_back({mab, b, mca, fid});
                        nextTris.push_back({b,   c, mca, fid});
                    }
                }
            }

            workTris = std::move(nextTris);
            runDelaunaySurfaceFlips();
            runTangentialSurfaceSmooth(1);
        }

        runDelaunaySurfaceFlips();
        runTangentialSurfaceSmooth(3);

        // 4. 提取 1D 拓扑边网格单元 (Bar2)
        uint32_t nextBarId = 1;
        for (const auto& kv : featureEdgeMap)
        {
            const uint32_t u = static_cast<uint32_t>(kv.first >> 32);
            const uint32_t v = static_cast<uint32_t>(kv.first & 0xFFFFFFFFULL);
            MeshBarElement bar;
            bar.id = nextBarId++;
            bar.nodes = {u + 1, v + 1, 0};
            bar.geomEdgeId = kv.second;
            outMesh.bars.push_back(bar);
        }

        // 5. 三维约束 Delaunay 体网格剖分（基于 Shewchuk RobustPredicates + 自适应 BCC 体心立方内点）
        if (config.generateVolumeTetMesh)
        {
            ClosedSurfaceInsideClassifier insideClassifier(nodes, workTris);
            MxGeo::BBox3D meshBounds;
            for (const auto& nd : nodes)
                meshBounds.expand(nd.pos);

            // 5.1 生成分级 BCC（体心立方）内部 Steiner 点，天然形成 60°/90° 各向同性高质量四面体晶格！
            struct InteriorPt { QVector3D pos; double h; };
            std::vector<InteriorPt> interiorCandidates;

            const double baseStep = std::clamp(sizing.minSize() * 1.05,
                                               std::max(double(meshBounds.diagonal()) / 38.0, 0.8),
                                               sizing.maxSize());
            const int nx = std::clamp(int(std::ceil((meshBounds.maxPt.x() - meshBounds.minPt.x()) / baseStep)), 1, 42);
            const int ny = std::clamp(int(std::ceil((meshBounds.maxPt.y() - meshBounds.minPt.y()) / baseStep)), 1, 42);
            const int nz = std::clamp(int(std::ceil((meshBounds.maxPt.z() - meshBounds.minPt.z()) / baseStep)), 1, 42);

            auto tryAcceptBccPoint = [&](const QVector3D& p) {
                if (!insideClassifier.isStrictlyInside(p))
                    return;
                const double hLoc = sizing.eval(p, 0, 0);
                const float clearR = float(hLoc * 0.44);
                if (insideClassifier.minDistanceToSurfaceSq(p, clearR) < clearR * clearR * 0.98f)
                    return;
                interiorCandidates.push_back({p, hLoc});
            };

            for (int iz = 0; iz <= nz; ++iz)
            {
                if (cancelFlag && cancelFlag->load(std::memory_order_relaxed))
                {
                    outError = QStringLiteral("网格剖分已由用户中止");
                    return false;
                }
                const float z0 = meshBounds.minPt.z() + float(iz * baseStep);
                for (int iy = 0; iy <= ny; ++iy)
                {
                    const float y0 = meshBounds.minPt.y() + float(iy * baseStep);
                    for (int ix = 0; ix <= nx; ++ix)
                    {
                        const float x0 = meshBounds.minPt.x() + float(ix * baseStep);
                        // 微小确定性扰动 (1e-4 * step) 消除严格共球退化但完全保持晶格等距性
                        const float jx = float(((ix * 73 + iy * 37 + iz * 19) % 11 - 5) * 1.0e-4 * baseStep);
                        const float jy = float(((ix * 29 + iy * 83 + iz * 43) % 11 - 5) * 1.0e-4 * baseStep);
                        const float jz = float(((ix * 53 + iy * 17 + iz * 97) % 11 - 5) * 1.0e-4 * baseStep);
                        tryAcceptBccPoint(QVector3D(x0 + jx, y0 + jy, z0 + jz));

                        if (ix < nx && iy < ny && iz < nz)
                        {
                            tryAcceptBccPoint(QVector3D(x0 + float(0.5 * baseStep) - jy,
                                                        y0 + float(0.5 * baseStep) + jz,
                                                        z0 + float(0.5 * baseStep) - jx));
                        }
                    }
                }
            }

            // 按背景尺寸场对稠密 BCC 候选点执行泊松圆盘间距抽稀（粗尺寸区自动稀疏，局部加密区保留高密度！）
            std::vector<uint32_t> acceptedInteriorNodeIndices;
            {
                const float cellH = float(std::max(sizing.minSize() * 0.65, 0.5));
                std::unordered_map<GridKey, std::vector<QVector3D>, GridHash> spacingGrid;

                for (const InteriorPt& cand : interiorCandidates)
                {
                    const float minSep = float(cand.h * 0.68);
                    const float minSep2 = minSep * minSep;
                    const int radCells = int(std::ceil(minSep / cellH));
                    const int64_t cx = int64_t(std::floor(cand.pos.x() / cellH));
                    const int64_t cy = int64_t(std::floor(cand.pos.y() / cellH));
                    const int64_t cz = int64_t(std::floor(cand.pos.z() / cellH));

                    bool tooClose = false;
                    for (int64_t dz = -radCells; dz <= radCells && !tooClose; ++dz)
                    {
                        for (int64_t dy = -radCells; dy <= radCells && !tooClose; ++dy)
                        {
                            for (int64_t dx = -radCells; dx <= radCells && !tooClose; ++dx)
                            {
                                auto it = spacingGrid.find({cx + dx, cy + dy, cz + dz});
                                if (it == spacingGrid.end())
                                    continue;
                                for (const QVector3D& q : it->second)
                                {
                                    if ((q - cand.pos).lengthSquared() < minSep2)
                                    {
                                        tooClose = true;
                                        break;
                                    }
                                }
                            }
                        }
                    }

                    if (!tooClose)
                    {
                        spacingGrid[{cx, cy, cz}].push_back(cand.pos);
                        MeshNode inNode;
                        inNode.id        = static_cast<uint32_t>(nodes.size() + 1);
                        inNode.pos       = cand.pos;
                        inNode.topoDim   = 3;
                        inNode.topoSubId = 1;
                        acceptedInteriorNodeIndices.push_back(static_cast<uint32_t>(nodes.size()));
                        nodes.push_back(inNode);
                    }
                }
            }

            // 5.2 按 3D 莫顿空间序将全部表面节点 + 内部 BCC 节点插入 Bowyer-Watson Delaunay 内核
            Delaunay3DTetrahedralizer dt(meshBounds);

            std::vector<uint32_t> insertOrder(nodes.size());
            std::iota(insertOrder.begin(), insertOrder.end(), 0u);
            const QVector3D bMin = meshBounds.minPt;
            const QVector3D bSpan = meshBounds.maxPt - meshBounds.minPt;
            auto mortonKey3D = [&](const QVector3D& p) -> uint32_t {
                const uint32_t ix = std::clamp(uint32_t(((p.x() - bMin.x()) / std::max(bSpan.x(), 1e-3f)) * 1023.0f), 0u, 1023u);
                const uint32_t iy = std::clamp(uint32_t(((p.y() - bMin.y()) / std::max(bSpan.y(), 1e-3f)) * 1023.0f), 0u, 1023u);
                const uint32_t iz = std::clamp(uint32_t(((p.z() - bMin.z()) / std::max(bSpan.z(), 1e-3f)) * 1023.0f), 0u, 1023u);
                auto expand10 = [](uint32_t v) -> uint32_t {
                    v = (v | (v << 16)) & 0x030000FFu;
                    v = (v | (v <<  8)) & 0x0300F00Fu;
                    v = (v | (v <<  4)) & 0x030C30C3u;
                    v = (v | (v <<  2)) & 0x09249249u;
                    return v;
                };
                return (expand10(ix) << 2) | (expand10(iy) << 1) | expand10(iz);
            };
            std::sort(insertOrder.begin(), insertOrder.end(), [&](uint32_t a, uint32_t b) {
                return mortonKey3D(nodes[a].pos) < mortonKey3D(nodes[b].pos);
            });

            std::vector<int> dtVertToMeshNode;
            dtVertToMeshNode.resize(4, -1); // 0..3 为超级四面体顶点

            std::size_t dtInsertCounter = 0;
            for (uint32_t meshNodeIdx : insertOrder)
            {
                if ((++dtInsertCounter & 63u) == 0u && cancelFlag && cancelFlag->load(std::memory_order_relaxed))
                {
                    outError = QStringLiteral("网格剖分已由用户中止");
                    return false;
                }
                const int dtIdx = dt.insertPoint(nodes[meshNodeIdx].pos);
                if (dtIdx >= static_cast<int>(dtVertToMeshNode.size()))
                    dtVertToMeshNode.resize(static_cast<std::size_t>(dtIdx + 1), -1);
                if (dtIdx >= 4)
                    dtVertToMeshNode[static_cast<std::size_t>(dtIdx)] = static_cast<int>(meshNodeIdx);
            }

            // 建立原始表面边快速查询集，过滤横跨凹槽/内孔空腔的跨界非实体四面体弦
            std::unordered_set<uint64_t> surfaceEdgeSet;
            surfaceEdgeSet.reserve(workTris.size() * 2);
            for (const auto& t : workTris)
            {
                surfaceEdgeSet.insert(edgeKey(t[0], t[1]));
                surfaceEdgeSet.insert(edgeKey(t[1], t[2]));
                surfaceEdgeSet.insert(edgeKey(t[2], t[0]));
            }

            uint32_t nextTetId = 1;
            std::size_t dtCellCounter = 0;
            for (const auto& cell : dt.cells())
            {
                if ((++dtCellCounter & 255u) == 0u && cancelFlag && cancelFlag->load(std::memory_order_relaxed))
                {
                    outError = QStringLiteral("网格剖分已由用户中止");
                    return false;
                }
                if (!cell.alive)
                    continue;
                if (cell.v[0] < 4 || cell.v[1] < 4 || cell.v[2] < 4 || cell.v[3] < 4)
                    continue;

                const uint32_t n0 = static_cast<uint32_t>(dtVertToMeshNode[cell.v[0]]);
                const uint32_t n1 = static_cast<uint32_t>(dtVertToMeshNode[cell.v[1]]);
                const uint32_t n2 = static_cast<uint32_t>(dtVertToMeshNode[cell.v[2]]);
                const uint32_t n3 = static_cast<uint32_t>(dtVertToMeshNode[cell.v[3]]);

                const QVector3D& p0 = nodes[n0].pos;
                const QVector3D& p1 = nodes[n1].pos;
                const QVector3D& p2 = nodes[n2].pos;
                const QVector3D& p3 = nodes[n3].pos;

                // 排除 4 点共处于同一平面 B-Rep 面的零厚度边界退化薄片
                const double v6 = signedTet6Volume(p0, p1, p2, p3);
                if (v6 <= 1.0e-9)
                    continue;

                const QVector3D centroid = (p0 + p1 + p2 + p3) * 0.25f;
                if (!insideClassifier.isStrictlyInside(centroid))
                    continue;

                // 凹腔/圆孔跨弦保护：若四面体某条棱连接两个不相邻边界节点且并非表面网格棱，其棱中点必须在实体内部！
                const uint32_t tv[4] = {n0, n1, n2, n3};
                bool bridgesConcaveVoid = false;
                for (int i = 0; i < 4 && !bridgesConcaveVoid; ++i)
                {
                    for (int j = i + 1; j < 4; ++j)
                    {
                        if (nodes[tv[i]].topoDim <= 2 && nodes[tv[j]].topoDim <= 2)
                        {
                            if (!surfaceEdgeSet.count(edgeKey(tv[i], tv[j])))
                            {
                                const QVector3D eMid = (nodes[tv[i]].pos + nodes[tv[j]].pos) * 0.5f;
                                if (!insideClassifier.isStrictlyInside(eMid))
                                {
                                    const float edgeLen = (nodes[tv[i]].pos - nodes[tv[j]].pos).length();
                                    const float surfTol = std::max(edgeLen * 0.015f, 1.0e-3f);
                                    const bool liesOnPlanarBoundary =
                                        (insideClassifier.minDistanceToSurfaceSq(eMid, surfTol * 2.0f) <= surfTol * surfTol) &&
                                        insideClassifier.isStrictlyInside(eMid + (centroid - eMid) * 0.04f);
                                    if (!liesOnPlanarBoundary)
                                    {
                                        bridgesConcaveVoid = true;
                                        break;
                                    }
                                }
                            }
                        }
                    }
                }
                if (bridgesConcaveVoid)
                    continue;

                MeshTetElement tet;
                tet.id = nextTetId++;
                tet.nodes = {n0 + 1, n1 + 1, n2 + 1, n3 + 1, 0, 0, 0, 0, 0, 0};
                tet.solidId = 1;
                evaluateTetMetrics(p0, p1, p2, p3,
                                   tet.volumeMm3, tet.meanRatioQuality,
                                   tet.minDihedralDeg, tet.maxDihedralDeg, tet.scaledJacobian);
                outMesh.tets.push_back(tet);
            }
        }

        // 6. 填充 2D 表面单元（支持全三角形 Tri3 或 Blossom 贪心高质配对 Quad4 四边形占优重组）
        if (config.surfacePolicy == SurfaceMeshPolicy::QuadDominant)
        {
            struct PairCandidate
            {
                uint32_t tA, tB;
                uint32_t v0, v1, v2, v3;
                uint32_t faceId;
                double quality;
                double warpDeg;
            };
            struct EdgeSlot { uint32_t triIdx; int localOpp; };
            std::unordered_map<uint64_t, std::vector<EdgeSlot>> edgeMap2D;
            edgeMap2D.reserve(workTris.size() * 2);
            for (uint32_t ti = 0; ti < static_cast<uint32_t>(workTris.size()); ++ti)
            {
                const auto& t = workTris[ti];
                edgeMap2D[edgeKey(t[1], t[2])].push_back({ti, 0});
                edgeMap2D[edgeKey(t[2], t[0])].push_back({ti, 1});
                edgeMap2D[edgeKey(t[0], t[1])].push_back({ti, 2});
            }

            std::vector<PairCandidate> cands;
            for (const auto& kv : edgeMap2D)
            {
                if (kv.second.size() != 2 || featureEdgeMap.count(kv.first))
                    continue;
                const uint32_t tA = kv.second[0].triIdx;
                const uint32_t tB = kv.second[1].triIdx;
                if (workTris[tA][3] != workTris[tB][3])
                    continue;

                const int oppA = kv.second[0].localOpp;
                const uint32_t v0 = workTris[tA][oppA];
                const uint32_t v1 = workTris[tA][(oppA + 1) % 3];
                const uint32_t v3 = workTris[tA][(oppA + 2) % 3];
                const uint32_t v2 = workTris[tB][kv.second[1].localOpp];
                if (v0 == v2)
                    continue;

                double warpDeg = 0.0;
                const double qq = computeQuadQuality(nodes[v0].pos, nodes[v1].pos, nodes[v2].pos, nodes[v3].pos, &warpDeg);
                if (qq >= 0.42 && warpDeg <= 18.0)
                    cands.push_back({tA, tB, v0, v1, v2, v3, workTris[tA][3], qq, warpDeg});
            }

            std::sort(cands.begin(), cands.end(), [](const PairCandidate& a, const PairCandidate& b) {
                return a.quality > b.quality;
            });

            std::vector<uint8_t> paired(workTris.size(), 0);
            uint32_t nextQuadId = 1;
            for (const PairCandidate& pc : cands)
            {
                if (paired[pc.tA] || paired[pc.tB])
                    continue;
                paired[pc.tA] = paired[pc.tB] = 1;
                MeshQuadElement q;
                q.id = nextQuadId++;
                q.nodes = {pc.v0 + 1, pc.v1 + 1, pc.v2 + 1, pc.v3 + 1, 0, 0, 0, 0};
                q.geomFaceId = pc.faceId;
                q.aspectQuality = pc.quality;
                q.warpAngleDeg  = pc.warpDeg;
                outMesh.quads.push_back(q);
            }

            uint32_t nextTriId = 1;
            for (uint32_t ti = 0; ti < static_cast<uint32_t>(workTris.size()); ++ti)
            {
                if (paired[ti])
                    continue;
                const auto& t = workTris[ti];
                MeshTriElement mt;
                mt.id = nextTriId++;
                mt.nodes = {t[0] + 1, t[1] + 1, t[2] + 1, 0, 0, 0};
                mt.geomFaceId = t[3];
                mt.aspectQuality = computeTriQuality(nodes[t[0]].pos, nodes[t[1]].pos, nodes[t[2]].pos);
                outMesh.tris.push_back(mt);
            }
        }
        else
        {
            outMesh.tris.reserve(workTris.size());
            for (uint32_t ti = 0; ti < static_cast<uint32_t>(workTris.size()); ++ti)
            {
                const auto& t = workTris[ti];
                MeshTriElement mt;
                mt.id = ti + 1;
                mt.nodes = {t[0] + 1, t[1] + 1, t[2] + 1, 0, 0, 0};
                mt.geomFaceId = t[3];
                mt.aspectQuality = computeTriQuality(nodes[t[0]].pos, nodes[t[1]].pos, nodes[t[2]].pos);
                outMesh.tris.push_back(mt);
            }
        }

        outMesh.nodes = std::move(nodes);

        if (cancelFlag && cancelFlag->load(std::memory_order_relaxed))
        {
            outError = QStringLiteral("网格剖分已由用户中止");
            return false;
        }

        // 7. 三维内部顶点质量门控松弛优化（消除低均值比四面体）
        if (!outMesh.tets.empty())
            autoFixPoorElements(outMesh, 0.35);

        // 8. 二阶曲边升阶 (Tet4 -> Tet10 / Tri3 -> Tri6 / Quad4 -> Quad8) + 真实几何曲面投影 + 正雅可比自动解缠！
        if (config.elementOrder == MeshElementOrder::QuadraticSecondOrder)
        {
            if (cancelFlag && cancelFlag->load(std::memory_order_relaxed))
            {
                outError = QStringLiteral("网格剖分已由用户中止");
                return false;
            }
            struct MidEdgeInfo
            {
                uint32_t midNodeId = 0; // 1-based
                QVector3D linearPos;
                QVector3D projectedPos;
                bool isCurvedProjected = false;
            };
            std::unordered_map<uint64_t, MidEdgeInfo> midTable;
            midTable.reserve(outMesh.tets.size() * 2 + outMesh.tris.size() * 2);

            // 记录每条表面无向边所属的 geomFaceId（供非特征内边曲面投影）
            std::unordered_map<uint64_t, uint32_t> surfEdgeFace;
            for (const auto& t : outMesh.tris)
            {
                surfEdgeFace.emplace(edgeKey(t.nodes[0] - 1, t.nodes[1] - 1), t.geomFaceId);
                surfEdgeFace.emplace(edgeKey(t.nodes[1] - 1, t.nodes[2] - 1), t.geomFaceId);
                surfEdgeFace.emplace(edgeKey(t.nodes[2] - 1, t.nodes[0] - 1), t.geomFaceId);
            }
            for (const auto& q : outMesh.quads)
            {
                surfEdgeFace.emplace(edgeKey(q.nodes[0] - 1, q.nodes[1] - 1), q.geomFaceId);
                surfEdgeFace.emplace(edgeKey(q.nodes[1] - 1, q.nodes[2] - 1), q.geomFaceId);
                surfEdgeFace.emplace(edgeKey(q.nodes[2] - 1, q.nodes[3] - 1), q.geomFaceId);
                surfEdgeFace.emplace(edgeKey(q.nodes[3] - 1, q.nodes[0] - 1), q.geomFaceId);
            }

            auto getOrCreateMidNode = [&](uint32_t nA1, uint32_t nB1) -> uint32_t {
                const uint64_t key = edgeKey(nA1 - 1, nB1 - 1);
                auto it = midTable.find(key);
                if (it != midTable.end())
                    return it->second.midNodeId;

                const QVector3D linMid = (outMesh.nodes[nA1 - 1].pos + outMesh.nodes[nB1 - 1].pos) * 0.5f;
                QVector3D prjMid = linMid;
                uint8_t dim = 3;
                uint32_t sub = 1;
                bool curved = false;

                auto itFeat = featureEdgeMap.find(key);
                if (itFeat != featureEdgeMap.end())
                {
                    prjMid = projectPointToOcctEdge(linMid, eMap, itFeat->second);
                    dim = 1;
                    sub = itFeat->second;
                    curved = (prjMid - linMid).lengthSquared() > 1.0e-8f;
                }
                else
                {
                    auto itFace = surfEdgeFace.find(key);
                    if (itFace != surfEdgeFace.end())
                    {
                        prjMid = projectPointToOcctFace(linMid, fMap, itFace->second);
                        dim = 2;
                        sub = itFace->second;
                        curved = (prjMid - linMid).lengthSquared() > 1.0e-8f;
                    }
                }

                MeshNode mn;
                mn.id        = static_cast<uint32_t>(outMesh.nodes.size() + 1);
                mn.pos       = prjMid;
                mn.topoDim   = dim;
                mn.topoSubId = sub;
                outMesh.nodes.push_back(mn);

                midTable.emplace(key, MidEdgeInfo{mn.id, linMid, prjMid, curved});
                return mn.id;
            };

            for (auto& b : outMesh.bars)
                b.nodes[2] = getOrCreateMidNode(b.nodes[0], b.nodes[1]);

            for (auto& t : outMesh.tris)
            {
                t.nodes[3] = getOrCreateMidNode(t.nodes[0], t.nodes[1]);
                t.nodes[4] = getOrCreateMidNode(t.nodes[1], t.nodes[2]);
                t.nodes[5] = getOrCreateMidNode(t.nodes[2], t.nodes[0]);
            }

            for (auto& q : outMesh.quads)
            {
                q.nodes[4] = getOrCreateMidNode(q.nodes[0], q.nodes[1]);
                q.nodes[5] = getOrCreateMidNode(q.nodes[1], q.nodes[2]);
                q.nodes[6] = getOrCreateMidNode(q.nodes[2], q.nodes[3]);
                q.nodes[7] = getOrCreateMidNode(q.nodes[3], q.nodes[0]);
            }

            std::size_t tetProjCounter = 0;
            for (auto& tet : outMesh.tets)
            {
                if ((++tetProjCounter & 127u) == 0u && cancelFlag && cancelFlag->load(std::memory_order_relaxed))
                {
                    outError = QStringLiteral("网格剖分已由用户中止");
                    return false;
                }
                tet.nodes[4] = getOrCreateMidNode(tet.nodes[0], tet.nodes[1]); // 0-1
                tet.nodes[5] = getOrCreateMidNode(tet.nodes[1], tet.nodes[2]); // 1-2
                tet.nodes[6] = getOrCreateMidNode(tet.nodes[2], tet.nodes[0]); // 2-0
                tet.nodes[7] = getOrCreateMidNode(tet.nodes[0], tet.nodes[3]); // 0-3
                tet.nodes[8] = getOrCreateMidNode(tet.nodes[1], tet.nodes[3]); // 1-3
                tet.nodes[9] = getOrCreateMidNode(tet.nodes[2], tet.nodes[3]); // 2-3
            }

            // 高阶曲边 Tet10 正雅可比自动解缠（High-Order Jacobian Positivity Untangling）：
            // 若凹圆角/小孔曲面投影使某单元局部雅可比 <= 0.03，按 0.7 -> 0.4 -> 0.15 -> 0.0 分级弹性回退该单元曲边中点，确保 100% 正定！
            for (int relaxPass = 0; relaxPass < 4; ++relaxPass)
            {
                const float alpha = (relaxPass == 0) ? 0.65f : ((relaxPass == 1) ? 0.35f : ((relaxPass == 2) ? 0.12f : 0.0f));
                int untangledTets = 0;
                for (auto& tet : outMesh.tets)
                {
                    std::array<QVector3D, 10> coords;
                    for (int k = 0; k < 10; ++k)
                        coords[k] = outMesh.nodes[tet.nodes[k] - 1].pos;

                    const double sj = evaluateTet10MinScaledJacobian(coords);
                    tet.scaledJacobian = sj;
                    if (sj <= 0.03)
                    {
                        static constexpr int kEdgePairs[6][2] = {{0,1},{1,2},{2,0},{0,3},{1,3},{2,3}};
                        for (int e = 0; e < 6; ++e)
                        {
                            const uint64_t ek = edgeKey(tet.nodes[kEdgePairs[e][0]] - 1, tet.nodes[kEdgePairs[e][1]] - 1);
                            auto itM = midTable.find(ek);
                            if (itM != midTable.end() && itM->second.isCurvedProjected)
                            {
                                outMesh.nodes[tet.nodes[4 + e] - 1].pos =
                                    itM->second.linearPos * (1.0f - alpha) + itM->second.projectedPos * alpha;
                            }
                        }
                        for (int k = 0; k < 10; ++k)
                            coords[k] = outMesh.nodes[tet.nodes[k] - 1].pos;
                        tet.scaledJacobian = evaluateTet10MinScaledJacobian(coords);
                        ++untangledTets;
                    }
                }
                if (untangledTets == 0)
                    break;
            }
        }

        // 9. RCM 带宽压缩重编号与完整质量报告统计
        if (config.optimizeRcmNumbering)
            applyRcmRenumbering(outMesh);

        recomputeQualityReport(outMesh);
        outMesh.report.elapsedMs = static_cast<double>(timer.nsecsElapsed()) * 1.0e-6;
        return true;
    }

    bool MxMeshEngine::generateAssemblyMeshesParallel(const MxGeo::MxAssemblyDocument& doc,
                                                      const MeshSizingConfig& config,
                                                      std::unordered_map<uint32_t, PartMeshData>& outProtoMeshes,
                                                      QString& outError,
                                                      const std::atomic<bool>* cancelFlag)
    {
        outProtoMeshes.clear();

        // 筛选当前在装配中实际被可见实例引用的唯一享元原型列表
        std::unordered_set<uint32_t> activeProtoIds;
        for (const auto& n : doc.nodes())
        {
            if (!n.isSubAssembly && n.protoId > 0 && doc.isNodeEffectivelyVisible(n.nodeId))
                activeProtoIds.insert(n.protoId);
        }

        std::vector<const MxGeo::PartPrototype*> targetProtos;
        for (const auto& p : doc.prototypes())
        {
            if (activeProtoIds.count(p.protoId))
                targetProtos.push_back(&p);
        }

        if (targetProtos.empty())
        {
            outError = QStringLiteral("装配体中没有可见零件实例可供剖分。");
            return false;
        }

        struct TaskResult
        {
            uint32_t protoId = 0;
            bool ok = false;
            PartMeshData mesh;
            QString err;
        };

        std::vector<std::future<TaskResult>> futures;
        futures.reserve(targetProtos.size());

        for (const MxGeo::PartPrototype* protoPtr : targetProtos)
        {
            futures.push_back(std::async(std::launch::async, [protoPtr, config, cancelFlag]() -> TaskResult {
                TaskResult res;
                res.protoId = protoPtr->protoId;
                MeshSizingConfig localCfg = config;
                if (localCfg.autoScalePerPrototype)
                    recommendPartSizing(*protoPtr, localCfg.globalMaxSizeMm, localCfg.globalMinSizeMm);
                res.ok = generatePrototypeMesh(*protoPtr, localCfg, res.mesh, res.err, cancelFlag);
                return res;
            }));
        }

        for (auto& fut : futures)
        {
            TaskResult r = fut.get();
            if (!r.ok)
            {
                outError = QStringLiteral("原型 #%1 并行剖分失败：%2").arg(r.protoId).arg(r.err);
                return false;
            }
            outProtoMeshes.emplace(r.protoId, std::move(r.mesh));
        }
        return true;
    }

    int MxMeshEngine::autoFixPoorElements(PartMeshData& mesh, double qualityThreshold)
    {
        if (mesh.tets.empty() || mesh.nodes.empty())
            return 0;

        // 建立内部自由节点 (topoDim == 3) -> 关联四面体列表
        std::vector<std::vector<uint32_t>> nodeTets(mesh.nodes.size());
        for (uint32_t ti = 0; ti < static_cast<uint32_t>(mesh.tets.size()); ++ti)
        {
            for (int k = 0; k < 4; ++k)
            {
                const uint32_t nid = mesh.tets[ti].nodes[k];
                if (nid >= 1 && nid <= mesh.nodes.size())
                    nodeTets[nid - 1].push_back(ti);
            }
        }

        int improvedCount = 0;
        for (int pass = 0; pass < 4; ++pass)
        {
            int passMoves = 0;
            for (std::size_t ni = 0; ni < mesh.nodes.size(); ++ni)
            {
                if (mesh.nodes[ni].topoDim != 3 || nodeTets[ni].empty())
                    continue;

                double curMinQ = 1.0;
                QVector3D weightedTarget(0.0f, 0.0f, 0.0f);
                float totalW = 0.0f;

                for (uint32_t ti : nodeTets[ni])
                {
                    const auto& tet = mesh.tets[ti];
                    curMinQ = std::min(curMinQ, tet.meanRatioQuality);
                    QVector3D oppAvg(0.0f, 0.0f, 0.0f);
                    int cnt = 0;
                    for (int k = 0; k < 4; ++k)
                    {
                        if (tet.nodes[k] - 1 != ni)
                        {
                            oppAvg += mesh.nodes[tet.nodes[k] - 1].pos;
                            ++cnt;
                        }
                    }
                    if (cnt == 3)
                    {
                        // 对质量较差的邻接单元赋予更高质心拉动权重
                        const float w = float(1.0 / std::max(tet.meanRatioQuality, 0.05));
                        weightedTarget += (oppAvg / 3.0f) * w;
                        totalW += w;
                    }
                }

                if (curMinQ >= std::max(qualityThreshold, 0.62) || totalW <= 0.0f)
                    continue;

                const QVector3D oldPos = mesh.nodes[ni].pos;
                const QVector3D idealPos = weightedTarget / totalW;

                // 回溯步长线搜索：仅接受严格提升局部最差单元均值比且保持全部正体积的移动
                for (float step : {0.55f, 0.30f, 0.15f})
                {
                    const QVector3D candPos = oldPos * (1.0f - step) + idealPos * step;
                    mesh.nodes[ni].pos = candPos;

                    double newMinQ = 1.0;
                    bool valid = true;
                    for (uint32_t ti : nodeTets[ni])
                    {
                        const auto& tet = mesh.tets[ti];
                        double vol = 0, mr = 0, minD = 0, maxD = 0, sj = 0;
                        evaluateTetMetrics(mesh.nodes[tet.nodes[0] - 1].pos,
                                           mesh.nodes[tet.nodes[1] - 1].pos,
                                           mesh.nodes[tet.nodes[2] - 1].pos,
                                           mesh.nodes[tet.nodes[3] - 1].pos,
                                           vol, mr, minD, maxD, sj);
                        if (vol <= 1.0e-12)
                        {
                            valid = false;
                            break;
                        }
                        newMinQ = std::min(newMinQ, mr);
                    }

                    if (valid && newMinQ > curMinQ + 1.0e-3)
                    {
                        // 采纳新坐标并同步更新关联四面体指标
                        for (uint32_t ti : nodeTets[ni])
                        {
                            auto& tet = mesh.tets[ti];
                            evaluateTetMetrics(mesh.nodes[tet.nodes[0] - 1].pos,
                                               mesh.nodes[tet.nodes[1] - 1].pos,
                                               mesh.nodes[tet.nodes[2] - 1].pos,
                                               mesh.nodes[tet.nodes[3] - 1].pos,
                                               tet.volumeMm3, tet.meanRatioQuality,
                                               tet.minDihedralDeg, tet.maxDihedralDeg, tet.scaledJacobian);
                        }
                        ++passMoves;
                        ++improvedCount;
                        break;
                    }
                    else
                    {
                        mesh.nodes[ni].pos = oldPos;
                    }
                }
            }
            if (passMoves == 0)
                break;
        }

        recomputeQualityReport(mesh);
        return improvedCount;
    }

    bool MxMeshEngine::createRbeSpiderOnFace(PartMeshData& mesh,
                                             const MxGeo::PartPrototype& proto,
                                             uint32_t geomFaceId,
                                             bool isRbe3,
                                             const QString& spiderName,
                                             QString& outError)
    {
        if (mesh.isEmpty())
        {
            outError = QStringLiteral("请先对目标零件生成有限元网格，再创建多体柔性体 RBE 蜘蛛网连接。");
            return false;
        }
        if (geomFaceId == 0 || geomFaceId >= proto.faceMeta.size())
        {
            outError = QStringLiteral("指定的几何曲面编号 #%1 无效。").arg(geomFaceId);
            return false;
        }

        // 搜集该 B-Rep 面上所有有限元单元关联节点（含面内部节点及落在该面边界边/角点上的共享节点！）
        std::vector<uint32_t> slaves;
        const int triCnt  = (mesh.order == MeshElementOrder::QuadraticSecondOrder) ? 6 : 3;
        const int quadCnt = (mesh.order == MeshElementOrder::QuadraticSecondOrder) ? 8 : 4;

        for (const auto& t : mesh.tris)
        {
            if (t.geomFaceId == geomFaceId)
            {
                for (int k = 0; k < triCnt; ++k)
                    if (t.nodes[k] > 0) slaves.push_back(t.nodes[k]);
            }
        }
        for (const auto& q : mesh.quads)
        {
            if (q.geomFaceId == geomFaceId)
            {
                for (int k = 0; k < quadCnt; ++k)
                    if (q.nodes[k] > 0) slaves.push_back(q.nodes[k]);
            }
        }

        std::sort(slaves.begin(), slaves.end());
        slaves.erase(std::unique(slaves.begin(), slaves.end()), slaves.end());

        if (slaves.empty())
        {
            outError = QStringLiteral("曲面 #%1 上未找到关联的有限元表面节点。").arg(geomFaceId);
            return false;
        }

        // 主控节点坐标：若为圆柱/圆锥/圆环/球面，直接采用解析推理孔轴中心，否则取从属节点几何形心
        QVector3D masterPos = proto.faceMeta[geomFaceId].origin;
        if (proto.faceMeta[geomFaceId].kind == MxGeo::AnalyticFeatureMeta::FeatureKind::Other)
        {
            masterPos = QVector3D(0, 0, 0);
            for (uint32_t sn : slaves)
                masterPos += mesh.nodes[sn - 1].pos;
            masterPos /= float(slaves.size());
        }

        MeshNode masterNode;
        masterNode.id        = static_cast<uint32_t>(mesh.nodes.size() + 1);
        masterNode.pos       = masterPos;
        masterNode.topoDim   = 4;
        masterNode.topoSubId = geomFaceId;
        mesh.nodes.push_back(masterNode);

        RbeSpiderCoupling spider;
        spider.id                = static_cast<uint32_t>(mesh.rbeSpiders.size() + 1);
        spider.isRbe3            = isRbe3;
        spider.name              = spiderName.isEmpty()
            ? QStringLiteral("%1_孔面#%2").arg(isRbe3 ? QStringLiteral("RBE3柔性耦合") : QStringLiteral("RBE2刚性耦合")).arg(geomFaceId)
            : spiderName;
        spider.masterNodeId      = masterNode.id;
        spider.coupledGeomFaceId = geomFaceId;
        spider.slaveNodeIds      = std::move(slaves);
        mesh.rbeSpiders.push_back(std::move(spider));

        recomputeQualityReport(mesh);
        return true;
    }

    void MxMeshEngine::recomputeQualityReport(PartMeshData& mesh)
    {
        MeshQualityReport rep = mesh.report; // 保留 RCM 前后带宽与 elapsedMs
        rep.nodeCount = static_cast<uint32_t>(mesh.nodes.size());
        rep.barCount  = static_cast<uint32_t>(mesh.bars.size());
        rep.triCount  = static_cast<uint32_t>(mesh.tris.size());
        rep.quadCount = static_cast<uint32_t>(mesh.quads.size());
        rep.tetCount  = static_cast<uint32_t>(mesh.tets.size());
        rep.rbeCount  = static_cast<uint32_t>(mesh.rbeSpiders.size());

        // 1. 表面网格流形水密性审计：统计每条无向边被多少个表面单元引用（2 = 封闭水密，1 = 自由裂缝边，>2 = 非流形 T 边）
        std::unordered_map<uint64_t, uint32_t> surfEdgeDegree;
        surfEdgeDegree.reserve((mesh.tris.size() + mesh.quads.size()) * 2);
        for (const auto& t : mesh.tris)
        {
            ++surfEdgeDegree[edgeKey(t.nodes[0], t.nodes[1])];
            ++surfEdgeDegree[edgeKey(t.nodes[1], t.nodes[2])];
            ++surfEdgeDegree[edgeKey(t.nodes[2], t.nodes[0])];
        }
        for (const auto& q : mesh.quads)
        {
            ++surfEdgeDegree[edgeKey(q.nodes[0], q.nodes[1])];
            ++surfEdgeDegree[edgeKey(q.nodes[1], q.nodes[2])];
            ++surfEdgeDegree[edgeKey(q.nodes[2], q.nodes[3])];
            ++surfEdgeDegree[edgeKey(q.nodes[3], q.nodes[0])];
        }

        rep.freeBoundaryEdgeCount = 0;
        rep.nonManifoldEdgeCount  = 0;
        for (const auto& kv : surfEdgeDegree)
        {
            if (kv.second == 1)      ++rep.freeBoundaryEdgeCount;
            else if (kv.second > 2)  ++rep.nonManifoldEdgeCount;
        }

        // 2. 表面单元质量统计
        double surfSum = 0.0;
        double surfMin = 1.0;
        const std::size_t surfTotal = mesh.tris.size() + mesh.quads.size();
        for (const auto& t : mesh.tris)
        {
            surfSum += t.aspectQuality;
            surfMin = std::min(surfMin, t.aspectQuality);
        }
        for (const auto& q : mesh.quads)
        {
            surfSum += q.aspectQuality;
            surfMin = std::min(surfMin, q.aspectQuality);
        }
        rep.minSurfaceQuality = (surfTotal > 0) ? surfMin : 1.0;
        rep.avgSurfaceQuality = (surfTotal > 0) ? (surfSum / double(surfTotal)) : 1.0;

        // 3. 三维四面体单元质量、体积与雅可比正定性统计
        rep.invertedElementCount = 0;
        rep.poorElementCount     = 0;
        rep.totalTetVolumeMm3    = 0.0;

        if (!mesh.tets.empty())
        {
            double sumMr = 0.0;
            double minMr = 1.0;
            double minDih = 180.0;
            double maxDih = 0.0;
            double minSj = 1.0;

            for (auto& tet : mesh.tets)
            {
                const double prevSj = tet.scaledJacobian;
                evaluateTetMetrics(mesh.nodes[tet.nodes[0] - 1].pos,
                                   mesh.nodes[tet.nodes[1] - 1].pos,
                                   mesh.nodes[tet.nodes[2] - 1].pos,
                                   mesh.nodes[tet.nodes[3] - 1].pos,
                                   tet.volumeMm3, tet.meanRatioQuality,
                                   tet.minDihedralDeg, tet.maxDihedralDeg, tet.scaledJacobian);
                if (mesh.order == MeshElementOrder::QuadraticSecondOrder && tet.nodes[4] > 0)
                    tet.scaledJacobian = std::min(tet.scaledJacobian, prevSj);

                rep.totalTetVolumeMm3 += std::max(0.0, tet.volumeMm3);
                sumMr  += tet.meanRatioQuality;
                minMr   = std::min(minMr, tet.meanRatioQuality);
                minDih  = std::min(minDih, tet.minDihedralDeg);
                maxDih  = std::max(maxDih, tet.maxDihedralDeg);
                minSj   = std::min(minSj, tet.scaledJacobian);

                if (tet.volumeMm3 <= 0.0 || tet.scaledJacobian <= 0.0)
                    ++rep.invertedElementCount;
                if (tet.meanRatioQuality < 0.20)
                    ++rep.poorElementCount;
            }

            rep.minTetMeanRatio     = minMr;
            rep.avgTetMeanRatio     = sumMr / double(mesh.tets.size());
            rep.minDihedralAngleDeg = minDih;
            rep.maxDihedralAngleDeg = maxDih;
            rep.minScaledJacobian   = minSj;
        }
        else
        {
            rep.minTetMeanRatio     = rep.minSurfaceQuality;
            rep.avgTetMeanRatio     = rep.avgSurfaceQuality;
            rep.minDihedralAngleDeg = 60.0;
            rep.maxDihedralAngleDeg = 60.0;
            rep.minScaledJacobian   = 1.0;
        }

        mesh.report = rep;
    }

    bool MxMeshEngine::exportPartMeshToInp(const PartMeshData& mesh,
                                           const QMatrix4x4& worldTransform,
                                           const QString& partName,
                                           const QString& filePath,
                                           QString& outError)
    {
        if (mesh.isEmpty())
        {
            outError = QStringLiteral("网格数据为空，无法导出 .inp 有限元文件。");
            return false;
        }

        QFile f(filePath);
        if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
        {
            outError = QStringLiteral("无法打开目标文件写入：%1").arg(filePath);
            return false;
        }

        QTextStream ts(&f);
        ts.setCodec("UTF-8");
        ts.setRealNumberNotation(QTextStream::ScientificNotation);
        ts.setRealNumberPrecision(7);

        ts << "*HEADING\n";
        ts << "** MxSim.Studio Next Self-Developed MxMeshKernel FEA / Flexible-Body Export: " << partName << "\n";
        ts << "*NODE, NSET=NALL\n";
        for (const MeshNode& nd : mesh.nodes)
        {
            const QVector3D wp = worldTransform.map(nd.pos);
            ts << nd.id << ", " << double(wp.x()) << ", " << double(wp.y()) << ", " << double(wp.z()) << "\n";
        }

        uint32_t elemIdSeq = 1;
        if (!mesh.tets.empty())
        {
            if (mesh.order == MeshElementOrder::QuadraticSecondOrder)
            {
                ts << "*ELEMENT, TYPE=C3D10, ELSET=E_SOLID\n";
                for (const auto& t : mesh.tets)
                {
                    ts << elemIdSeq++ << ", "
                       << t.nodes[0] << ", " << t.nodes[1] << ", " << t.nodes[2] << ", " << t.nodes[3] << ", "
                       << t.nodes[4] << ", " << t.nodes[5] << ", " << t.nodes[6] << ", "
                       << t.nodes[7] << ", " << t.nodes[8] << ", " << t.nodes[9] << "\n";
                }
            }
            else
            {
                ts << "*ELEMENT, TYPE=C3D4, ELSET=E_SOLID\n";
                for (const auto& t : mesh.tets)
                {
                    ts << elemIdSeq++ << ", "
                       << t.nodes[0] << ", " << t.nodes[1] << ", " << t.nodes[2] << ", " << t.nodes[3] << "\n";
                }
            }
        }
        else
        {
            if (!mesh.tris.empty())
            {
                ts << "*ELEMENT, TYPE=" << (mesh.order == MeshElementOrder::QuadraticSecondOrder ? "S6" : "S3") << ", ELSET=E_SHELL_TRI\n";
                for (const auto& t : mesh.tris)
                {
                    if (mesh.order == MeshElementOrder::QuadraticSecondOrder)
                        ts << elemIdSeq++ << ", " << t.nodes[0] << ", " << t.nodes[1] << ", " << t.nodes[2] << ", "
                           << t.nodes[3] << ", " << t.nodes[4] << ", " << t.nodes[5] << "\n";
                    else
                        ts << elemIdSeq++ << ", " << t.nodes[0] << ", " << t.nodes[1] << ", " << t.nodes[2] << "\n";
                }
            }
            if (!mesh.quads.empty())
            {
                ts << "*ELEMENT, TYPE=" << (mesh.order == MeshElementOrder::QuadraticSecondOrder ? "S8" : "S4") << ", ELSET=E_SHELL_QUAD\n";
                for (const auto& q : mesh.quads)
                {
                    if (mesh.order == MeshElementOrder::QuadraticSecondOrder)
                        ts << elemIdSeq++ << ", " << q.nodes[0] << ", " << q.nodes[1] << ", " << q.nodes[2] << ", " << q.nodes[3] << ", "
                           << q.nodes[4] << ", " << q.nodes[5] << ", " << q.nodes[6] << ", " << q.nodes[7] << "\n";
                    else
                        ts << elemIdSeq++ << ", " << q.nodes[0] << ", " << q.nodes[1] << ", " << q.nodes[2] << ", " << q.nodes[3] << "\n";
                }
            }
        }

        // 导出多体柔性体接口 RBE2 / RBE3 蜘蛛网耦合节点集与约束卡片
        for (const RbeSpiderCoupling& rbe : mesh.rbeSpiders)
        {
            const QString nsetName = QStringLiteral("NSET_RBE_%1").arg(rbe.id);
            ts << "*NSET, NSET=" << nsetName << "\n";
            for (std::size_t i = 0; i < rbe.slaveNodeIds.size(); ++i)
            {
                ts << rbe.slaveNodeIds[i];
                if ((i + 1) % 10 == 0 || i + 1 == rbe.slaveNodeIds.size())
                    ts << "\n";
                else
                    ts << ", ";
            }
            if (!rbe.isRbe3)
            {
                ts << "*RIGID BODY, NSET=" << nsetName << ", REF NODE=" << rbe.masterNodeId << "\n";
            }
            else
            {
                ts << "*COUPLING, CONSTRAINT NAME=RBE3_" << rbe.id << ", REF NODE=" << rbe.masterNodeId << ", SURFACE=" << nsetName << "\n";
                ts << "*DISTRIBUTING\n1, 6\n";
            }
        }

        return true;
    }

    void MxMeshEngine::recommendPartSizing(const MxGeo::PartPrototype& proto,
                                           double& outMaxSizeMm,
                                           double& outMinSizeMm)
    {
        const double diag = proto.localBounds.isValid()
            ? std::max(5.0, static_cast<double>(proto.localBounds.diagonal()))
            : 65.0;
        const double rawMax = std::clamp(diag * 0.095, 1.6, 34.0);
        const double rawMin = std::clamp(rawMax * 0.46, 1.10, rawMax);
        outMaxSizeMm = std::round(rawMax * 100.0) / 100.0;
        outMinSizeMm = std::round(rawMin * 100.0) / 100.0;
    }

    QColor MxMeshEngine::normalizeCaeMeshPartColor(const QColor& rawPartColor)
    {
        qreal h = 0.0, s = 0.0, l = 0.5, a = 1.0;
        rawPartColor.getHslF(&h, &s, &l, &a);
        if (h < 0.0 || s < 0.04)
        {
            h = 0.59;
            s = 0.18;
            l = std::clamp(l * 0.48 + 0.38, 0.60, 0.76);
        }
        else
        {
            s = std::clamp(s * 0.80 + 0.08, 0.20, 0.54);
            l = std::clamp(l * 0.48 + 0.36, 0.58, 0.76);
        }
        return QColor::fromHslF(h, s, l, a);
    }

    QColor MxMeshEngine::qualityToColormap(double quality01)
    {
        const double q = std::clamp(quality01, 0.0, 1.0);
        // 工业 CAE 网格质量标准渐变：0.0 深红 -> 0.28 琥珀橙 -> 0.52 柠檬黄 -> 0.80+ 翠绿
        if (q < 0.28)
        {
            const double t = q / 0.28;
            return QColor(int(220 + 25 * t), int(38 + 102 * t), int(38 - 20 * t));
        }
        if (q < 0.55)
        {
            const double t = (q - 0.28) / 0.27;
            return QColor(int(245 - 15 * t), int(140 + 70 * t), int(18 + 20 * t));
        }
        const double t = (q - 0.55) / 0.45;
        return QColor(int(230 - 196 * t), int(210 - 13 * t), int(38 + 68 * t));
    }

    void MxMeshEngine::buildViewportMeshPrimitives(const PartMeshData& mesh,
                                                   const QMatrix4x4& worldTransform,
                                                   const QColor& basePartColor,
                                                   bool qualityColorMode,
                                                   bool sectionEnabled,
                                                   const QVector3D& sectionNormal,
                                                   float sectionOffset,
                                                   std::vector<MxGeo::RenderSolidVertex>& outSolidTris,
                                                   std::vector<MxGeo::RenderEdgeVertex>& outWireLines,
                                                   float elementShrinkFactor,
                                                   std::vector<uint32_t>* outTriGeomFaceIds)
    {
        if (mesh.isEmpty())
            return;

        const std::size_t N = mesh.nodes.size();
        std::vector<QVector3D> worldPts(N);
        for (std::size_t i = 0; i < N; ++i)
            worldPts[i] = worldTransform.map(mesh.nodes[i].pos);

        const float shrink = std::clamp(elementShrinkFactor, 0.55f, 1.0f);
        const bool isShrunk = (shrink < 0.999f);
        const QVector3D secN = sectionNormal.normalized();
        const QColor caePartCol = qualityColorMode ? basePartColor : normalizeCaeMeshPartColor(basePartColor);
        const QColor caeInnerCutCol = qualityColorMode
            ? basePartColor
            : QColor(
                static_cast<int>(std::lround(caePartCol.red()   * 0.42 + 224.0 * 0.58)),
                static_cast<int>(std::lround(caePartCol.green() * 0.42 + 195.0 * 0.58)),
                static_cast<int>(std::lround(caePartCol.blue()  * 0.42 + 146.0 * 0.58)));

        // 收集所有 B-Rep 1D 拓扑特征边（含二阶边分段），用于着色器第 2 级高对比特征轮廓线凸显
        std::unordered_set<uint64_t> featureEdgeSet;
        featureEdgeSet.reserve(mesh.bars.size() * 3 + 64);
        for (const auto& b : mesh.bars)
        {
            if (b.nodes[0] > 0 && b.nodes[1] > 0)
                featureEdgeSet.insert(edgeKey(b.nodes[0], b.nodes[1]));
            if (b.nodes[2] > 0)
            {
                featureEdgeSet.insert(edgeKey(b.nodes[0], b.nodes[2]));
                featureEdgeSet.insert(edgeKey(b.nodes[2], b.nodes[1]));
            }
        }

        // 发射带重心坐标 (b0,b1) 与三级边类型掩码 (0=隐藏子剖分对角线, 1=平滑内部单元边, 2=几何特征/折痕棱边, 3=开放壳自由边) 的三角面
        // 约定：sEdge12 对应 V0 对边 (V1-V2, b0=0)，sEdge20 对应 V1 对边 (V2-V0, b1=0)，sEdge01 对应 V2 对边 (V0-V1, b2=0)
        auto emitFemTri = [&](const QVector3D& p0, const QVector3D& n0, uint32_t c0,
                              const QVector3D& p1, const QVector3D& n1, uint32_t c1,
                              const QVector3D& p2, const QVector3D& n2, uint32_t c2,
                              uint32_t sEdge12, uint32_t sEdge20, uint32_t sEdge01,
                              uint32_t geomFaceId) {
            const uint32_t mask = (sEdge12 & 3u) + ((sEdge20 & 3u) << 2) + ((sEdge01 & 3u) << 4);
            const float mBase = static_cast<float>(mask) * 4.0f;
            outSolidTris.push_back({p0.x(), p0.y(), p0.z(), n0.x(), n0.y(), n0.z(), c0, mBase + 1.0f, 0.0f});
            outSolidTris.push_back({p1.x(), p1.y(), p1.z(), n1.x(), n1.y(), n1.z(), c1, mBase + 0.0f, 1.0f});
            outSolidTris.push_back({p2.x(), p2.y(), p2.z(), n2.x(), n2.y(), n2.z(), c2, mBase + 0.0f, 0.0f});
            if (outTriGeomFaceIds)
                outTriGeomFaceIds->push_back(geomFaceId);
        };

        // 若当前含三维四面体网格且处于实时剖切模式 -> 生成 Crinkle Slice 锯齿整单元剖断面（内外表面自动区分着色与法向！）
        if (sectionEnabled && !mesh.tets.empty())
        {
            std::unordered_map<TriFaceKey, uint32_t, TriFaceKeyHash> origSkinFaces;
            origSkinFaces.reserve(mesh.tris.size() + mesh.quads.size() * 2 + 16);
            for (const auto& t : mesh.tris)
                origSkinFaces.emplace(makeSortedFaceKey(int(t.nodes[0]), int(t.nodes[1]), int(t.nodes[2])), t.geomFaceId);
            for (const auto& q : mesh.quads)
            {
                origSkinFaces.emplace(makeSortedFaceKey(int(q.nodes[0]), int(q.nodes[1]), int(q.nodes[2])), q.geomFaceId);
                origSkinFaces.emplace(makeSortedFaceKey(int(q.nodes[0]), int(q.nodes[2]), int(q.nodes[3])), q.geomFaceId);
            }

            const std::size_t numTets = mesh.tets.size();
            std::vector<uint8_t> tetKept(numTets, 0);
            for (std::size_t ti = 0; ti < numTets; ++ti)
            {
                const auto& t = mesh.tets[ti];
                const QVector3D c = (worldPts[t.nodes[0] - 1] + worldPts[t.nodes[1] - 1]
                                   + worldPts[t.nodes[2] - 1] + worldPts[t.nodes[3] - 1]) * 0.25f;
                if (QVector3D::dotProduct(c, secN) - sectionOffset <= 0.0f)
                    tetKept[ti] = 1;
            }

            struct ExposedFace
            {
                uint32_t a, b, c;
                double quality;
                uint8_t count;
            };
            std::unordered_map<TriFaceKey, ExposedFace, TriFaceKeyHash> faceCounter;
            faceCounter.reserve(numTets * 2);

            // 右手正体积四面体的 4 个严格朝外边界面
            static constexpr int kFaces[4][3] = {{0, 2, 1}, {0, 1, 3}, {1, 2, 3}, {2, 0, 3}};
            for (std::size_t ti = 0; ti < numTets; ++ti)
            {
                if (!tetKept[ti])
                    continue;
                const auto& tet = mesh.tets[ti];
                for (int f = 0; f < 4; ++f)
                {
                    const uint32_t u = tet.nodes[kFaces[f][0]];
                    const uint32_t v = tet.nodes[kFaces[f][1]];
                    const uint32_t w = tet.nodes[kFaces[f][2]];
                    const TriFaceKey fk = makeSortedFaceKey(int(u), int(v), int(w));
                    auto it = faceCounter.find(fk);
                    if (it == faceCounter.end())
                        faceCounter.emplace(fk, ExposedFace{u, v, w, tet.meanRatioQuality, 1});
                    else
                        ++it->second.count;
                }
            }

            struct CutTriItem
            {
                uint32_t a, b, c;
                uint32_t geomFaceId; // >0 为原始外皮面，0 为剖切新露出的内部三维四面体晶格面
                double quality;
                QVector3D faceN;
            };
            std::vector<CutTriItem> cutTris;
            cutTris.reserve(faceCounter.size() / 3 + 32);

            struct CutEdgeMeta
            {
                uint8_t count = 0;
                uint32_t firstFaceId = 0;
                bool hasSkin = false;
                bool hasCut  = false;
                bool isCrease = false;
                QVector3D firstN;
            };
            std::unordered_map<uint64_t, CutEdgeMeta> cutEdges;
            std::unordered_map<uint64_t, QVector3D> skinSmoothN;

            for (const auto& kv : faceCounter)
            {
                if (kv.second.count != 1)
                    continue;
                const ExposedFace& ef = kv.second;
                const QVector3D& pa = worldPts[ef.a - 1];
                const QVector3D& pb = worldPts[ef.b - 1];
                const QVector3D& pc = worldPts[ef.c - 1];
                QVector3D fn = QVector3D::crossProduct(pb - pa, pc - pa);
                if (fn.lengthSquared() <= 1.0e-12f)
                    continue;
                auto itSkin = origSkinFaces.find(kv.first);
                const uint32_t gfid = (itSkin != origSkinFaces.end()) ? itSkin->second : 0u;
                if (gfid > 0)
                {
                    skinSmoothN[(uint64_t(gfid) << 32) | ef.a] += fn;
                    skinSmoothN[(uint64_t(gfid) << 32) | ef.b] += fn;
                    skinSmoothN[(uint64_t(gfid) << 32) | ef.c] += fn;
                }
                const QVector3D unitN = fn.normalized();
                cutTris.push_back({ef.a, ef.b, ef.c, gfid, ef.quality, unitN});

                const uint32_t ePairs[3][2] = {{ef.a, ef.b}, {ef.b, ef.c}, {ef.c, ef.a}};
                for (const auto& ep : ePairs)
                {
                    auto& em = cutEdges[edgeKey(ep[0], ep[1])];
                    if (em.count == 0)
                    {
                        em.firstFaceId = gfid;
                        em.firstN = unitN;
                    }
                    else if ((gfid > 0 && em.firstFaceId != gfid) ||
                             (gfid > 0 && QVector3D::dotProduct(em.firstN, unitN) < 0.86f))
                    {
                        em.isCrease = true;
                    }
                    if (gfid > 0) em.hasSkin = true;
                    else          em.hasCut  = true;
                    if (em.count < 250) ++em.count;
                }
            }

            auto classifyCutEdge = [&](uint32_t u, uint32_t v) -> uint32_t {
                if (isShrunk)
                    return 2u;
                const uint64_t ek = edgeKey(u, v);
                if (featureEdgeSet.count(ek))
                    return 2u;
                auto it = cutEdges.find(ek);
                if (it == cutEdges.end())
                    return 1u;
                if (it->second.count == 1)
                    return 3u;
                // 外表皮与锯齿剖面交界脊线或几何面折痕 -> 突出显示为特征棱线
                if ((it->second.hasSkin && it->second.hasCut) || it->second.isCrease)
                    return 2u;
                return 1u;
            };

            outSolidTris.reserve(outSolidTris.size() + cutTris.size() * 3);
            for (const auto& ct : cutTris)
            {
                QVector3D pa = worldPts[ct.a - 1];
                QVector3D pb = worldPts[ct.b - 1];
                QVector3D pc = worldPts[ct.c - 1];
                if (isShrunk)
                {
                    const QVector3D cen = (pa + pb + pc) / 3.0f;
                    pa = cen + (pa - cen) * shrink;
                    pb = cen + (pb - cen) * shrink;
                    pc = cen + (pc - cen) * shrink;
                }

                const QColor fCol = qualityColorMode
                    ? qualityToColormap(ct.quality)
                    : (ct.geomFaceId > 0 ? caePartCol : caeInnerCutCol);
                const uint32_t abgr = packAbgr(fCol, 255);

                auto resolveCutNormal = [&](uint32_t nid) -> QVector3D {
                    if (ct.geomFaceId == 0 || isShrunk)
                        return ct.faceN; // 剖断面内部三维四面体采用清脆多面体平面法向，立体感极强
                    auto itN = skinSmoothN.find((uint64_t(ct.geomFaceId) << 32) | nid);
                    if (itN != skinSmoothN.end() && itN->second.lengthSquared() > 1.0e-12f)
                    {
                        const QVector3D sn = itN->second.normalized();
                        if (QVector3D::dotProduct(sn, ct.faceN) >= 0.80f)
                            return (sn * 0.86f + ct.faceN * 0.14f).normalized();
                    }
                    return ct.faceN;
                };

                emitFemTri(pa, resolveCutNormal(ct.a), abgr,
                           pb, resolveCutNormal(ct.b), abgr,
                           pc, resolveCutNormal(ct.c), abgr,
                           classifyCutEdge(ct.b, ct.c),
                           classifyCutEdge(ct.c, ct.a),
                           classifyCutEdge(ct.a, ct.b),
                           ct.geomFaceId);
            }
        }
        else
        {
            // 非剖切模式或壳网格：构建按 geomFaceId 分组的折痕保持平滑法向 + 四级拓扑边分类
            struct SurfEdgeInfo
            {
                uint8_t count = 0;
                uint32_t firstFaceId = 0;
                QVector3D firstN;
                bool isCrease = false;
            };
            std::unordered_map<uint64_t, SurfEdgeInfo> surfEdges;
            surfEdges.reserve(mesh.tris.size() * 2 + mesh.quads.size() * 2 + 32);

            std::unordered_map<uint64_t, QVector3D> faceGroupSmoothN;
            faceGroupSmoothN.reserve(N * 2 + 32);

            auto accumElemEdge = [&](uint32_t u, uint32_t v, uint32_t gfid, const QVector3D& unitN) {
                auto& ei = surfEdges[edgeKey(u, v)];
                if (ei.count == 0)
                {
                    ei.firstFaceId = gfid;
                    ei.firstN = unitN;
                }
                else if (ei.firstFaceId != gfid || QVector3D::dotProduct(ei.firstN, unitN) < 0.88f)
                {
                    ei.isCrease = true;
                }
                if (ei.count < 250) ++ei.count;
            };

            for (const auto& t : mesh.tris)
            {
                const QVector3D& p0 = worldPts[t.nodes[0] - 1];
                const QVector3D& p1 = worldPts[t.nodes[1] - 1];
                const QVector3D& p2 = worldPts[t.nodes[2] - 1];
                if (sectionEnabled && (QVector3D::dotProduct((p0 + p1 + p2) / 3.0f, secN) - sectionOffset > 0.0f))
                    continue;
                const QVector3D fn = QVector3D::crossProduct(p1 - p0, p2 - p0);
                if (fn.lengthSquared() <= 1.0e-12f)
                    continue;
                faceGroupSmoothN[(uint64_t(t.geomFaceId) << 32) | t.nodes[0]] += fn;
                faceGroupSmoothN[(uint64_t(t.geomFaceId) << 32) | t.nodes[1]] += fn;
                faceGroupSmoothN[(uint64_t(t.geomFaceId) << 32) | t.nodes[2]] += fn;
                if (mesh.order == MeshElementOrder::QuadraticSecondOrder && t.nodes[3] > 0)
                {
                    faceGroupSmoothN[(uint64_t(t.geomFaceId) << 32) | t.nodes[3]] += fn;
                    faceGroupSmoothN[(uint64_t(t.geomFaceId) << 32) | t.nodes[4]] += fn;
                    faceGroupSmoothN[(uint64_t(t.geomFaceId) << 32) | t.nodes[5]] += fn;
                }
                const QVector3D unitN = fn.normalized();
                accumElemEdge(t.nodes[0], t.nodes[1], t.geomFaceId, unitN);
                accumElemEdge(t.nodes[1], t.nodes[2], t.geomFaceId, unitN);
                accumElemEdge(t.nodes[2], t.nodes[0], t.geomFaceId, unitN);
            }

            for (const auto& q : mesh.quads)
            {
                const QVector3D& p0 = worldPts[q.nodes[0] - 1];
                const QVector3D& p1 = worldPts[q.nodes[1] - 1];
                const QVector3D& p2 = worldPts[q.nodes[2] - 1];
                const QVector3D& p3 = worldPts[q.nodes[3] - 1];
                if (sectionEnabled && (QVector3D::dotProduct((p0 + p1 + p2 + p3) * 0.25f, secN) - sectionOffset > 0.0f))
                    continue;
                const QVector3D fn = QVector3D::crossProduct(p1 - p0, p2 - p0)
                                   + QVector3D::crossProduct(p2 - p0, p3 - p0);
                if (fn.lengthSquared() <= 1.0e-12f)
                    continue;
                for (int k = 0; k < 4; ++k)
                    faceGroupSmoothN[(uint64_t(q.geomFaceId) << 32) | q.nodes[k]] += fn;
                const QVector3D unitN = fn.normalized();
                accumElemEdge(q.nodes[0], q.nodes[1], q.geomFaceId, unitN);
                accumElemEdge(q.nodes[1], q.nodes[2], q.geomFaceId, unitN);
                accumElemEdge(q.nodes[2], q.nodes[3], q.geomFaceId, unitN);
                accumElemEdge(q.nodes[3], q.nodes[0], q.geomFaceId, unitN);
            }

            auto classifySurfEdge = [&](uint32_t u, uint32_t v) -> uint32_t {
                if (isShrunk)
                    return 2u;
                const uint64_t ek = edgeKey(u, v);
                if (featureEdgeSet.count(ek))
                    return 2u;
                auto it = surfEdges.find(ek);
                if (it == surfEdges.end())
                    return 1u;
                if (it->second.count == 1)
                    return 3u;
                if (it->second.isCrease)
                    return 2u;
                return 1u;
            };

            auto resolveSmoothNormal = [&](uint32_t nid, uint32_t gfid, const QVector3D& fallbackFaceN) -> QVector3D {
                if (isShrunk)
                    return fallbackFaceN;
                auto it = faceGroupSmoothN.find((uint64_t(gfid) << 32) | nid);
                if (it != faceGroupSmoothN.end() && it->second.lengthSquared() > 1.0e-12f)
                {
                    const QVector3D sn = it->second.normalized();
                    if (QVector3D::dotProduct(sn, fallbackFaceN) >= 0.80f)
                        return (sn * 0.86f + fallbackFaceN * 0.14f).normalized();
                }
                return fallbackFaceN;
            };

            outSolidTris.reserve(outSolidTris.size() + mesh.tris.size() * 3 + mesh.quads.size() * 6);

            for (const auto& t : mesh.tris)
            {
                QVector3D p0 = worldPts[t.nodes[0] - 1];
                QVector3D p1 = worldPts[t.nodes[1] - 1];
                QVector3D p2 = worldPts[t.nodes[2] - 1];
                const QVector3D cen = (p0 + p1 + p2) / 3.0f;
                if (sectionEnabled && (QVector3D::dotProduct(cen, secN) - sectionOffset > 0.0f))
                    continue;

                QVector3D fn = QVector3D::crossProduct(p1 - p0, p2 - p0);
                if (fn.lengthSquared() <= 1.0e-12f)
                    continue;
                fn.normalize();

                const QColor col = qualityColorMode ? qualityToColormap(t.aspectQuality) : caePartCol;
                const uint32_t abgr = packAbgr(col, 255);
                const uint32_t e01 = classifySurfEdge(t.nodes[0], t.nodes[1]);
                const uint32_t e12 = classifySurfEdge(t.nodes[1], t.nodes[2]);
                const uint32_t e20 = classifySurfEdge(t.nodes[2], t.nodes[0]);

                if (mesh.order == MeshElementOrder::QuadraticSecondOrder && t.nodes[3] > 0)
                {
                    QVector3D m01 = worldPts[t.nodes[3] - 1];
                    QVector3D m12 = worldPts[t.nodes[4] - 1];
                    QVector3D m20 = worldPts[t.nodes[5] - 1];
                    if (isShrunk)
                    {
                        p0  = cen + (p0  - cen) * shrink;
                        p1  = cen + (p1  - cen) * shrink;
                        p2  = cen + (p2  - cen) * shrink;
                        m01 = cen + (m01 - cen) * shrink;
                        m12 = cen + (m12 - cen) * shrink;
                        m20 = cen + (m20 - cen) * shrink;
                    }
                    const QVector3D n0   = resolveSmoothNormal(t.nodes[0], t.geomFaceId, fn);
                    const QVector3D n1   = resolveSmoothNormal(t.nodes[1], t.geomFaceId, fn);
                    const QVector3D n2   = resolveSmoothNormal(t.nodes[2], t.geomFaceId, fn);
                    const QVector3D nm01 = resolveSmoothNormal(t.nodes[3], t.geomFaceId, fn);
                    const QVector3D nm12 = resolveSmoothNormal(t.nodes[4], t.geomFaceId, fn);
                    const QVector3D nm20 = resolveSmoothNormal(t.nodes[5], t.geomFaceId, fn);

                    // 二阶曲边 Tri6 细分为 4 个子三角贴合真实弯曲几何，同时隐藏内部 3 条辅助弦线，仅渲染 3 条外曲边！
                    emitFemTri(p0,  n0,   abgr, m01, nm01, abgr, m20, nm20, abgr, 0u,  e20, e01, t.geomFaceId);
                    emitFemTri(m01, nm01, abgr, p1,  n1,   abgr, m12, nm12, abgr, e12, 0u,  e01, t.geomFaceId);
                    emitFemTri(m20, nm20, abgr, m12, nm12, abgr, p2,  n2,   abgr, e12, e20, 0u,  t.geomFaceId);
                    emitFemTri(m01, nm01, abgr, m12, nm12, abgr, m20, nm20, abgr, 0u,  0u,  0u,  t.geomFaceId);
                }
                else
                {
                    if (isShrunk)
                    {
                        p0 = cen + (p0 - cen) * shrink;
                        p1 = cen + (p1 - cen) * shrink;
                        p2 = cen + (p2 - cen) * shrink;
                    }
                    emitFemTri(p0, resolveSmoothNormal(t.nodes[0], t.geomFaceId, fn), abgr,
                               p1, resolveSmoothNormal(t.nodes[1], t.geomFaceId, fn), abgr,
                               p2, resolveSmoothNormal(t.nodes[2], t.geomFaceId, fn), abgr,
                               e12, e20, e01, t.geomFaceId);
                }
            }

            for (const auto& q : mesh.quads)
            {
                QVector3D p0 = worldPts[q.nodes[0] - 1];
                QVector3D p1 = worldPts[q.nodes[1] - 1];
                QVector3D p2 = worldPts[q.nodes[2] - 1];
                QVector3D p3 = worldPts[q.nodes[3] - 1];
                const QVector3D cen = (p0 + p1 + p2 + p3) * 0.25f;
                if (sectionEnabled && (QVector3D::dotProduct(cen, secN) - sectionOffset > 0.0f))
                    continue;

                QVector3D fn = QVector3D::crossProduct(p1 - p0, p2 - p0)
                             + QVector3D::crossProduct(p2 - p0, p3 - p0);
                if (fn.lengthSquared() <= 1.0e-12f)
                    continue;
                fn.normalize();

                if (isShrunk)
                {
                    p0 = cen + (p0 - cen) * shrink;
                    p1 = cen + (p1 - cen) * shrink;
                    p2 = cen + (p2 - cen) * shrink;
                    p3 = cen + (p3 - cen) * shrink;
                }

                const QColor col = qualityColorMode ? qualityToColormap(q.aspectQuality) : caePartCol;
                const uint32_t abgr = packAbgr(col, 255);
                const QVector3D n0 = resolveSmoothNormal(q.nodes[0], q.geomFaceId, fn);
                const QVector3D n1 = resolveSmoothNormal(q.nodes[1], q.geomFaceId, fn);
                const QVector3D n2 = resolveSmoothNormal(q.nodes[2], q.geomFaceId, fn);
                const QVector3D n3 = resolveSmoothNormal(q.nodes[3], q.geomFaceId, fn);

                const uint32_t e01 = classifySurfEdge(q.nodes[0], q.nodes[1]);
                const uint32_t e12 = classifySurfEdge(q.nodes[1], q.nodes[2]);
                const uint32_t e23 = classifySurfEdge(q.nodes[2], q.nodes[3]);
                const uint32_t e30 = classifySurfEdge(q.nodes[3], q.nodes[0]);

                // 四边形单元利用掩码 0u 彻底隐藏内部剖分对角线 (p0-p2)，精确呈现纯四边形结构化网格！
                emitFemTri(p0, n0, abgr, p1, n1, abgr, p2, n2, abgr, e12, 0u,  e01, q.geomFaceId);
                emitFemTri(p0, n0, abgr, p2, n2, abgr, p3, n3, abgr, e23, e30, 0u,  q.geomFaceId);
            }
        }

        // 绘制多体柔性体 RBE2（高饱和洋红）/ RBE3（电光青紫）蜘蛛网主从连接辐射线与三维金色八面体主控靶心
        auto appendGoldenOcta = [&](const QVector3D& c, float r, uint32_t abgr) {
            const QVector3D px = c + QVector3D( r, 0, 0), nx = c + QVector3D(-r, 0, 0);
            const QVector3D py = c + QVector3D(0,  r, 0), ny = c + QVector3D(0, -r, 0);
            const QVector3D pz = c + QVector3D(0, 0,  r), nz = c + QVector3D(0, 0, -r);
            auto pushOctTri = [&](const QVector3D& a, const QVector3D& b, const QVector3D& d) {
                const QVector3D fn = QVector3D::crossProduct(b - a, d - a).normalized();
                outSolidTris.push_back({a.x(), a.y(), a.z(), fn.x(), fn.y(), fn.z(), abgr, 0.0f, 0.0f});
                outSolidTris.push_back({b.x(), b.y(), b.z(), fn.x(), fn.y(), fn.z(), abgr, 0.0f, 0.0f});
                outSolidTris.push_back({d.x(), d.y(), d.z(), fn.x(), fn.y(), fn.z(), abgr, 0.0f, 0.0f});
                if (outTriGeomFaceIds)
                    outTriGeomFaceIds->push_back(0u);
            };
            pushOctTri(px, py, pz); pushOctTri(py, nx, pz); pushOctTri(nx, ny, pz); pushOctTri(ny, px, pz);
            pushOctTri(py, px, nz); pushOctTri(nx, py, nz); pushOctTri(ny, nx, nz); pushOctTri(px, ny, nz);
        };

        for (const RbeSpiderCoupling& rbe : mesh.rbeSpiders)
        {
            if (rbe.masterNodeId == 0 || rbe.masterNodeId > N)
                continue;
            const QVector3D& masterW = worldPts[rbe.masterNodeId - 1];
            const uint32_t spiderCol = rbe.isRbe3
                ? packAbgr(QColor(152, 70, 245), 232)
                : packAbgr(QColor(236, 46, 154), 232);
            const uint32_t masterCol = packAbgr(QColor(252, 200, 18), 255);

            const std::size_t totalSlaves = rbe.slaveNodeIds.size();
            const std::size_t visStride = std::max<std::size_t>(1, totalSlaves / 48);
            float avgRadius = 3.0f;
            float rSum = 0.0f;
            int rCnt = 0;

            for (std::size_t si = 0; si < totalSlaves; si += visStride)
            {
                const uint32_t sn = rbe.slaveNodeIds[si];
                if (sn == 0 || sn > N)
                    continue;
                const QVector3D& slaveW = worldPts[sn - 1];
                const float len = (slaveW - masterW).length();
                rSum += len;
                ++rCnt;
                outWireLines.push_back({masterW.x(), masterW.y(), masterW.z(), spiderCol, 0.0f, 0.0f});
                outWireLines.push_back({slaveW.x(),  slaveW.y(),  slaveW.z(),  spiderCol, len,  0.0f});
            }
            if (rCnt > 0)
                avgRadius = std::clamp(rSum / float(rCnt) * 0.22f, 1.5f, 6.0f);

            appendGoldenOcta(masterW, std::clamp(avgRadius * 0.45f, 1.1f, 3.0f), masterCol);
            const QVector3D dx(avgRadius, 0, 0), dy(0, avgRadius, 0), dz(0, 0, avgRadius);
            outWireLines.push_back({masterW.x() - dx.x(), masterW.y(), masterW.z(), masterCol, 0.0f, 0.0f});
            outWireLines.push_back({masterW.x() + dx.x(), masterW.y(), masterW.z(), masterCol, avgRadius * 2.0f, 0.0f});
            outWireLines.push_back({masterW.x(), masterW.y() - dy.y(), masterW.z(), masterCol, 0.0f, 0.0f});
            outWireLines.push_back({masterW.x(), masterW.y() + dy.y(), masterW.z(), masterCol, avgRadius * 2.0f, 0.0f});
            outWireLines.push_back({masterW.x(), masterW.y(), masterW.z() - dz.z(), masterCol, 0.0f, 0.0f});
            outWireLines.push_back({masterW.x(), masterW.y(), masterW.z() + dz.z(), masterCol, avgRadius * 2.0f, 0.0f});
        }
    }
} // namespace MxMesh
