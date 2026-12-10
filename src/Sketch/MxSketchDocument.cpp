#include "Sketch/MxSketchDocument.h"

#include <BRepAlgoAPI_Cut.hxx>
#include <BRep_Tool.hxx>
#include <BRepBuilderAPI_MakeEdge.hxx>
#include <BRepBuilderAPI_MakeFace.hxx>
#include <BRepBuilderAPI_MakeWire.hxx>
#include <BRepGProp.hxx>
#include <BRepOffsetAPI_MakePipe.hxx>
#include <BRepPrimAPI_MakePrism.hxx>
#include <BRepPrimAPI_MakeRevol.hxx>
#include <GC_MakeArcOfCircle.hxx>
#include <GProp_GProps.hxx>
#include <GeomAPI_PointsToBSpline.hxx>
#include <Geom_BSplineCurve.hxx>
#include <ShapeAnalysis_FreeBounds.hxx>
#include <ShapeFix_Face.hxx>
#include <TColgp_Array1OfPnt.hxx>
#include <TopLoc_Location.hxx>
#include <TopTools_HSequenceOfShape.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Wire.hxx>
#include <gp_Ax1.hxx>
#include <gp_Ax2.hxx>
#include <gp_Circ.hxx>
#include <gp_Dir.hxx>
#include <gp_Pnt.hxx>
#include <gp_Trsf.hxx>
#include <gp_Vec.hxx>

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <unordered_set>

namespace MxSketch
{
    namespace
    {
        constexpr double kPi = 3.14159265358979323846;

        uint32_t packAbgr(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255)
        {
            return (static_cast<uint32_t>(a) << 24)
                 | (static_cast<uint32_t>(b) << 16)
                 | (static_cast<uint32_t>(g) << 8)
                 | static_cast<uint32_t>(r);
        }

        void pushLine(std::vector<MxGeo::RenderEdgeVertex>& out,
                      const QVector3D& a,
                      const QVector3D& b,
                      uint32_t col)
        {
            const float len = (b - a).length();
            out.push_back({a.x(), a.y(), a.z(), col, 0.0f, 0.0f});
            out.push_back({b.x(), b.y(), b.z(), col, len,  0.0f});
        }

        gp_Pnt toGpPnt(const QVector3D& v)
        {
            return gp_Pnt(v.x(), v.y(), v.z());
        }

        gp_Dir toGpDir(const QVector3D& v)
        {
            const QVector3D n = v.normalized();
            return gp_Dir(n.x(), n.y(), n.z());
        }
    } // namespace

    MxSketchDocument::MxSketchDocument(const QString& name, bool is3D)
        : m_name(name)
        , m_is3D(is3D)
    {
        setPlaneFromDatum(0, 0.0f);
    }

    void MxSketchDocument::clear(bool is3D)
    {
        m_is3D = is3D;
        m_solver.clear();
        m_lastDiag = MxGcs::SolveDiagnosis{};
    }

    void MxSketchDocument::setPlaneFromDatum(int datumIndex, float offsetMm)
    {
        if (datumIndex == 1) // XZ 前视基准面 (法向 -Y，X 向右，Z 向上)
        {
            m_plane.normal = QVector3D(0.0f, -1.0f, 0.0f);
            m_plane.xAxis  = QVector3D(1.0f,  0.0f, 0.0f);
            m_plane.yAxis  = QVector3D(0.0f,  0.0f, 1.0f);
            m_plane.origin = m_plane.normal * offsetMm;
        }
        else if (datumIndex == 2) // YZ 右视基准面 (法向 +X，Y 向右，Z 向上)
        {
            m_plane.normal = QVector3D(1.0f, 0.0f, 0.0f);
            m_plane.xAxis  = QVector3D(0.0f, 1.0f, 0.0f);
            m_plane.yAxis  = QVector3D(0.0f, 0.0f, 1.0f);
            m_plane.origin = m_plane.normal * offsetMm;
        }
        else // XY 水平基准面
        {
            m_plane.normal = QVector3D(0.0f, 0.0f, 1.0f);
            m_plane.xAxis  = QVector3D(1.0f, 0.0f, 0.0f);
            m_plane.yAxis  = QVector3D(0.0f, 1.0f, 0.0f);
            m_plane.origin = m_plane.normal * offsetMm;
        }
    }

    bool MxSketchDocument::setPlaneFromPickedFace(const MxGeo::SmartPickHit& faceHit)
    {
        if (!faceHit.isValid() || !faceHit.hasAnalyticInference)
            return false;
        if (faceHit.worldFeature.kind != MxGeo::AnalyticFeatureMeta::FeatureKind::Plane)
            return false;

        QVector3D n = faceHit.worldFeature.axis.normalized();
        if (n.lengthSquared() < 1e-6f)
            return false;
        const QVector3D refUp = (std::abs(n.z()) < 0.9f) ? QVector3D(0.0f, 0.0f, 1.0f) : QVector3D(0.0f, 1.0f, 0.0f);
        const QVector3D uAx = QVector3D::crossProduct(refUp, n).normalized();
        const QVector3D vAx = QVector3D::crossProduct(n, uAx).normalized();

        m_plane.origin = faceHit.worldFeature.origin;
        m_plane.normal = n;
        m_plane.xAxis  = uAx;
        m_plane.yAxis  = vAx;
        return true;
    }

