#include "Sketch/MxSketchDocument.h"
#include "UiPalette.h"

#include <BRepAdaptor_Surface.hxx>
#include <BRepAlgoAPI_Cut.hxx>
#include <BRepClass_FaceClassifier.hxx>
#include <BRep_Builder.hxx>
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
#include <ShapeAnalysis_Wire.hxx>
#include <ShapeFix_Face.hxx>
#include <TColgp_Array1OfPnt.hxx>
#include <TopExp_Explorer.hxx>
#include <TopLoc_Location.hxx>
#include <TopTools_HSequenceOfShape.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Compound.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <TopoDS_Vertex.hxx>
#include <TopoDS_Wire.hxx>
#include <gp_Ax1.hxx>
#include <gp_Ax2.hxx>
#include <gp_Circ.hxx>
#include <gp_Dir.hxx>
#include <gp_Elips.hxx>
#include <gp_Pln.hxx>
#include <gp_Pnt.hxx>
#include <gp_Trsf.hxx>
#include <gp_Vec.hxx>

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <unordered_set>

namespace MxSketch
{
    void appendSketchAnnotationsToOverlay(const MxSketchDocument& sk,
                                          std::vector<MxGeo::RenderEdgeVertex>& outLines,
                                          float worldPerPx,
                                          bool isDarkTheme);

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
        ++m_geoStamp;
    }

    void MxSketchDocument::flipPlaneNormal()
    {
        m_plane.normal = -m_plane.normal;
        m_plane.xAxis  = -m_plane.xAxis;
        ++m_geoStamp;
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
        ++m_geoStamp;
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
        ++m_geoStamp;
        return true;
    }

    bool MxSketchDocument::setPlaneFromDocumentFace(const MxGeo::MxAssemblyDocument& doc,
                                                    const MxGeo::SmartPickHit& faceHit,
                                                    float explosionFactor)
    {
        if (setPlaneFromPickedFace(faceHit))
            return true;
        if (!faceHit.isValid() || faceHit.topoKind != MxGeo::TopoKind::Face)
            return false;
        try
        {
            const TopoDS_Shape wSh = doc.extractSubShapeInWorld(
                faceHit.instanceNodeId, MxGeo::TopoKind::Face, faceHit.subShapeIndex, explosionFactor);
            if (wSh.IsNull() || wSh.ShapeType() != TopAbs_FACE)
                return false;
            const TopoDS_Face wFace = TopoDS::Face(wSh);
            BRepAdaptor_Surface surf(wFace, false);
            if (surf.GetType() != GeomAbs_Plane)
                return false;

            gp_Dir fn = surf.Plane().Axis().Direction();
            if (wFace.Orientation() == TopAbs_REVERSED)
                fn.Reverse();
            GProp_GProps sp;
            BRepGProp::SurfaceProperties(wFace, sp);
            const gp_Pnt c = sp.CentreOfMass();

            const QVector3D n(float(fn.X()), float(fn.Y()), float(fn.Z()));
            const QVector3D refUp = (std::abs(n.z()) < 0.9f) ? QVector3D(0.0f, 0.0f, 1.0f) : QVector3D(0.0f, 1.0f, 0.0f);
            const QVector3D uAx = QVector3D::crossProduct(refUp, n).normalized();
            const QVector3D vAx = QVector3D::crossProduct(n, uAx).normalized();
            m_plane.origin = QVector3D(float(c.X()), float(c.Y()), float(c.Z()));
            m_plane.normal = n.normalized();
            m_plane.xAxis  = uAx;
            m_plane.yAxis  = vAx;
            ++m_geoStamp;
            return true;
        }
        catch (...)
        {
            return false;
        }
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
        ++m_geoStamp;
        return m_solver.addPoint2D(u, v, fixed);
    }

    MxGcs::EntityId MxSketchDocument::addLineSegment2D(double u1, double v1, double u2, double v2, bool construction)
    {
        const MxGcs::EntityId p1 = findOrAddPoint2D(u1, v1, 1.2, false);
        const MxGcs::EntityId p2 = findOrAddPoint2D(u2, v2, 1.2, false);
        ++m_geoStamp;
        return m_solver.addLine2D(p1, p2, construction);
    }

    RectangleEntities MxSketchDocument::addRectangle2D(double uMin, double vMin, double uMax, double vMax, bool anchorOriginCorner, bool construction)
    {
        RectangleEntities rect;
        rect.p0 = m_solver.addPoint2D(uMin, vMin, anchorOriginCorner);
        rect.p1 = m_solver.addPoint2D(uMax, vMin, false);
        rect.p2 = m_solver.addPoint2D(uMax, vMax, false);
        rect.p3 = m_solver.addPoint2D(uMin, vMax, false);

        rect.bottomLine = m_solver.addLine2D(rect.p0, rect.p1, construction);
        rect.rightLine  = m_solver.addLine2D(rect.p1, rect.p2, construction);
        rect.topLine    = m_solver.addLine2D(rect.p2, rect.p3, construction);
        rect.leftLine   = m_solver.addLine2D(rect.p3, rect.p0, construction);

        // 自动注入两条水平 + 两条竖直几何约束
        m_solver.addHorizontal2D(rect.bottomLine);
        m_solver.addHorizontal2D(rect.topLine);
        m_solver.addVertical2D(rect.rightLine);
        m_solver.addVertical2D(rect.leftLine);
        ++m_geoStamp;
        return rect;
    }

    RectangleEntities MxSketchDocument::addCenterRectangle2D(double cu, double cv, double widthMm, double heightMm, bool construction)
    {
        const double hw = 0.5 * std::max(0.2, std::abs(widthMm));
        const double hh = 0.5 * std::max(0.2, std::abs(heightMm));
        RectangleEntities rect = addRectangle2D(cu - hw, cv - hh, cu + hw, cv + hh, false, construction);
        rect.centerPt = findOrAddPoint2D(cu, cv, 0.8, false);
        // 矩形四边已具 2H+2V (4方程)，仅需一条构造对角线的中点约束 (2方程) 即可满秩确定中心对称 (10变量-6方程=4自由度：cx,cy,W,H)
        const MxGcs::EntityId diag1 = m_solver.addLine2D(rect.p0, rect.p2, true);
        m_solver.addMidpoint(rect.centerPt, diag1);
        ++m_geoStamp;
        return rect;
    }

    MxGcs::EntityId MxSketchDocument::addCircle2D(double cu, double cv, double radius, bool construction)
    {
        const MxGcs::EntityId cPt = findOrAddPoint2D(cu, cv, 0.9, false);
        ++m_geoStamp;
        return m_solver.addCircle2D(cPt, radius, construction);
    }

    MxGcs::EntityId MxSketchDocument::addArc2D(double cu, double cv, double radius, double startDeg, double endDeg, bool construction)
    {
        const double sRad = startDeg * (kPi / 180.0);
        const double eRad = endDeg   * (kPi / 180.0);
        const MxGcs::EntityId cPt = findOrAddPoint2D(cu, cv, 0.8, false);
        const MxGcs::EntityId sPt = findOrAddPoint2D(cu + radius * std::cos(sRad), cv + radius * std::sin(sRad), 1.0, false);
        const MxGcs::EntityId ePt = findOrAddPoint2D(cu + radius * std::cos(eRad), cv + radius * std::sin(eRad), 1.0, false);
        ++m_geoStamp;
        return m_solver.addArc2D(cPt, sPt, ePt, radius, construction);
    }

    MxGcs::EntityId MxSketchDocument::addEllipse2D(const QVector2D& centerUv, double majorRadiusMm, double minorRadiusMm, double angleRad, bool construction)
    {
        const MxGcs::EntityId cPt = findOrAddPoint2D(centerUv.x(), centerUv.y(), 0.9, false);
        ++m_geoStamp;
        return m_solver.addEllipse2D(cPt, majorRadiusMm, minorRadiusMm, angleRad, construction);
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

    std::vector<MxGcs::EntityId> MxSketchDocument::addSmoothSpline2D(const std::vector<QVector2D>& controlPoints)
    {
        std::vector<MxGcs::EntityId> createdSegs;
        if (controlPoints.size() < 2)
            return createdSegs;

        std::vector<QVector2D> sampled;
        if (controlPoints.size() == 2)
        {
            sampled = controlPoints;
        }
        else
        {
            try
            {
                TColgp_Array1OfPnt arr(1, static_cast<Standard_Integer>(controlPoints.size()));
                for (std::size_t i = 0; i < controlPoints.size(); ++i)
                    arr.SetValue(static_cast<Standard_Integer>(i + 1),
                                 gp_Pnt(controlPoints[i].x(), controlPoints[i].y(), 0.0));
                GeomAPI_PointsToBSpline interp(arr);
                if (interp.IsDone())
                {
                    const Handle(Geom_BSplineCurve) crv = interp.Curve();
                    const double u0 = crv->FirstParameter();
                    const double u1 = crv->LastParameter();
                    const int nSamples = std::clamp(static_cast<int>(controlPoints.size()) * 6, 16, 48);
                    sampled.reserve(static_cast<std::size_t>(nSamples + 1));
                    for (int s = 0; s <= nSamples; ++s)
                    {
                        const double u = u0 + (u1 - u0) * (static_cast<double>(s) / nSamples);
                        const gp_Pnt p = crv->Value(u);
                        sampled.emplace_back(static_cast<float>(p.X()), static_cast<float>(p.Y()));
                    }
                }
            }
            catch (...) {}
            if (sampled.size() < 2)
                sampled = controlPoints;
        }

        for (std::size_t i = 0; i + 1 < sampled.size(); ++i)
        {
            if ((sampled[i + 1] - sampled[i]).lengthSquared() > 1.0e-6f)
            {
                createdSegs.push_back(addLineSegment2D(
                    sampled[i].x(), sampled[i].y(),
                    sampled[i + 1].x(), sampled[i + 1].y(), false));
            }
        }
        return createdSegs;
    }

    MxGcs::SolveDiagnosis MxSketchDocument::solveAndDiagnose()
    {
        m_lastDiag = m_solver.solve();
        ++m_geoStamp;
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

    MxGcs::EntityId MxSketchDocument::pickNearestSketchEntity(const QVector3D& rayOrig,
                                                              const QVector3D& rayDir,
                                                              float maxWorldDistMm) const
    {
        // 1. 端点/圆心高优先级拾取
        const MxGcs::EntityId ptHit = pickNearestSketchPoint(rayOrig, rayDir, maxWorldDistMm * 0.80f);
        if (ptHit != 0)
            return ptHit;

        const QVector3D unitDir = rayDir.normalized();
        auto raySegDist = [&](const QVector3D& a, const QVector3D& b) -> float {
            const QVector3D u = unitDir;
            const QVector3D v = b - a;
            const QVector3D w = rayOrig - a;
            const float aDot = QVector3D::dotProduct(u, u);
            const float bDot = QVector3D::dotProduct(u, v);
            const float cDot = QVector3D::dotProduct(v, v);
            const float dDot = QVector3D::dotProduct(u, w);
            const float eDot = QVector3D::dotProduct(v, w);
            const float denom = aDot * cDot - bDot * bDot;
            float sc = 0.0f, tc = 0.0f;
            if (cDot <= 1.0e-9f)
            {
                tc = 0.0f;
                sc = std::max(0.0f, -dDot / std::max(aDot, 1.0e-9f));
            }
            else
            {
                if (denom < 1.0e-7f)
                {
                    tc = 0.0f;
                    sc = std::max(0.0f, -dDot / std::max(aDot, 1.0e-9f));
                }
                else
                {
                    sc = (bDot * eDot - cDot * dDot) / denom;
                    tc = (aDot * eDot - bDot * dDot) / denom;
                    tc = std::clamp(tc, 0.0f, 1.0f);
                    sc = std::max(0.0f, (bDot * tc - dDot) / std::max(aDot, 1.0e-9f));
                }
            }
            const QVector3D diff = w + u * sc - v * tc;
            return diff.length();
        };

        MxGcs::EntityId bestId = 0;
        float bestDist = maxWorldDistMm;

        QVector2D planeUv;
        const bool hasPlaneHit = !m_is3D && m_plane.intersectRay(rayOrig, unitDir, planeUv);

        for (const auto& e : m_solver.entities())
        {
            float dist = 1.0e30f;
            if (e.kind == MxGcs::SketchEntityKind::Line2D && e.subEntities.size() >= 2)
            {
                const QVector3D a = m_plane.toWorld(m_solver.getPoint2D(e.subEntities[0]));
                const QVector3D b = m_plane.toWorld(m_solver.getPoint2D(e.subEntities[1]));
                dist = raySegDist(a, b);
            }
            else if (e.kind == MxGcs::SketchEntityKind::Line3D && e.subEntities.size() >= 2)
            {
                const QVector3D a = m_solver.getPoint3D(e.subEntities[0]);
                const QVector3D b = m_solver.getPoint3D(e.subEntities[1]);
                dist = raySegDist(a, b);
            }
            else if (e.kind == MxGcs::SketchEntityKind::Circle2D && !e.subEntities.empty() && hasPlaneHit)
            {
                const QVector2D c = m_solver.getPoint2D(e.subEntities[0]);
                const float r = static_cast<float>(m_solver.getCircleRadius(e.id));
                dist = std::abs((planeUv - c).length() - r);
            }
            else if (e.kind == MxGcs::SketchEntityKind::Arc2D && e.subEntities.size() >= 3 && hasPlaneHit)
            {
                const QVector2D c = m_solver.getPoint2D(e.subEntities[0]);
                const QVector2D s = m_solver.getPoint2D(e.subEntities[1]) - c;
                const QVector2D t = m_solver.getPoint2D(e.subEntities[2]) - c;
                const float r = static_cast<float>(m_solver.getCircleRadius(e.id));
                float a0 = std::atan2(s.y(), s.x());
                float a1 = std::atan2(t.y(), t.x());
                while (a1 <= a0) a1 += static_cast<float>(2.0 * kPi);
                const QVector2D rel = planeUv - c;
                float ang = std::atan2(rel.y(), rel.x());
                while (ang < a0) ang += static_cast<float>(2.0 * kPi);
                if (ang <= a1)
                    dist = std::abs(rel.length() - r);
            }
            else if (e.kind == MxGcs::SketchEntityKind::Ellipse2D && !e.subEntities.empty() && hasPlaneHit)
            {
                const QVector2D c = m_solver.getPoint2D(e.subEntities[0]);
                const float a = static_cast<float>(m_solver.getEllipseMajorRadius(e.id));
                const float b = static_cast<float>(m_solver.getEllipseMinorRadius(e.id));
                const float rot = static_cast<float>(m_solver.getEllipseAngleRad(e.id));
                const QVector2D d = planeUv - c;
                const float cs = std::cos(-rot), sn = std::sin(-rot);
                const float lu = d.x() * cs - d.y() * sn;
                const float lv = d.x() * sn + d.y() * cs;
                const float normR = std::sqrt((lu * lu) / std::max(a * a, 1e-4f) + (lv * lv) / std::max(b * b, 1e-4f));
                dist = std::abs(normR - 1.0f) * 0.5f * (a + b);
            }

            if (dist < bestDist)
            {
                bestDist = dist;
                bestId = e.id;
            }
        }
        return bestId;
    }

    void MxSketchDocument::buildViewportOverlayLines(std::vector<MxGeo::RenderEdgeVertex>& outLines,
                                                     bool drawSketchGrid,
                                                     const std::vector<MxGcs::EntityId>* selectedEntities,
                                                     float worldUnitsPerPixel) const
    {
        const bool isDarkTheme = (MxFunctions::UiPalette::theme() == MxFunctions::UiPalette::Theme::Dark);

        // 1. 二维草图平面精细坐标网格与局部 U/V 坐标轴
        if (!m_is3D && drawSketchGrid)
        {
            const uint32_t gridMinor = isDarkTheme ? packAbgr(100, 120, 148, 115) : packAbgr(104, 122, 146, 118);
            const uint32_t gridMajor = isDarkTheme ? packAbgr(142, 165, 196, 172) : packAbgr(71, 88, 112, 178);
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
            pushLine(outLines, m_plane.toWorld(QVector2D(-ext, 0)), m_plane.toWorld(QVector2D(ext, 0)),
                     isDarkTheme ? packAbgr(248, 113, 113, 232) : packAbgr(220, 38, 38, 232));
            pushLine(outLines, m_plane.toWorld(QVector2D(0, -ext)), m_plane.toWorld(QVector2D(0, ext)),
                     isDarkTheme ? packAbgr(74, 222, 128, 232) : packAbgr(22, 163, 74, 232));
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

        std::unordered_set<MxGcs::EntityId> selectedSet;
        if (selectedEntities)
            selectedSet.insert(selectedEntities->begin(), selectedEntities->end());

        auto colorForEntity = [&](const MxGcs::GcsEntity& e) -> uint32_t {
            if (selectedSet.count(e.id))
                return isDarkTheme ? packAbgr(250, 204, 21, 255) : packAbgr(217, 119, 6, 255);  // 选中图元：高亮耀金/琥珀
            if (conflictEntitySet.count(e.id))
                return packAbgr(220, 38, 38, 255);  // 过约束冲突：警示红
            if (e.isConstruction)
                return isDarkTheme ? packAbgr(245, 158, 11, 225) : packAbgr(194, 106, 8, 228);  // 构造辅助线：琥珀金
            if (lockedSet.count(e.id))
                return isDarkTheme ? packAbgr(52, 211, 153, 255) : packAbgr(5, 150, 105, 255);  // 完全约束 (DOF=0)：翠绿
            return isDarkTheme ? packAbgr(56, 189, 248, 255) : packAbgr(0, 92, 208, 255);       // 欠约束可拖动：高对比工程钴蓝/天青
        };

        auto pushStyledSeg = [&](const QVector3D& a, const QVector3D& b, uint32_t col, bool dashed) {
            if (!dashed)
            {
                pushLine(outLines, a, b, col);
                return;
            }
            const QVector3D v = b - a;
            const float len = v.length();
            if (len < 1.0e-4f)
                return;
            const float dashLen = std::clamp(worldUnitsPerPixel * 9.0f, 1.8f, 14.0f);
            const float gapLen  = dashLen * 0.62f;
            const float period  = dashLen + gapLen;
            const QVector3D dir = v / len;
            for (float s = 0.0f; s < len; s += period)
            {
                const float ePos = std::min(s + dashLen, len);
                pushLine(outLines, a + dir * s, a + dir * ePos, col);
            }
        };

        // 3. 绘制所有 2D / 3D 草图图元（构造线自动渲染为工程点划/虚线！）
        for (const auto& e : m_solver.entities())
        {
            const uint32_t col = colorForEntity(e);
            switch (e.kind)
            {
            case MxGcs::SketchEntityKind::Point2D:
            {
                const QVector3D wp = m_plane.toWorld(m_solver.getPoint2D(e.id));
                const float s = std::clamp(worldUnitsPerPixel * 4.5f, 1.2f, 8.0f);
                pushLine(outLines, wp - m_plane.xAxis * s, wp + m_plane.xAxis * s, col);
                pushLine(outLines, wp - m_plane.yAxis * s, wp + m_plane.yAxis * s, col);
                break;
            }
            case MxGcs::SketchEntityKind::Point3D:
            {
                const QVector3D wp = m_solver.getPoint3D(e.id);
                const float s = std::clamp(worldUnitsPerPixel * 5.0f, 1.5f, 10.0f);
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
                    pushStyledSeg(a, b, col, e.isConstruction);
                }
                break;
            }
            case MxGcs::SketchEntityKind::Line3D:
            {
                if (e.subEntities.size() >= 2)
                {
                    const QVector3D a = m_solver.getPoint3D(e.subEntities[0]);
                    const QVector3D b = m_solver.getPoint3D(e.subEntities[1]);
                    pushStyledSeg(a, b, col, e.isConstruction);
                }
                break;
            }
            case MxGcs::SketchEntityKind::Circle2D:
            {
                if (!e.subEntities.empty())
                {
                    const QVector2D c = m_solver.getPoint2D(e.subEntities[0]);
                    const float r = static_cast<float>(m_solver.getCircleRadius(e.id));
                    constexpr int kSegs = 160;
                    QVector3D prev = m_plane.toWorld(c + QVector2D(r, 0.0f));
                    for (int i = 1; i <= kSegs; ++i)
                    {
                        const float ang = static_cast<float>(i) * static_cast<float>(2.0 * kPi / kSegs);
                        const QVector3D cur = m_plane.toWorld(c + QVector2D(r * std::cos(ang), r * std::sin(ang)));
                        if (!e.isConstruction || ((i / 2) % 2 == 0))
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
                    constexpr int kSegs = 96;
                    QVector3D prev = m_plane.toWorld(c + QVector2D(r * std::cos(a0), r * std::sin(a0)));
                    for (int i = 1; i <= kSegs; ++i)
                    {
                        const float ang = a0 + (a1 - a0) * (static_cast<float>(i) / kSegs);
                        const QVector3D cur = m_plane.toWorld(c + QVector2D(r * std::cos(ang), r * std::sin(ang)));
                        if (!e.isConstruction || ((i / 2) % 2 == 0))
                            pushLine(outLines, prev, cur, col);
                        prev = cur;
                    }
                }
                break;
            }
            case MxGcs::SketchEntityKind::Ellipse2D:
            {
                if (!e.subEntities.empty())
                {
                    const QVector2D c = m_solver.getPoint2D(e.subEntities[0]);
                    const float a = static_cast<float>(m_solver.getEllipseMajorRadius(e.id));
                    const float b = static_cast<float>(m_solver.getEllipseMinorRadius(e.id));
                    const float rot = static_cast<float>(m_solver.getEllipseAngleRad(e.id));
                    const float cs = std::cos(rot), sn = std::sin(rot);
                    auto evalPt = [&](float t) -> QVector3D {
                        const float lu = a * std::cos(t);
                        const float lv = b * std::sin(t);
                        return m_plane.toWorld(c + QVector2D(lu * cs - lv * sn, lu * sn + lv * cs));
                    };
                    constexpr int kSegs = 144;
                    QVector3D prev = evalPt(0.0f);
                    for (int i = 1; i <= kSegs; ++i)
                    {
                        const float ang = static_cast<float>(i) * static_cast<float>(2.0 * kPi / kSegs);
                        const QVector3D cur = evalPt(ang);
                        if (!e.isConstruction || ((i / 2) % 2 == 0))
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
                            constexpr int kSamples = 96;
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

        // 4. 在画布叠加驱动尺寸界线/双向箭头/矢量数字标签与几何关系徽标
        if (!m_is3D)
        {
            appendSketchAnnotationsToOverlay(*this, outLines, std::max(worldUnitsPerPixel, 0.02f), isDarkTheme);
        }
    }

    MxGeo::BBox3D MxSketchDocument::computeWorldBounds() const
    {
        MxGeo::BBox3D box;
        if (m_solver.entities().empty())
            return box;

        if (!m_is3D)
        {
            for (const auto& e : m_solver.entities())
            {
                if (e.kind == MxGcs::SketchEntityKind::Point2D)
                {
                    box.expand(m_plane.toWorld(m_solver.getPoint2D(e.id)));
                }
                else if ((e.kind == MxGcs::SketchEntityKind::Circle2D || e.kind == MxGcs::SketchEntityKind::Arc2D)
                         && !e.subEntities.empty())
                {
                    const QVector2D c = m_solver.getPoint2D(e.subEntities[0]);
                    const float r = static_cast<float>(m_solver.getCircleRadius(e.id));
                    box.expand(m_plane.toWorld(c + QVector2D( r,  r)));
                    box.expand(m_plane.toWorld(c + QVector2D(-r,  r)));
                    box.expand(m_plane.toWorld(c + QVector2D( r, -r)));
                    box.expand(m_plane.toWorld(c + QVector2D(-r, -r)));
                }
                else if (e.kind == MxGcs::SketchEntityKind::Ellipse2D && !e.subEntities.empty())
                {
                    const QVector2D c = m_solver.getPoint2D(e.subEntities[0]);
                    const float r = static_cast<float>(std::max(m_solver.getEllipseMajorRadius(e.id),
                                                                m_solver.getEllipseMinorRadius(e.id)));
                    box.expand(m_plane.toWorld(c + QVector2D( r,  r)));
                    box.expand(m_plane.toWorld(c + QVector2D(-r,  r)));
                    box.expand(m_plane.toWorld(c + QVector2D( r, -r)));
                    box.expand(m_plane.toWorld(c + QVector2D(-r, -r)));
                }
            }
        }
        else
        {
            for (const auto& e : m_solver.entities())
            {
                if (e.kind == MxGcs::SketchEntityKind::Point3D)
                    box.expand(m_solver.getPoint3D(e.id));
            }
        }

        if (box.isValid())
        {
            const QVector3D pad(2.5f, 2.5f, 2.5f);
            box.expand(box.minPt - pad);
            box.expand(box.maxPt + pad);
        }
        return box;
    }

    void MxSketchDocument::buildFinished3DOverlayLines(std::vector<MxGeo::RenderEdgeVertex>& outLines,
                                                       bool isSelected,
                                                       bool isHovered,
                                                       float worldUnitsPerPixel) const
    {
        if (!m_visible || m_solver.entities().empty())
            return;

        const bool isDarkTheme = (MxFunctions::UiPalette::theme() == MxFunctions::UiPalette::Theme::Dark);
        uint32_t curveCol = isDarkTheme ? packAbgr(56, 189, 248, 242) : packAbgr(11, 108, 214, 244);
        uint32_t constrCol = isDarkTheme ? packAbgr(245, 158, 11, 200) : packAbgr(180, 98, 12, 206);
        if (isSelected)
        {
            curveCol  = isDarkTheme ? packAbgr(250, 204, 21, 255) : packAbgr(234, 118, 0, 255);
            constrCol = isDarkTheme ? packAbgr(251, 191, 36, 230) : packAbgr(217, 119, 6, 232);
        }
        else if (isHovered)
        {
            curveCol  = packAbgr(14, 196, 255, 255);
            constrCol = packAbgr(245, 158, 11, 232);
        }

        std::unordered_set<MxGcs::EntityId> referencedSubPoints;
        for (const auto& e : m_solver.entities())
        {
            if (e.kind != MxGcs::SketchEntityKind::Point2D && e.kind != MxGcs::SketchEntityKind::Point3D)
            {
                for (MxGcs::EntityId subId : e.subEntities)
                    referencedSubPoints.insert(subId);
            }
        }

        auto pushStyledSeg = [&](const QVector3D& a, const QVector3D& b, uint32_t col, bool dashed) {
            if (!dashed)
            {
                pushLine(outLines, a, b, col);
                return;
            }
            const QVector3D v = b - a;
            const float len = v.length();
            if (len < 1.0e-4f)
                return;
            const float dashLen = std::clamp(worldUnitsPerPixel * 9.0f, 1.8f, 14.0f);
            const float gapLen  = dashLen * 0.62f;
            const float period  = dashLen + gapLen;
            const QVector3D dir = v / len;
            for (float s = 0.0f; s < len; s += period)
            {
                const float ePos = std::min(s + dashLen, len);
                pushLine(outLines, a + dir * s, a + dir * ePos, col);
            }
        };

        if (isSelected && !m_is3D)
        {
            const float axLen = std::clamp(worldUnitsPerPixel * 22.0f, 6.0f, 36.0f);
            const uint32_t axU = packAbgr(239, 68, 68, 220);
            const uint32_t axV = packAbgr(34, 197, 94, 220);
            pushLine(outLines, m_plane.origin, m_plane.origin + m_plane.xAxis * axLen, axU);
            pushLine(outLines, m_plane.origin, m_plane.origin + m_plane.yAxis * axLen, axV);
        }

        for (const auto& e : m_solver.entities())
        {
            const uint32_t col = e.isConstruction ? constrCol : curveCol;
            switch (e.kind)
            {
            case MxGcs::SketchEntityKind::Point2D:
            {
                if (referencedSubPoints.count(e.id) == 0)
                {
                    const QVector3D wp = m_plane.toWorld(m_solver.getPoint2D(e.id));
                    const float s = std::clamp(worldUnitsPerPixel * 4.5f, 1.2f, 8.0f);
                    pushLine(outLines, wp - m_plane.xAxis * s, wp + m_plane.xAxis * s, col);
                    pushLine(outLines, wp - m_plane.yAxis * s, wp + m_plane.yAxis * s, col);
                }
                break;
            }
            case MxGcs::SketchEntityKind::Point3D:
            {
                if (referencedSubPoints.count(e.id) == 0)
                {
                    const QVector3D wp = m_solver.getPoint3D(e.id);
                    const float s = std::clamp(worldUnitsPerPixel * 5.0f, 1.5f, 10.0f);
                    pushLine(outLines, wp - QVector3D(s, 0, 0), wp + QVector3D(s, 0, 0), col);
                    pushLine(outLines, wp - QVector3D(0, s, 0), wp + QVector3D(0, s, 0), col);
                    pushLine(outLines, wp - QVector3D(0, 0, s), wp + QVector3D(0, 0, s), col);
                }
                break;
            }
            case MxGcs::SketchEntityKind::Line2D:
            {
                if (e.subEntities.size() >= 2)
                {
                    const QVector3D a = m_plane.toWorld(m_solver.getPoint2D(e.subEntities[0]));
                    const QVector3D b = m_plane.toWorld(m_solver.getPoint2D(e.subEntities[1]));
                    pushStyledSeg(a, b, col, e.isConstruction);
                }
                break;
            }
            case MxGcs::SketchEntityKind::Line3D:
            {
                if (e.subEntities.size() >= 2)
                {
                    const QVector3D a = m_solver.getPoint3D(e.subEntities[0]);
                    const QVector3D b = m_solver.getPoint3D(e.subEntities[1]);
                    pushStyledSeg(a, b, col, e.isConstruction);
                }
                break;
            }
            case MxGcs::SketchEntityKind::Circle2D:
            {
                if (!e.subEntities.empty())
                {
                    const QVector2D c = m_solver.getPoint2D(e.subEntities[0]);
                    const float r = static_cast<float>(m_solver.getCircleRadius(e.id));
                    constexpr int kSegs = 160;
                    QVector3D prev = m_plane.toWorld(c + QVector2D(r, 0.0f));
                    for (int i = 1; i <= kSegs; ++i)
                    {
                        const float ang = static_cast<float>(i) * static_cast<float>(2.0 * kPi / kSegs);
                        const QVector3D cur = m_plane.toWorld(c + QVector2D(r * std::cos(ang), r * std::sin(ang)));
                        if (!e.isConstruction || ((i / 2) % 2 == 0))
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
                    constexpr int kSegs = 96;
                    QVector3D prev = m_plane.toWorld(c + QVector2D(r * std::cos(a0), r * std::sin(a0)));
                    for (int i = 1; i <= kSegs; ++i)
                    {
                        const float ang = a0 + (a1 - a0) * (static_cast<float>(i) / kSegs);
                        const QVector3D cur = m_plane.toWorld(c + QVector2D(r * std::cos(ang), r * std::sin(ang)));
                        if (!e.isConstruction || ((i / 2) % 2 == 0))
                            pushLine(outLines, prev, cur, col);
                        prev = cur;
                    }
                }
                break;
            }
            case MxGcs::SketchEntityKind::Ellipse2D:
            {
                if (!e.subEntities.empty())
                {
                    const QVector2D c = m_solver.getPoint2D(e.subEntities[0]);
                    const float a = static_cast<float>(m_solver.getEllipseMajorRadius(e.id));
                    const float b = static_cast<float>(m_solver.getEllipseMinorRadius(e.id));
                    const float rot = static_cast<float>(m_solver.getEllipseAngleRad(e.id));
                    const float cs = std::cos(rot), sn = std::sin(rot);
                    auto evalPt = [&](float t) -> QVector3D {
                        const float lu = a * std::cos(t);
                        const float lv = b * std::sin(t);
                        return m_plane.toWorld(c + QVector2D(lu * cs - lv * sn, lu * sn + lv * cs));
                    };
                    constexpr int kSegs = 144;
                    QVector3D prev = evalPt(0.0f);
                    for (int i = 1; i <= kSegs; ++i)
                    {
                        const float ang = static_cast<float>(i) * static_cast<float>(2.0 * kPi / kSegs);
                        const QVector3D cur = evalPt(ang);
                        if (!e.isConstruction || ((i / 2) % 2 == 0))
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
                            constexpr int kSamples = 96;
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
            outError = QStringLiteral("三维空间草图请使用管道扫掠特征。");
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
                else if (e.kind == MxGcs::SketchEntityKind::Ellipse2D && !e.subEntities.empty())
                {
                    const QVector3D wc = m_plane.toWorld(m_solver.getPoint2D(e.subEntities[0]));
                    double majR = m_solver.getEllipseMajorRadius(e.id);
                    double minR = m_solver.getEllipseMinorRadius(e.id);
                    double rot  = m_solver.getEllipseAngleRad(e.id);
                    if (minR > majR)
                    {
                        std::swap(majR, minR);
                        rot += 0.5 * kPi;
                    }
                    if (majR > 1.0e-3 && minR > 1.0e-3)
                    {
                        const QVector3D majDir = (m_plane.xAxis * float(std::cos(rot)) + m_plane.yAxis * float(std::sin(rot))).normalized();
                        const gp_Elips elips(gp_Ax2(toGpPnt(wc), planeNrm, toGpDir(majDir)), majR, minR);
                        closedWires.push_back(BRepBuilderAPI_MakeWire(BRepBuilderAPI_MakeEdge(elips).Edge()).Wire());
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

        // 计算每个闭合 Wire 的平面单环面与样本点，精确区分多外轮廓岛屿与嵌套内孔环（偶层为外岛屿，奇层为内孔）！
        struct WireWithFace
        {
            TopoDS_Wire wire;
            TopoDS_Face singleFace;
            gp_Pnt samplePt;
            double area = 0.0;
        };
        std::vector<WireWithFace> sortedWires;
        for (const TopoDS_Wire& w : closedWires)
        {
            try
            {
                BRepBuilderAPI_MakeFace mf(w, true);
                if (mf.IsDone())
                {
                    GProp_GProps sp;
                    BRepGProp::SurfaceProperties(mf.Face(), sp);
                    gp_Pnt sPt = sp.CentreOfMass();
                    TopExp_Explorer expV(w, TopAbs_VERTEX);
                    if (expV.More())
                        sPt = BRep_Tool::Pnt(TopoDS::Vertex(expV.Current()));
                    sortedWires.push_back({w, mf.Face(), sPt, std::abs(sp.Mass())});
                }
            }
            catch (...) {}
        }

        if (sortedWires.empty())
        {
            outError = QStringLiteral("草图闭合环无法构造平面截面。");
            return TopoDS_Shape();
        }

        std::sort(sortedWires.begin(), sortedWires.end(), [](const WireWithFace& a, const WireWithFace& b) {
            return a.area > b.area;
        });

        try
        {
            const std::size_t nw = sortedWires.size();
            std::vector<int> parentIdx(nw, -1);
            std::vector<int> depth(nw, 0);

            for (std::size_t i = 0; i < nw; ++i)
            {
                for (int j = static_cast<int>(i) - 1; j >= 0; --j)
                {
                    BRepClass_FaceClassifier cls(sortedWires[static_cast<std::size_t>(j)].singleFace,
                                                 sortedWires[i].samplePt, 1.0e-3);
                    if (cls.State() == TopAbs_IN)
                    {
                        parentIdx[i] = j;
                        depth[i] = depth[static_cast<std::size_t>(j)] + 1;
                        break;
                    }
                }
            }

            std::vector<TopoDS_Face> builtIslands;
            for (std::size_t i = 0; i < nw; ++i)
            {
                if (depth[i] % 2 != 0)
                    continue; // 奇数层为内孔，挂入其直接父外环
                BRepBuilderAPI_MakeFace faceBuilder(sortedWires[i].wire, true);
                for (std::size_t k = i + 1; k < nw; ++k)
                {
                    if (parentIdx[k] == static_cast<int>(i) && (depth[k] % 2 == 1))
                        faceBuilder.Add(sortedWires[k].wire);
                }
                if (faceBuilder.IsDone())
                {
                    Handle(ShapeFix_Face) fixer = new ShapeFix_Face(faceBuilder.Face());
                    fixer->FixOrientation();
                    fixer->Perform();
                    if (!fixer->Face().IsNull())
                        builtIslands.push_back(fixer->Face());
                }
            }

            if (builtIslands.empty())
            {
                outError = QStringLiteral("草图外轮廓与内孔环组合截面构造失败。");
                return TopoDS_Shape();
            }
            if (builtIslands.size() == 1)
                return builtIslands.front();

            TopoDS_Compound comp;
            BRep_Builder bb;
            bb.MakeCompound(comp);
            for (const TopoDS_Face& f : builtIslands)
                bb.Add(comp, f);
            return comp;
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
                outError = QStringLiteral("OCCT 旋转特征求解失败，请确保截面不自交穿过旋转轴。");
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
                outError = QStringLiteral("OCCT 三维扫掠外管求解失败，请适当增大拐角弯曲半径。");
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
            stateStr = QStringLiteral("完全约束 · 自由度 0");
            break;
        case MxGcs::SolveStatus::UnderConstrained:
            stateStr = QStringLiteral("欠约束 · 剩余自由度 %1").arg(m_lastDiag.remainingDofs);
            break;
        case MxGcs::SolveStatus::OverConstrained:
            stateStr = QStringLiteral("过约束冲突 · 冲突约束数 %1").arg(m_lastDiag.conflictingConstraints.size());
            break;
        case MxGcs::SolveStatus::FailedToConverge:
            stateStr = QStringLiteral("求解未收敛 · 残差 %1").arg(m_lastDiag.maxResidualNorm, 0, 'e', 2);
            break;
        }
        return QStringLiteral("%1 · %2 | 图元=%3, 约束=%4 | %5 | 残差=%6")
            .arg(m_name, m_is3D ? QStringLiteral("3D空间草图") : QStringLiteral("2D平面草图"))
            .arg(m_solver.entities().size())
            .arg(m_solver.constraints().size())
            .arg(stateStr)
            .arg(m_lastDiag.maxResidualNorm, 0, 'e', 2);
    }

    bool MxSketchDocument::setPlaneFromDatumObject(const MxGeo::DatumObject& datum)
    {
        if (m_is3D || datum.kind != MxGeo::DatumKind::Plane)
            return false;
        m_plane.origin = datum.originWorld;
        m_plane.normal = datum.normalOrAxis.lengthSquared() > 1e-8f
            ? datum.normalOrAxis.normalized() : QVector3D(0.0f, 0.0f, 1.0f);
        m_plane.xAxis = datum.xAxis.lengthSquared() > 1e-8f
            ? datum.xAxis.normalized() : QVector3D(1.0f, 0.0f, 0.0f);
        m_plane.yAxis = QVector3D::crossProduct(m_plane.normal, m_plane.xAxis).normalized();
        ++m_geoStamp;
        return true;
    }

    TopoDS_Shape MxSketchDocument::buildCurveWireWorld(QString& outError) const
    {
        try
        {
            if (m_is3D)
            {
                for (const auto& e : m_solver.entities())
                {
                    if (e.kind == MxGcs::SketchEntityKind::Spline3D && e.subEntities.size() >= 2)
                    {
                        TColgp_Array1OfPnt arr(1, static_cast<Standard_Integer>(e.subEntities.size()));
                        for (std::size_t i = 0; i < e.subEntities.size(); ++i)
                            arr.SetValue(static_cast<Standard_Integer>(i + 1), toGpPnt(m_solver.getPoint3D(e.subEntities[i])));
                        GeomAPI_PointsToBSpline interp(arr);
                        if (interp.IsDone())
                            return BRepBuilderAPI_MakeWire(BRepBuilderAPI_MakeEdge(interp.Curve()).Edge()).Wire();
                    }
                }

                BRepBuilderAPI_MakeWire mw;
                TopTools_ListOfShape edges;
                for (const auto& e : m_solver.entities())
                {
                    if (e.kind == MxGcs::SketchEntityKind::Line3D && !e.isConstruction && e.subEntities.size() >= 2)
                    {
                        const QVector3D a = m_solver.getPoint3D(e.subEntities[0]);
                        const QVector3D b = m_solver.getPoint3D(e.subEntities[1]);
                        if ((b - a).length() > 1.0e-3f)
                            edges.Append(BRepBuilderAPI_MakeEdge(toGpPnt(a), toGpPnt(b)).Edge());
                    }
                }
                if (!edges.IsEmpty())
                {
                    mw.Add(edges);
                    if (mw.IsDone())
                        return mw.Wire();
                }
                outError = QStringLiteral("三维空间草图中不含有效的非构造曲线。");
                return TopoDS_Shape();
            }

            Handle(TopTools_HSequenceOfShape) rawEdges = new TopTools_HSequenceOfShape();
            const gp_Dir planeNrm = toGpDir(m_plane.normal);
            const gp_Dir planeX   = toGpDir(m_plane.xAxis);

            for (const auto& e : m_solver.entities())
            {
                if (e.isConstruction)
                    continue;
                if (e.kind == MxGcs::SketchEntityKind::Line2D && e.subEntities.size() >= 2)
                {
                    const QVector3D a = m_plane.toWorld(m_solver.getPoint2D(e.subEntities[0]));
                    const QVector3D b = m_plane.toWorld(m_solver.getPoint2D(e.subEntities[1]));
                    if ((b - a).length() > 1.0e-3f)
                        rawEdges->Append(BRepBuilderAPI_MakeEdge(toGpPnt(a), toGpPnt(b)).Edge());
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
                    GC_MakeArcOfCircle mkArc(
                        toGpPnt(m_plane.toWorld(s)),
                        toGpPnt(m_plane.toWorld(c + QVector2D(r * std::cos(aMid), r * std::sin(aMid)))),
                        toGpPnt(m_plane.toWorld(t)));
                    if (mkArc.IsDone())
                        rawEdges->Append(BRepBuilderAPI_MakeEdge(mkArc.Value()).Edge());
                }
                else if (e.kind == MxGcs::SketchEntityKind::Circle2D && !e.subEntities.empty())
                {
                    const QVector3D wc = m_plane.toWorld(m_solver.getPoint2D(e.subEntities[0]));
                    const double r = m_solver.getCircleRadius(e.id);
                    if (r > 1.0e-3)
                        return BRepBuilderAPI_MakeWire(
                            BRepBuilderAPI_MakeEdge(gp_Circ(gp_Ax2(toGpPnt(wc), planeNrm, planeX), r)).Edge()).Wire();
                }
                else if (e.kind == MxGcs::SketchEntityKind::Ellipse2D && !e.subEntities.empty())
                {
                    const QVector3D wc = m_plane.toWorld(m_solver.getPoint2D(e.subEntities[0]));
                    double majR = m_solver.getEllipseMajorRadius(e.id);
                    double minR = m_solver.getEllipseMinorRadius(e.id);
                    double rot  = m_solver.getEllipseAngleRad(e.id);
                    if (minR > majR) { std::swap(majR, minR); rot += 0.5 * kPi; }
                    if (majR > 1.0e-3 && minR > 1.0e-3)
                    {
                        const QVector3D majDir = (m_plane.xAxis * float(std::cos(rot)) + m_plane.yAxis * float(std::sin(rot))).normalized();
                        return BRepBuilderAPI_MakeWire(
                            BRepBuilderAPI_MakeEdge(gp_Elips(gp_Ax2(toGpPnt(wc), planeNrm, toGpDir(majDir)), majR, minR)).Edge()).Wire();
                    }
                }
            }

            if (rawEdges->IsEmpty())
            {
                outError = QStringLiteral("草图中不含有效的轮廓线或曲线段。");
                return TopoDS_Shape();
            }

            Handle(TopTools_HSequenceOfShape) connectedWires = new TopTools_HSequenceOfShape();
            ShapeAnalysis_FreeBounds::ConnectEdgesToWires(rawEdges, 1.0e-2, Standard_False, connectedWires);
            if (!connectedWires->IsEmpty())
                return connectedWires->Value(1);

            outError = QStringLiteral("草图曲线连接成 Wire 失败。");
            return TopoDS_Shape();
        }
        catch (...)
        {
            outError = QStringLiteral("草图线框提取异常。");
            return TopoDS_Shape();
        }
    }
} // namespace MxSketch