    MxGcs::EntityId MxSketchDocument::findOrAddPoint2D(double u, double v, double snapRadiusMm, bool fixed)
    {
        if (!fixed && snapRadiusMm > 0.0)
        {
            for (const auto& e : m_solver.entities())
            {
                if (e.kind == MxGcs::SketchEntityKind::Point2D)
                {
                    const QVector2D pt = m_solver.getPoint2D(e.id);
                    if (std::hypot(pt.x() - u, pt.y() - v) <= snapRadiusMm)
                        return e.id;
                }
            }
        }
        return m_solver.addPoint2D(u, v, fixed);
    }

    MxGcs::EntityId MxSketchDocument::addLineSegment2D(double u1, double v1, double u2, double v2, bool construction)
    {
        const MxGcs::EntityId p1 = findOrAddPoint2D(u1, v1, 1.2, false);
        const MxGcs::EntityId p2 = findOrAddPoint2D(u2, v2, 1.2, false);
        return m_solver.addLine2D(p1, p2, construction);
    }

    RectangleEntities MxSketchDocument::addRectangle2D(double uMin, double vMin, double uMax, double vMax, bool anchorOriginCorner)
    {
        RectangleEntities rect;
        rect.p0 = m_solver.addPoint2D(uMin, vMin, anchorOriginCorner);
        rect.p1 = m_solver.addPoint2D(uMax, vMin, false);
        rect.p2 = m_solver.addPoint2D(uMax, vMax, false);
        rect.p3 = m_solver.addPoint2D(uMin, vMax, false);

        rect.bottomLine = m_solver.addLine2D(rect.p0, rect.p1, false);
        rect.rightLine  = m_solver.addLine2D(rect.p1, rect.p2, false);
        rect.topLine    = m_solver.addLine2D(rect.p2, rect.p3, false);
        rect.leftLine   = m_solver.addLine2D(rect.p3, rect.p0, false);

        // 自动注入两条水平 + 两条竖直几何约束
        m_solver.addHorizontal2D(rect.bottomLine);
        m_solver.addHorizontal2D(rect.topLine);
        m_solver.addVertical2D(rect.rightLine);
        m_solver.addVertical2D(rect.leftLine);
        return rect;
    }

    MxGcs::EntityId MxSketchDocument::addCircle2D(double cu, double cv, double radius, bool construction)
    {
        const MxGcs::EntityId cPt = m_solver.addPoint2D(cu, cv, false);
        return m_solver.addCircle2D(cPt, radius, construction);
    }

    MxGcs::EntityId MxSketchDocument::addArc2D(double cu, double cv, double radius, double startDeg, double endDeg)
    {
        const double sRad = startDeg * (kPi / 180.0);
        const double eRad = endDeg   * (kPi / 180.0);
        const MxGcs::EntityId cPt = m_solver.addPoint2D(cu, cv, false);
        const MxGcs::EntityId sPt = findOrAddPoint2D(cu + radius * std::cos(sRad), cv + radius * std::sin(sRad), 1.0, false);
        const MxGcs::EntityId ePt = findOrAddPoint2D(cu + radius * std::cos(eRad), cv + radius * std::sin(eRad), 1.0, false);
        return m_solver.addArc2D(cPt, sPt, ePt, radius);
    }

    MxGcs::EntityId MxSketchDocument::projectExternalPointTo2D(const QVector3D& worldPoint)
    {
        const QVector2D uv = m_plane.toLocal(worldPoint);
        return m_solver.addPoint2D(uv.x(), uv.y(), true);
    }

    MxGcs::EntityId MxSketchDocument::addPoint3D(const QVector3D& worldPt, bool fixed)
    {
        return m_solver.addPoint3D(worldPt.x(), worldPt.y(), worldPt.z(), fixed);
    }

    MxGcs::EntityId MxSketchDocument::addLineSegment3D(MxGcs::EntityId p1, MxGcs::EntityId p2, int parallelAxis)
    {
        const MxGcs::EntityId lid = m_solver.addLine3D(p1, p2, false);
        if (parallelAxis >= 0 && parallelAxis <= 2)
            m_solver.addParallelAxis3D(lid, parallelAxis);
        return lid;
    }

    std::vector<MxGcs::EntityId> MxSketchDocument::addSpatialPolyline3D(const std::vector<QVector3D>& waypoints,
                                                                        bool autoLockOrthogonalAxes,
                                                                        bool fixStartEnd)
    {
        std::vector<MxGcs::EntityId> lines;
        if (waypoints.size() < 2)
            return lines;

        std::vector<MxGcs::EntityId> pts;
        pts.reserve(waypoints.size());
        for (std::size_t i = 0; i < waypoints.size(); ++i)
        {
            const bool fixPt = fixStartEnd && (i == 0 || i + 1 == waypoints.size());
            pts.push_back(addPoint3D(waypoints[i], fixPt));
        }

        for (std::size_t i = 0; i + 1 < pts.size(); ++i)
        {
            int axisLock = -1;
            if (autoLockOrthogonalAxes)
            {
                const QVector3D d = (waypoints[i + 1] - waypoints[i]).normalized();
                if (std::abs(d.x()) > 0.995f)      axisLock = 0;
                else if (std::abs(d.y()) > 0.995f) axisLock = 1;
                else if (std::abs(d.z()) > 0.995f) axisLock = 2;
            }
            lines.push_back(addLineSegment3D(pts[i], pts[i + 1], axisLock));
        }
        return lines;
    }

    MxGcs::EntityId MxSketchDocument::addSpatialSpline3D(const std::vector<QVector3D>& controlPoints)
    {
        std::vector<MxGcs::EntityId> ptIds;
        ptIds.reserve(controlPoints.size());
        for (const QVector3D& wp : controlPoints)
            ptIds.push_back(addPoint3D(wp, false));
        return m_solver.addSpline3D(ptIds);
    }

    MxGcs::SolveDiagnosis MxSketchDocument::solveAndDiagnose()
    {
        m_lastDiag = m_solver.solve();
        return m_lastDiag;
    }

    MxGcs::EntityId MxSketchDocument::pickNearestSketchPoint(const QVector3D& rayOrig,
                                                             const QVector3D& rayDir,
                                                             float maxWorldDistMm) const
    {
        const QVector3D unitDir = rayDir.normalized();
        MxGcs::EntityId bestId = 0;
        float bestDist = maxWorldDistMm;

        for (const auto& e : m_solver.entities())
        {
            QVector3D wp;
            if (e.kind == MxGcs::SketchEntityKind::Point2D)
                wp = m_plane.toWorld(m_solver.getPoint2D(e.id));
            else if (e.kind == MxGcs::SketchEntityKind::Point3D)
                wp = m_solver.getPoint3D(e.id);
            else
                continue;

            const QVector3D v = wp - rayOrig;
            const float t = QVector3D::dotProduct(v, unitDir);
            if (t < 0.0f)
                continue;
            const float perpDist = (v - unitDir * t).length();
            if (perpDist < bestDist)
            {
                bestDist = perpDist;
                bestId = e.id;
            }
        }
        return bestId;
    }

    void MxSketchDocument::buildViewportOverlayLines(std::vector<MxGeo::RenderEdgeVertex>& outLines,
                                                     bool drawSketchGrid) const
    {
        // 1. 二维草图平面精细坐标网格与局部 U/V 坐标轴
        if (!m_is3D && drawSketchGrid)
        {
            const uint32_t gridMinor = packAbgr(148, 163, 184, 95);
            const uint32_t gridMajor = packAbgr(100, 116, 139, 150);
            const float ext = 120.0f;
            const float step = 15.0f;
            for (int i = -8; i <= 8; ++i)
            {
                if (i == 0) continue;
                const float c = static_cast<float>(i) * step;
                const uint32_t col = (i % 4 == 0) ? gridMajor : gridMinor;
                pushLine(outLines, m_plane.toWorld(QVector2D(c, -ext)), m_plane.toWorld(QVector2D(c, ext)), col);
                pushLine(outLines, m_plane.toWorld(QVector2D(-ext, c)), m_plane.toWorld(QVector2D(ext, c)), col);
            }
            pushLine(outLines, m_plane.toWorld(QVector2D(-ext, 0)), m_plane.toWorld(QVector2D(ext, 0)), packAbgr(239, 68, 68, 220));
            pushLine(outLines, m_plane.toWorld(QVector2D(0, -ext)), m_plane.toWorld(QVector2D(0, ext)), packAbgr(34, 197, 94, 220));
        }

        // 2. 构建自由度与过约束状态查找表
        std::unordered_set<MxGcs::EntityId> lockedSet(
            m_lastDiag.fullyLockedEntities.begin(), m_lastDiag.fullyLockedEntities.end());
        std::unordered_set<MxGcs::EntityId> conflictEntitySet;
        if (!m_lastDiag.conflictingConstraints.empty())
        {
            std::unordered_set<MxGcs::ConstraintId> cSet(
                m_lastDiag.conflictingConstraints.begin(), m_lastDiag.conflictingConstraints.end());
            for (const auto& c : m_solver.constraints())
            {
                if (cSet.count(c.id))
                {
                    if (c.entityA) conflictEntitySet.insert(c.entityA);
                    if (c.entityB) conflictEntitySet.insert(c.entityB);
                    if (c.entityC) conflictEntitySet.insert(c.entityC);
                }
            }
        }

        auto colorForEntity = [&](const MxGcs::GcsEntity& e) -> uint32_t {
            if (conflictEntitySet.count(e.id))
                return packAbgr(239, 68, 68, 255);  // 过约束冲突：警示红
            if (e.isConstruction)
                return packAbgr(245, 158, 11, 215); // 构造辅助线：琥珀金
            if (lockedSet.count(e.id))
                return packAbgr(16, 185, 129, 255); // 完全约束 (DOF=0)：翠绿
            return packAbgr(14, 165, 233, 255);     // 欠约束可拖动：天蓝
        };

        // 3. 绘制所有 2D / 3D 草图图元
        for (const auto& e : m_solver.entities())
        {
            const uint32_t col = colorForEntity(e);
            switch (e.kind)
            {
            case MxGcs::SketchEntityKind::Point2D:
            {
                const QVector3D wp = m_plane.toWorld(m_solver.getPoint2D(e.id));
                const float s = 1.6f;
                pushLine(outLines, wp - m_plane.xAxis * s, wp + m_plane.xAxis * s, col);
                pushLine(outLines, wp - m_plane.yAxis * s, wp + m_plane.yAxis * s, col);
                break;
            }
            case MxGcs::SketchEntityKind::Point3D:
            {
                const QVector3D wp = m_solver.getPoint3D(e.id);
                const float s = 2.0f;
                pushLine(outLines, wp - QVector3D(s, 0, 0), wp + QVector3D(s, 0, 0), col);
                pushLine(outLines, wp - QVector3D(0, s, 0), wp + QVector3D(0, s, 0), col);
                pushLine(outLines, wp - QVector3D(0, 0, s), wp + QVector3D(0, 0, s), col);
                break;
            }
            case MxGcs::SketchEntityKind::Line2D:
            {
                if (e.subEntities.size() >= 2)
                {
                    const QVector3D a = m_plane.toWorld(m_solver.getPoint2D(e.subEntities[0]));
                    const QVector3D b = m_plane.toWorld(m_solver.getPoint2D(e.subEntities[1]));
                    pushLine(outLines, a, b, col);
                }
                break;
            }
            case MxGcs::SketchEntityKind::Line3D:
            {
                if (e.subEntities.size() >= 2)
                {
                    const QVector3D a = m_solver.getPoint3D(e.subEntities[0]);
                    const QVector3D b = m_solver.getPoint3D(e.subEntities[1]);
                    pushLine(outLines, a, b, col);
                }
                break;
            }
            case MxGcs::SketchEntityKind::Circle2D:
            {
                if (!e.subEntities.empty())
                {
                    const QVector2D c = m_solver.getPoint2D(e.subEntities[0]);
                    const float r = static_cast<float>(m_solver.getCircleRadius(e.id));
                    constexpr int kSegs = 48;
                    QVector3D prev = m_plane.toWorld(c + QVector2D(r, 0.0f));
                    for (int i = 1; i <= kSegs; ++i)
                    {
                        const float ang = static_cast<float>(i) * static_cast<float>(2.0 * kPi / kSegs);
                        const QVector3D cur = m_plane.toWorld(c + QVector2D(r * std::cos(ang), r * std::sin(ang)));
                        pushLine(outLines, prev, cur, col);
                        prev = cur;
                    }
                }
                break;
            }
            case MxGcs::SketchEntityKind::Arc2D:
            {
                if (e.subEntities.size() >= 3)
                {
                    const QVector2D c = m_solver.getPoint2D(e.subEntities[0]);
                    const QVector2D s = m_solver.getPoint2D(e.subEntities[1]) - c;
                    const QVector2D t = m_solver.getPoint2D(e.subEntities[2]) - c;
                    const float r = static_cast<float>(m_solver.getCircleRadius(e.id));
                    float a0 = std::atan2(s.y(), s.x());
                    float a1 = std::atan2(t.y(), t.x());
                    while (a1 <= a0) a1 += static_cast<float>(2.0 * kPi);
                    constexpr int kSegs = 32;
                    QVector3D prev = m_plane.toWorld(c + QVector2D(r * std::cos(a0), r * std::sin(a0)));
                    for (int i = 1; i <= kSegs; ++i)
                    {
                        const float ang = a0 + (a1 - a0) * (static_cast<float>(i) / kSegs);
                        const QVector3D cur = m_plane.toWorld(c + QVector2D(r * std::cos(ang), r * std::sin(ang)));
                        pushLine(outLines, prev, cur, col);
                        prev = cur;
                    }
                }
                break;
            }
            case MxGcs::SketchEntityKind::Spline3D:
            {
                if (e.subEntities.size() >= 2)
                {
                    try
                    {
                        TColgp_Array1OfPnt arr(1, static_cast<Standard_Integer>(e.subEntities.size()));
                        for (std::size_t i = 0; i < e.subEntities.size(); ++i)
                            arr.SetValue(static_cast<Standard_Integer>(i + 1), toGpPnt(m_solver.getPoint3D(e.subEntities[i])));
                        GeomAPI_PointsToBSpline interp(arr);
                        if (interp.IsDone())
                        {
                            const Handle(Geom_BSplineCurve) crv = interp.Curve();
                            const double u0 = crv->FirstParameter();
                            const double u1 = crv->LastParameter();
                            constexpr int kSamples = 48;
                            gp_Pnt pPrev = crv->Value(u0);
                            for (int s = 1; s <= kSamples; ++s)
                            {
                                const double u = u0 + (u1 - u0) * (static_cast<double>(s) / kSamples);
                                const gp_Pnt pCur = crv->Value(u);
                                pushLine(outLines,
                                         QVector3D(float(pPrev.X()), float(pPrev.Y()), float(pPrev.Z())),
                                         QVector3D(float(pCur.X()),  float(pCur.Y()),  float(pCur.Z())),
                                         col);
                                pPrev = pCur;
                            }
                        }
                    }
                    catch (...) {}
                }
                break;
            }
            default:
                break;
            }
        }
    }

    TopoDS_Shape MxSketchDocument::buildPlanarProfileFace(QString& outError) const
    {
        if (m_is3D)
        {
            outError = QStringLiteral("三维空间草图请使用扫掠成管（Sweep Pipe）特征。");
            return TopoDS_Shape();
        }

        Handle(TopTools_HSequenceOfShape) rawEdges = new TopTools_HSequenceOfShape();
        std::vector<TopoDS_Wire> closedWires;

        const gp_Dir planeNrm = toGpDir(m_plane.normal);
        const gp_Dir planeX   = toGpDir(m_plane.xAxis);

        for (const auto& e : m_solver.entities())
        {
            if (e.isConstruction)
                continue;

            try
            {
                if (e.kind == MxGcs::SketchEntityKind::Line2D && e.subEntities.size() >= 2)
                {
                    const QVector3D a = m_plane.toWorld(m_solver.getPoint2D(e.subEntities[0]));
                    const QVector3D b = m_plane.toWorld(m_solver.getPoint2D(e.subEntities[1]));
                    if ((b - a).length() > 1.0e-3f)
                    {
                        rawEdges->Append(BRepBuilderAPI_MakeEdge(toGpPnt(a), toGpPnt(b)).Edge());
                    }
                }
                else if (e.kind == MxGcs::SketchEntityKind::Arc2D && e.subEntities.size() >= 3)
                {
                    const QVector2D c = m_solver.getPoint2D(e.subEntities[0]);
                    const QVector2D s = m_solver.getPoint2D(e.subEntities[1]);
                    const QVector2D t = m_solver.getPoint2D(e.subEntities[2]);
                    const float r = static_cast<float>(m_solver.getCircleRadius(e.id));
                    float a0 = std::atan2(s.y() - c.y(), s.x() - c.x());
                    float a1 = std::atan2(t.y() - c.y(), t.x() - c.x());
                    while (a1 <= a0) a1 += static_cast<float>(2.0 * kPi);
                    const float aMid = 0.5f * (a0 + a1);
                    const QVector3D pS = m_plane.toWorld(s);
                    const QVector3D pM = m_plane.toWorld(c + QVector2D(r * std::cos(aMid), r * std::sin(aMid)));
                    const QVector3D pE = m_plane.toWorld(t);
                    GC_MakeArcOfCircle mkArc(toGpPnt(pS), toGpPnt(pM), toGpPnt(pE));
                    if (mkArc.IsDone())
                        rawEdges->Append(BRepBuilderAPI_MakeEdge(mkArc.Value()).Edge());
                }
                else if (e.kind == MxGcs::SketchEntityKind::Circle2D && !e.subEntities.empty())
                {
                    const QVector3D wc = m_plane.toWorld(m_solver.getPoint2D(e.subEntities[0]));
                    const double r = m_solver.getCircleRadius(e.id);
                    if (r > 1.0e-3)
                    {
                        const gp_Circ circ(gp_Ax2(toGpPnt(wc), planeNrm, planeX), r);
                        closedWires.push_back(BRepBuilderAPI_MakeWire(BRepBuilderAPI_MakeEdge(circ).Edge()).Wire());
                    }
                }
            }
            catch (...) {}
        }

        if (!rawEdges->IsEmpty())
        {
            Handle(TopTools_HSequenceOfShape) connectedWires = new TopTools_HSequenceOfShape();
            ShapeAnalysis_FreeBounds::ConnectEdgesToWires(rawEdges, 1.0e-2, false, connectedWires);
            for (int i = 1; i <= connectedWires->Length(); ++i)
            {
                const TopoDS_Wire w = TopoDS::Wire(connectedWires->Value(i));
                if (BRep_Tool::IsClosed(w))
                    closedWires.push_back(w);
            }
        }

        if (closedWires.empty())
        {
            outError = QStringLiteral("二维草图中未找到闭合的非构造轮廓环，无法生成平面截面。");
            return TopoDS_Shape();
        }

        // 计算每个闭合 Wire 的平面面积，面积最大的为外轮廓，其余包含在内的作为内部孔洞内环！
        struct WireWithArea
        {
            TopoDS_Wire wire;
            double area = 0.0;
        };
        std::vector<WireWithArea> sortedWires;
        for (const TopoDS_Wire& w : closedWires)
        {
            try
            {
                BRepBuilderAPI_MakeFace mf(w, true);
                if (mf.IsDone())
                {
                    GProp_GProps sp;
                    BRepGProp::SurfaceProperties(mf.Face(), sp);
                    sortedWires.push_back({w, std::abs(sp.Mass())});
                }
            }
            catch (...) {}
        }

        if (sortedWires.empty())
        {
            outError = QStringLiteral("草图闭合环无法构造平面截面。");
            return TopoDS_Shape();
        }

        std::sort(sortedWires.begin(), sortedWires.end(), [](const WireWithArea& a, const WireWithArea& b) {
            return a.area > b.area;
        });

        try
        {
            BRepBuilderAPI_MakeFace faceBuilder(sortedWires[0].wire, true);
            for (std::size_t i = 1; i < sortedWires.size(); ++i)
                faceBuilder.Add(sortedWires[i].wire);

            if (!faceBuilder.IsDone())
            {
                outError = QStringLiteral("草图外轮廓与内孔环组合截面构造失败。");
                return TopoDS_Shape();
            }

            // ShapeFix_Face 自动校正内外环绕向（保证内孔 Wire 与外轮廓绕向相反！）
            Handle(ShapeFix_Face) fixer = new ShapeFix_Face(faceBuilder.Face());
            fixer->FixOrientation();
            fixer->Perform();
            return fixer->Face();
        }
        catch (...)
        {
            outError = QStringLiteral("OCCT 草图截面修复异常。");
            return TopoDS_Shape();
        }
    }

    TopoDS_Shape MxSketchDocument::extrudeToSolid(double depthMm, bool symmetricMidplane, QString& outError) const
    {
        if (std::abs(depthMm) < 1.0e-3)
        {
            outError = QStringLiteral("拉伸深度不能为 0。");
            return TopoDS_Shape();
        }

        TopoDS_Shape profile = buildPlanarProfileFace(outError);
        if (profile.IsNull())
            return TopoDS_Shape();

        try
        {
            const QVector3D n = m_plane.normal.normalized();
            if (symmetricMidplane)
            {
                gp_Trsf shift;
                shift.SetTranslation(gp_Vec(-n.x() * 0.5 * depthMm, -n.y() * 0.5 * depthMm, -n.z() * 0.5 * depthMm));
                profile.Move(TopLoc_Location(shift));
            }
            const gp_Vec prismVec(n.x() * depthMm, n.y() * depthMm, n.z() * depthMm);
            BRepPrimAPI_MakePrism mkPrism(profile, prismVec);
            if (!mkPrism.IsDone())
            {
                outError = QStringLiteral("OCCT 拉伸特征求解失败。");
                return TopoDS_Shape();
            }
            return mkPrism.Shape();
        }
        catch (...)
        {
            outError = QStringLiteral("OCCT 拉伸成体异常。");
            return TopoDS_Shape();
        }
    }

    TopoDS_Shape MxSketchDocument::revolveToSolid(MxGcs::EntityId axisLine2DId, double angleDeg, QString& outError) const
    {
        TopoDS_Shape profile = buildPlanarProfileFace(outError);
        if (profile.IsNull())
            return TopoDS_Shape();

        QVector3D axOrig = m_plane.origin;
        QVector3D axDir  = m_plane.yAxis;

        if (axisLine2DId != 0)
        {
            const MxGcs::GcsEntity* axEnt = m_solver.entity(axisLine2DId);
            if (axEnt && axEnt->kind == MxGcs::SketchEntityKind::Line2D && axEnt->subEntities.size() >= 2)
            {
                const QVector3D p1 = m_plane.toWorld(m_solver.getPoint2D(axEnt->subEntities[0]));
                const QVector3D p2 = m_plane.toWorld(m_solver.getPoint2D(axEnt->subEntities[1]));
                if ((p2 - p1).length() > 1.0e-3f)
                {
                    axOrig = p1;
                    axDir  = (p2 - p1).normalized();
                }
            }
        }
        else
        {
            // 若未指定旋转轴 ID，优先查找草图内第一条构造辅助线作为旋转轴
            for (const auto& e : m_solver.entities())
            {
                if (e.isConstruction && e.kind == MxGcs::SketchEntityKind::Line2D && e.subEntities.size() >= 2)
                {
                    const QVector3D p1 = m_plane.toWorld(m_solver.getPoint2D(e.subEntities[0]));
                    const QVector3D p2 = m_plane.toWorld(m_solver.getPoint2D(e.subEntities[1]));
                    if ((p2 - p1).length() > 1.0e-3f)
                    {
                        axOrig = p1;
                        axDir  = (p2 - p1).normalized();
                        break;
                    }
                }
            }
        }

        try
        {
            const double rad = std::clamp(std::abs(angleDeg), 1.0, 360.0) * (kPi / 180.0);
            const gp_Ax1 revAxis(toGpPnt(axOrig), toGpDir(axDir));
            BRepPrimAPI_MakeRevol mkRev(profile, revAxis, rad);
            if (!mkRev.IsDone())
            {
                outError = QStringLiteral("OCCT 旋转特征求解失败（请确保截面不自交穿过旋转轴）。");
                return TopoDS_Shape();
            }
            return mkRev.Shape();
        }
        catch (...)
        {
            outError = QStringLiteral("OCCT 旋转成体异常。");
            return TopoDS_Shape();
        }
    }

    TopoDS_Shape MxSketchDocument::sweep3DPipeToSolid(double outerRadiusMm,
                                                      double innerRadiusMm,
                                                      double bendFilletRadiusMm,
                                                      QString& outError) const
    {
        if (outerRadiusMm <= 0.05)
        {
            outError = QStringLiteral("扫掠管外半径必须大于 0.05 mm。");
            return TopoDS_Shape();
        }

        TopoDS_Wire spineWire;
        gp_Pnt startPnt;
        gp_Dir startTan(1, 0, 0);
        bool hasSpine = false;

        try
        {
            // 1. 优先检查是否存在 3D B 样条曲线
            for (const auto& e : m_solver.entities())
            {
                if (e.kind == MxGcs::SketchEntityKind::Spline3D && e.subEntities.size() >= 2)
                {
                    TColgp_Array1OfPnt arr(1, static_cast<Standard_Integer>(e.subEntities.size()));
                    for (std::size_t i = 0; i < e.subEntities.size(); ++i)
                        arr.SetValue(static_cast<Standard_Integer>(i + 1), toGpPnt(m_solver.getPoint3D(e.subEntities[i])));
                    GeomAPI_PointsToBSpline interp(arr);
                    if (interp.IsDone())
                    {
                        const Handle(Geom_BSplineCurve) crv = interp.Curve();
                        gp_Vec d1;
                        crv->D1(crv->FirstParameter(), startPnt, d1);
                        if (d1.Magnitude() > 1e-6)
                            startTan = gp_Dir(d1);
                        spineWire = BRepBuilderAPI_MakeWire(BRepBuilderAPI_MakeEdge(crv).Edge()).Wire();
                        hasSpine = true;
                        break;
                    }
                }
            }

            // 2. 若无样条，则将 3D 折线段按拓扑连接顺序串接为 G1 圆角过渡空间管路脊线！
            if (!hasSpine)
            {
                std::vector<QVector3D> polyPts;
                for (const auto& e : m_solver.entities())
                {
                    if (e.kind != MxGcs::SketchEntityKind::Line3D || e.isConstruction || e.subEntities.size() < 2)
                        continue;
                    const QVector3D a = m_solver.getPoint3D(e.subEntities[0]);
                    const QVector3D b = m_solver.getPoint3D(e.subEntities[1]);
                    if ((b - a).length() < 1e-3f)
                        continue;
                    if (polyPts.empty())
                    {
                        polyPts.push_back(a);
                        polyPts.push_back(b);
                    }
                    else if ((polyPts.back() - a).length() < 1e-2f)
                    {
                        polyPts.push_back(b);
                    }
                }

                if (polyPts.size() < 2)
                {
                    outError = QStringLiteral("三维空间草图中未找到有效连续路径。");
                    return TopoDS_Shape();
                }

                startPnt = toGpPnt(polyPts[0]);
                startTan = toGpDir(polyPts[1] - polyPts[0]);

                BRepBuilderAPI_MakeWire wb;
                if (bendFilletRadiusMm > 0.1 && polyPts.size() >= 3)
                {
                    // 在每个内部折点计算相切过渡圆弧，避免直角尖折处扫掠圆截面自交！
                    const std::size_t n = polyPts.size();
                    std::vector<QVector3D> trimIn(n), trimOut(n), arcMid(n);
                    std::vector<bool> hasArc(n, false);

                    for (std::size_t i = 1; i + 1 < n; ++i)
                    {
                        const QVector3D vIn  = (polyPts[i] - polyPts[i - 1]);
                        const QVector3D vOut = (polyPts[i + 1] - polyPts[i]);
                        const float lenIn  = vIn.length();
                        const float lenOut = vOut.length();
                        const QVector3D uIn  = vIn / std::max(lenIn, 1e-5f);
                        const QVector3D uOut = vOut / std::max(lenOut, 1e-5f);
                        const float cosTurn = std::clamp(QVector3D::dotProduct(-uIn, uOut), -0.999f, 0.999f);
                        const float halfAngle = 0.5f * std::acos(cosTurn);
                        if (halfAngle > 0.02f && halfAngle < 1.54f)
                        {
                            float rUse = static_cast<float>(bendFilletRadiusMm);
                            float tTrim = rUse / std::tan(halfAngle);
                            const float maxTrim = 0.42f * std::min(lenIn, lenOut);
                            if (tTrim > maxTrim)
                            {
                                tTrim = maxTrim;
                                rUse  = tTrim * std::tan(halfAngle);
                            }
                            if (rUse > 0.1f)
                            {
                                trimIn[i]  = polyPts[i] - uIn * tTrim;
                                trimOut[i] = polyPts[i] + uOut * tTrim;
                                const QVector3D bisector = ((-uIn) + uOut).normalized();
                                const float centerDist = rUse / std::sin(halfAngle);
                                const QVector3D arcCenter = polyPts[i] + bisector * centerDist;
                                arcMid[i] = arcCenter - bisector * rUse;
                                hasArc[i] = true;
                            }
                        }
                    }

                    QVector3D curStart = polyPts[0];
                    for (std::size_t i = 1; i + 1 < n; ++i)
                    {
                        if (hasArc[i])
                        {
                            if ((trimIn[i] - curStart).length() > 1e-3f)
                                wb.Add(BRepBuilderAPI_MakeEdge(toGpPnt(curStart), toGpPnt(trimIn[i])).Edge());
                            GC_MakeArcOfCircle mkArc(toGpPnt(trimIn[i]), toGpPnt(arcMid[i]), toGpPnt(trimOut[i]));
                            if (mkArc.IsDone())
                                wb.Add(BRepBuilderAPI_MakeEdge(mkArc.Value()).Edge());
                            curStart = trimOut[i];
                        }
                        else
                        {
                            if ((polyPts[i] - curStart).length() > 1e-3f)
                                wb.Add(BRepBuilderAPI_MakeEdge(toGpPnt(curStart), toGpPnt(polyPts[i])).Edge());
                            curStart = polyPts[i];
                        }
                    }
                    if ((polyPts.back() - curStart).length() > 1e-3f)
                        wb.Add(BRepBuilderAPI_MakeEdge(toGpPnt(curStart), toGpPnt(polyPts.back())).Edge());
                }
                else
                {
                    for (std::size_t i = 0; i + 1 < polyPts.size(); ++i)
                        wb.Add(BRepBuilderAPI_MakeEdge(toGpPnt(polyPts[i]), toGpPnt(polyPts[i + 1])).Edge());
                }

                if (wb.IsDone())
                {
                    spineWire = wb.Wire();
                    hasSpine = true;
                }
            }

            if (!hasSpine || spineWire.IsNull())
            {
                outError = QStringLiteral("三维管路脊线构造失败。");
                return TopoDS_Shape();
            }

            // 3. 在脊线起点构造法向圆盘截面并执行 BRepOffsetAPI_MakePipe
            const gp_Circ outerCirc(gp_Ax2(startPnt, startTan), outerRadiusMm);
            const TopoDS_Face outerDisk = BRepBuilderAPI_MakeFace(
                BRepBuilderAPI_MakeWire(BRepBuilderAPI_MakeEdge(outerCirc).Edge()).Wire(), true).Face();

            BRepOffsetAPI_MakePipe mkOuter(spineWire, outerDisk);
            if (!mkOuter.IsDone() || mkOuter.Shape().IsNull())
            {
                outError = QStringLiteral("OCCT 三维扫掠外管求解失败（请适当增大拐角弯曲半径）。");
                return TopoDS_Shape();
            }

            TopoDS_Shape pipeSolid = mkOuter.Shape();
            if (innerRadiusMm > 0.05 && innerRadiusMm < outerRadiusMm - 0.05)
            {
                const gp_Circ innerCirc(gp_Ax2(startPnt, startTan), innerRadiusMm);
                const TopoDS_Face innerDisk = BRepBuilderAPI_MakeFace(
                    BRepBuilderAPI_MakeWire(BRepBuilderAPI_MakeEdge(innerCirc).Edge()).Wire(), true).Face();
                BRepOffsetAPI_MakePipe mkInner(spineWire, innerDisk);
                if (mkInner.IsDone() && !mkInner.Shape().IsNull())
                {
                    BRepAlgoAPI_Cut hollowCut(pipeSolid, mkInner.Shape());
                    hollowCut.Build();
                    if (hollowCut.IsDone() && !hollowCut.Shape().IsNull())
                        pipeSolid = hollowCut.Shape();
                }
            }
            return pipeSolid;
        }
        catch (...)
        {
            outError = QStringLiteral("OCCT 三维空间扫掠成管求解异常。");
            return TopoDS_Shape();
        }
    }

    QString MxSketchDocument::statusSummaryText() const
    {
        QString stateStr;
        switch (m_lastDiag.status)
        {
        case MxGcs::SolveStatus::FullyConstrained:
            stateStr = QStringLiteral("完全约束 [翠绿] (DOF = 0)");
            break;
        case MxGcs::SolveStatus::UnderConstrained:
            stateStr = QStringLiteral("欠约束 [天蓝] (剩余自由度 DOF = %1)").arg(m_lastDiag.remainingDofs);
            break;
        case MxGcs::SolveStatus::OverConstrained:
            stateStr = QStringLiteral("过约束/冲突 [警示红] (冲突约束数 = %1)").arg(m_lastDiag.conflictingConstraints.size());
            break;
        case MxGcs::SolveStatus::FailedToConverge:
            stateStr = QStringLiteral("求解未收敛 (残差 = %1)").arg(m_lastDiag.maxResidualNorm, 0, 'e', 2);
            break;
        }
        return QStringLiteral("%1 (%2) | 图元=%3, 约束=%4 | %5 | 残差=%6")
            .arg(m_name, m_is3D ? QStringLiteral("3D空间草图") : QStringLiteral("2D平面草图"))
            .arg(m_solver.entities().size())
            .arg(m_solver.constraints().size())
            .arg(stateStr)
            .arg(m_lastDiag.maxResidualNorm, 0, 'e', 2);
    }
} // namespace MxSketch
