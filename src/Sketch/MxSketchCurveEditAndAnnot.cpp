#include "Sketch/MxSketchDocument.h"
#include "UiPalette.h"

#include <BRepAdaptor_Curve.hxx>
#include <BRepMesh_IncrementalMesh.hxx>
#include <BRep_Tool.hxx>
#include <GCPnts_QuasiUniformDeflection.hxx>
#include <Poly_Triangulation.hxx>
#include <TopExp.hxx>
#include <TopExp_Explorer.hxx>
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopoDS.hxx>
#include <TopoDS_Edge.hxx>
#include <TopoDS_Face.hxx>
#include <gp_Circ.hxx>
#include <gp_Pnt.hxx>
#include <gp_Trsf.hxx>

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <unordered_set>

namespace MxSketch
{
    namespace
    {
        constexpr double kPi = 3.14159265358979323846;
        constexpr double kTwoPi = 2.0 * kPi;

        uint32_t packAbgrCol(uint8_t r, uint8_t g, uint8_t b, uint8_t a = 255)
        {
            return (static_cast<uint32_t>(a) << 24)
                 | (static_cast<uint32_t>(b) << 16)
                 | (static_cast<uint32_t>(g) << 8)
                 | static_cast<uint32_t>(r);
        }

        void pushSeg3D(std::vector<MxGeo::RenderEdgeVertex>& out,
                       const QVector3D& a,
                       const QVector3D& b,
                       uint32_t col)
        {
            const float len = (b - a).length();
            if (len < 1.0e-5f)
                return;
            out.push_back({a.x(), a.y(), a.z(), col, 0.0f, 0.0f});
            out.push_back({b.x(), b.y(), b.z(), col, len,  0.0f});
        }

        void pushSeg2D(std::vector<MxGeo::RenderEdgeVertex>& out,
                       const SketchPlane& pl,
                       const QVector2D& a,
                       const QVector2D& b,
                       uint32_t col)
        {
            pushSeg3D(out, pl.toWorld(a), pl.toWorld(b), col);
        }

        double normAngle0To2Pi(double a)
        {
            double r = std::fmod(a, kTwoPi);
            if (r < 0.0)
                r += kTwoPi;
            return r;
        }

        bool angleInCcwArc(double testAng, double startAng, double endAng, double tol = 1.0e-4)
        {
            double a0 = normAngle0To2Pi(startAng);
            double a1 = normAngle0To2Pi(endAng);
            while (a1 <= a0 + 1.0e-7)
                a1 += kTwoPi;
            double t = normAngle0To2Pi(testAng);
            while (t < a0 - tol)
                t += kTwoPi;
            return (t >= a0 - tol) && (t <= a1 + tol);
        }

        bool solveCircumcircle2D(const QVector2D& p1,
                                 const QVector2D& p2,
                                 const QVector2D& p3,
                                 QVector2D& outCenter,
                                 double& outRadius)
        {
            const double x1 = p1.x(), y1 = p1.y();
            const double x2 = p2.x(), y2 = p2.y();
            const double x3 = p3.x(), y3 = p3.y();
            const double d = 2.0 * (x1 * (y2 - y3) + x2 * (y3 - y1) + x3 * (y1 - y2));
            if (std::abs(d) < 1.0e-6)
                return false;
            const double s1 = x1 * x1 + y1 * y1;
            const double s2 = x2 * x2 + y2 * y2;
            const double s3 = x3 * x3 + y3 * y3;
            const double ux = (s1 * (y2 - y3) + s2 * (y3 - y1) + s3 * (y1 - y2)) / d;
            const double uy = (s1 * (x3 - x2) + s2 * (x1 - x3) + s3 * (x2 - x1)) / d;
            outCenter = QVector2D(float(ux), float(uy));
            outRadius = std::hypot(x1 - ux, y1 - uy);
            return outRadius > 1.0e-3 && outRadius < 1.0e6;
        }

        bool intersectInfiniteLines2D(const QVector2D& a1,
                                      const QVector2D& a2,
                                      const QVector2D& b1,
                                      const QVector2D& b2,
                                      QVector2D& outPt,
                                      double* outTa = nullptr,
                                      double* outTb = nullptr)
        {
            const double dax = a2.x() - a1.x(), day = a2.y() - a1.y();
            const double dbx = b2.x() - b1.x(), dby = b2.y() - b1.y();
            const double denom = dax * dby - day * dbx;
            if (std::abs(denom) < 1.0e-8)
                return false;
            const double wx = b1.x() - a1.x(), wy = b1.y() - a1.y();
            const double ta = (wx * dby - wy * dbx) / denom;
            const double tb = (wx * day - wy * dax) / denom;
            outPt = QVector2D(float(a1.x() + ta * dax), float(a1.y() + ta * day));
            if (outTa) *outTa = ta;
            if (outTb) *outTb = tb;
            return true;
        }

        // 求无限直线 P(t) = L1 + t*(L2 - L1) 与圆 (C, R) 的交点参数 t
        int intersectLineCircleParams(const QVector2D& l1,
                                      const QVector2D& l2,
                                      const QVector2D& c,
                                      double r,
                                      double outT[2])
        {
            const double dx = l2.x() - l1.x(), dy = l2.y() - l1.y();
            const double fx = l1.x() - c.x(),  fy = l1.y() - c.y();
            const double a = dx * dx + dy * dy;
            if (a < 1.0e-10)
                return 0;
            const double b = 2.0 * (fx * dx + fy * dy);
            const double cc = fx * fx + fy * fy - r * r;
            const double disc = b * b - 4.0 * a * cc;
            if (disc < -1.0e-7)
                return 0;
            if (disc <= 1.0e-7)
            {
                outT[0] = -b / (2.0 * a);
                return 1;
            }
            const double sq = std::sqrt(std::max(0.0, disc));
            outT[0] = (-b - sq) / (2.0 * a);
            outT[1] = (-b + sq) / (2.0 * a);
            return 2;
        }

        int intersectTwoCircles(const QVector2D& c1, double r1,
                                const QVector2D& c2, double r2,
                                QVector2D outPts[2])
        {
            const double dx = c2.x() - c1.x(), dy = c2.y() - c1.y();
            const double d = std::hypot(dx, dy);
            if (d < 1.0e-7 || d > r1 + r2 + 1.0e-5 || d < std::abs(r1 - r2) - 1.0e-5)
                return 0;
            const double a = (r1 * r1 - r2 * r2 + d * d) / (2.0 * d);
            const double h2 = r1 * r1 - a * a;
            const double xm = c1.x() + a * (dx / d);
            const double ym = c1.y() + a * (dy / d);
            if (h2 <= 1.0e-8)
            {
                outPts[0] = QVector2D(float(xm), float(ym));
                return 1;
            }
            const double h = std::sqrt(std::max(0.0, h2));
            const double rx = -dy * (h / d);
            const double ry =  dx * (h / d);
            outPts[0] = QVector2D(float(xm + rx), float(ym + ry));
            outPts[1] = QVector2D(float(xm - rx), float(ym - ry));
            return 2;
        }

        // 求任意两条草图二维图元的真实有限区间交点
        void computeEntityPairIntersections(const MxGcs::MxGcsSolver& solver,
                                            const MxGcs::GcsEntity& eA,
                                            const MxGcs::GcsEntity& eB,
                                            std::vector<QVector2D>& outHits)
        {
            auto isCircleLike = [](const MxGcs::GcsEntity& e) {
                return e.kind == MxGcs::SketchEntityKind::Circle2D || e.kind == MxGcs::SketchEntityKind::Arc2D;
            };
            auto pointOnArcOrCircle = [&](const MxGcs::GcsEntity& e, const QVector2D& pt) -> bool {
                if (e.kind == MxGcs::SketchEntityKind::Circle2D)
                    return true;
                if (e.kind == MxGcs::SketchEntityKind::Arc2D && e.subEntities.size() >= 3)
                {
                    const QVector2D c = solver.getPoint2D(e.subEntities[0]);
                    const QVector2D s = solver.getPoint2D(e.subEntities[1]) - c;
                    const QVector2D t = solver.getPoint2D(e.subEntities[2]) - c;
                    const double ang = std::atan2(pt.y() - c.y(), pt.x() - c.x());
                    return angleInCcwArc(ang, std::atan2(s.y(), s.x()), std::atan2(t.y(), t.x()), 1.0e-3);
                }
                return false;
            };

            if (eA.kind == MxGcs::SketchEntityKind::Line2D && eB.kind == MxGcs::SketchEntityKind::Line2D)
            {
                if (eA.subEntities.size() < 2 || eB.subEntities.size() < 2) return;
                const QVector2D a1 = solver.getPoint2D(eA.subEntities[0]);
                const QVector2D a2 = solver.getPoint2D(eA.subEntities[1]);
                const QVector2D b1 = solver.getPoint2D(eB.subEntities[0]);
                const QVector2D b2 = solver.getPoint2D(eB.subEntities[1]);
                QVector2D ip;
                double ta = 0.0, tb = 0.0;
                if (intersectInfiniteLines2D(a1, a2, b1, b2, ip, &ta, &tb))
                {
                    if (ta >= -1.0e-4 && ta <= 1.0001 && tb >= -1.0e-4 && tb <= 1.0001)
                        outHits.push_back(ip);
                }
            }
            else if (eA.kind == MxGcs::SketchEntityKind::Line2D && isCircleLike(eB))
            {
                if (eA.subEntities.size() < 2 || eB.subEntities.empty()) return;
                const QVector2D a1 = solver.getPoint2D(eA.subEntities[0]);
                const QVector2D a2 = solver.getPoint2D(eA.subEntities[1]);
                const QVector2D c  = solver.getPoint2D(eB.subEntities[0]);
                const double r = solver.getCircleRadius(eB.id);
                double ts[2]{};
                const int n = intersectLineCircleParams(a1, a2, c, r, ts);
                for (int i = 0; i < n; ++i)
                {
                    if (ts[i] >= -1.0e-4 && ts[i] <= 1.0001)
                    {
                        const QVector2D ip = a1 + (a2 - a1) * float(ts[i]);
                        if (pointOnArcOrCircle(eB, ip))
                            outHits.push_back(ip);
                    }
                }
            }
            else if (isCircleLike(eA) && eB.kind == MxGcs::SketchEntityKind::Line2D)
            {
                computeEntityPairIntersections(solver, eB, eA, outHits);
            }
            else if (isCircleLike(eA) && isCircleLike(eB))
            {
                if (eA.subEntities.empty() || eB.subEntities.empty()) return;
                const QVector2D c1 = solver.getPoint2D(eA.subEntities[0]);
                const QVector2D c2 = solver.getPoint2D(eB.subEntities[0]);
                const double r1 = solver.getCircleRadius(eA.id);
                const double r2 = solver.getCircleRadius(eB.id);
                QVector2D ips[2];
                const int n = intersectTwoCircles(c1, r1, c2, r2, ips);
                for (int i = 0; i < n; ++i)
                {
                    if (pointOnArcOrCircle(eA, ips[i]) && pointOnArcOrCircle(eB, ips[i]))
                        outHits.push_back(ips[i]);
                }
            }
        }

        // 清晰工程矢量笔画字库（支持 0..9 . - R Ø ° H V T ⊥ ∥ = ◎ M S F C）
        void drawVectorGlyph2D(std::vector<MxGeo::RenderEdgeVertex>& outLines,
                               const SketchPlane& pl,
                               const QVector2D& origin, // 字符左下角
                               const QVector2D& rightDir,
                               const QVector2D& upDir,
                               float w,
                               float h,
                               QChar ch,
                               uint32_t col)
        {
            auto pt = [&](float nx, float ny) -> QVector2D {
                return origin + rightDir * (nx * w) + upDir * (ny * h);
            };
            auto seg = [&](float x0, float y0, float x1, float y1) {
                pushSeg2D(outLines, pl, pt(x0, y0), pt(x1, y1), col);
            };

            const ushort u = ch.unicode();
            switch (u)
            {
            case '0': seg(0.15f,0.05f, 0.85f,0.05f); seg(0.85f,0.05f, 0.85f,0.95f); seg(0.85f,0.95f, 0.15f,0.95f); seg(0.15f,0.95f, 0.15f,0.05f); break;
            case '1': seg(0.30f,0.78f, 0.55f,0.95f); seg(0.55f,0.95f, 0.55f,0.05f); seg(0.25f,0.05f, 0.82f,0.05f); break;
            case '2': seg(0.15f,0.78f, 0.30f,0.95f); seg(0.30f,0.95f, 0.78f,0.95f); seg(0.78f,0.95f, 0.88f,0.75f); seg(0.88f,0.75f, 0.15f,0.05f); seg(0.15f,0.05f, 0.88f,0.05f); break;
            case '3': seg(0.18f,0.95f, 0.85f,0.95f); seg(0.85f,0.95f, 0.85f,0.52f); seg(0.30f,0.52f, 0.85f,0.52f); seg(0.85f,0.52f, 0.85f,0.05f); seg(0.18f,0.05f, 0.85f,0.05f); break;
            case '4': seg(0.72f,0.05f, 0.72f,0.95f); seg(0.72f,0.95f, 0.12f,0.34f); seg(0.12f,0.34f, 0.92f,0.34f); break;
            case '5': seg(0.85f,0.95f, 0.18f,0.95f); seg(0.18f,0.95f, 0.18f,0.54f); seg(0.18f,0.54f, 0.82f,0.54f); seg(0.82f,0.54f, 0.85f,0.05f); seg(0.85f,0.05f, 0.16f,0.05f); break;
            case '6': seg(0.82f,0.95f, 0.16f,0.95f); seg(0.16f,0.95f, 0.16f,0.05f); seg(0.16f,0.05f, 0.85f,0.05f); seg(0.85f,0.05f, 0.85f,0.50f); seg(0.85f,0.50f, 0.16f,0.50f); break;
            case '7': seg(0.15f,0.95f, 0.88f,0.95f); seg(0.88f,0.95f, 0.36f,0.05f); break;
            case '8': seg(0.16f,0.05f, 0.84f,0.05f); seg(0.84f,0.05f, 0.84f,0.95f); seg(0.84f,0.95f, 0.16f,0.95f); seg(0.16f,0.95f, 0.16f,0.05f); seg(0.16f,0.50f, 0.84f,0.50f); break;
            case '9': seg(0.84f,0.50f, 0.16f,0.50f); seg(0.16f,0.50f, 0.16f,0.95f); seg(0.16f,0.95f, 0.84f,0.95f); seg(0.84f,0.95f, 0.84f,0.05f); seg(0.84f,0.05f, 0.20f,0.05f); break;
            case '.': seg(0.42f,0.04f, 0.58f,0.04f); seg(0.58f,0.04f, 0.58f,0.16f); seg(0.58f,0.16f, 0.42f,0.16f); seg(0.42f,0.16f, 0.42f,0.04f); break;
            case '-': seg(0.18f,0.50f, 0.82f,0.50f); break;
            case '=': seg(0.15f,0.34f, 0.85f,0.34f); seg(0.15f,0.66f, 0.85f,0.66f); break;
            case 'R':
                seg(0.15f,0.05f, 0.15f,0.95f); seg(0.15f,0.95f, 0.78f,0.95f);
                seg(0.78f,0.95f, 0.86f,0.72f); seg(0.86f,0.72f, 0.78f,0.52f);
                seg(0.78f,0.52f, 0.15f,0.52f); seg(0.50f,0.52f, 0.88f,0.05f);
                break;
            case 0x00D8: // 'Ø'
            case 0x03A6: // 'Φ'
            case 'D':
                seg(0.20f,0.18f, 0.80f,0.18f); seg(0.80f,0.18f, 0.80f,0.82f);
                seg(0.80f,0.82f, 0.20f,0.82f); seg(0.20f,0.82f, 0.20f,0.18f);
                seg(0.10f,0.05f, 0.90f,0.95f);
                break;
            case 0x00B0: // '°'
                seg(0.25f,0.68f, 0.65f,0.68f); seg(0.65f,0.68f, 0.65f,0.95f);
                seg(0.65f,0.95f, 0.25f,0.95f); seg(0.25f,0.95f, 0.25f,0.68f);
                break;
            case 'H': seg(0.18f,0.08f, 0.18f,0.92f); seg(0.82f,0.08f, 0.82f,0.92f); seg(0.18f,0.50f, 0.82f,0.50f); break;
            case 'V': seg(0.15f,0.92f, 0.50f,0.08f); seg(0.50f,0.08f, 0.85f,0.92f); break;
            case 'T': seg(0.12f,0.90f, 0.88f,0.90f); seg(0.50f,0.08f, 0.50f,0.90f); break;
            case 'M': seg(0.12f,0.08f, 0.12f,0.92f); seg(0.12f,0.92f, 0.50f,0.42f); seg(0.50f,0.42f, 0.88f,0.92f); seg(0.88f,0.92f, 0.88f,0.08f); break;
            case 'S': seg(0.84f,0.88f, 0.20f,0.88f); seg(0.20f,0.88f, 0.20f,0.52f); seg(0.20f,0.52f, 0.84f,0.52f); seg(0.84f,0.52f, 0.84f,0.10f); seg(0.84f,0.10f, 0.18f,0.10f); break;
            case 'F': seg(0.18f,0.08f, 0.18f,0.92f); seg(0.18f,0.92f, 0.84f,0.92f); seg(0.18f,0.52f, 0.72f,0.52f); break;
            case 'C': seg(0.84f,0.88f, 0.20f,0.88f); seg(0.20f,0.88f, 0.20f,0.12f); seg(0.20f,0.12f, 0.84f,0.12f); break;
            case 0x22A5: // '⊥' 垂直符号
                seg(0.12f,0.12f, 0.88f,0.12f); seg(0.50f,0.12f, 0.50f,0.90f);
                break;
            case 0x2225: // '∥' 平行符号
                seg(0.24f,0.10f, 0.44f,0.90f); seg(0.56f,0.10f, 0.76f,0.90f);
                break;
            case 0x25CE: // '◎' 同心符号
                seg(0.12f,0.12f, 0.88f,0.12f); seg(0.88f,0.12f, 0.88f,0.88f); seg(0.88f,0.88f, 0.12f,0.88f); seg(0.12f,0.88f, 0.12f,0.12f);
                seg(0.36f,0.36f, 0.64f,0.36f); seg(0.64f,0.36f, 0.64f,0.64f); seg(0.64f,0.64f, 0.36f,0.64f); seg(0.36f,0.64f, 0.36f,0.36f);
                break;
            default:
                break;
            }
        }

        void drawVectorStringCentered2D(std::vector<MxGeo::RenderEdgeVertex>& outLines,
                                        const SketchPlane& pl,
                                        const QVector2D& centerUv,
                                        float charHeightWorld,
                                        const QString& text,
                                        uint32_t textCol,
                                        bool drawPillBorder = false,
                                        uint32_t borderCol = 0)
        {
            if (text.isEmpty())
                return;
            const QVector2D rightDir(1.0f, 0.0f);
            const QVector2D upDir(0.0f, 1.0f);
            const float cw = charHeightWorld * 0.62f;
            const float gap = charHeightWorld * 0.18f;
            const float totalW = text.size() * cw + std::max(0, text.size() - 1) * gap;
            QVector2D cur = centerUv - rightDir * (0.5f * totalW) - upDir * (0.5f * charHeightWorld);

            if (drawPillBorder)
            {
                const float padX = charHeightWorld * 0.36f;
                const float padY = charHeightWorld * 0.28f;
                const QVector2D p0 = centerUv - rightDir * (0.5f * totalW + padX) - upDir * (0.5f * charHeightWorld + padY);
                const QVector2D p1 = centerUv + rightDir * (0.5f * totalW + padX) - upDir * (0.5f * charHeightWorld + padY);
                const QVector2D p2 = centerUv + rightDir * (0.5f * totalW + padX) + upDir * (0.5f * charHeightWorld + padY);
                const QVector2D p3 = centerUv - rightDir * (0.5f * totalW + padX) + upDir * (0.5f * charHeightWorld + padY);
                const uint32_t bc = (borderCol != 0) ? borderCol : textCol;
                pushSeg2D(outLines, pl, p0, p1, bc);
                pushSeg2D(outLines, pl, p1, p2, bc);
                pushSeg2D(outLines, pl, p2, p3, bc);
                pushSeg2D(outLines, pl, p3, p0, bc);
            }

            for (int i = 0; i < text.size(); ++i)
            {
                drawVectorGlyph2D(outLines, pl, cur, rightDir, upDir, cw, charHeightWorld, text.at(i), textCol);
                cur += rightDir * (cw + gap);
            }
        }

        void drawArrowhead2D(std::vector<MxGeo::RenderEdgeVertex>& outLines,
                             const SketchPlane& pl,
                             const QVector2D& tip,
                             const QVector2D& intoTipDir,
                             float arrowLen,
                             uint32_t col)
        {
            if (intoTipDir.lengthSquared() < 1.0e-8f)
                return;
            const QVector2D u = intoTipDir.normalized();
            const QVector2D n(-u.y(), u.x());
            const QVector2D w1 = tip - u * arrowLen + n * (arrowLen * 0.34f);
            const QVector2D w2 = tip - u * arrowLen - n * (arrowLen * 0.34f);
            pushSeg2D(outLines, pl, tip, w1, col);
            pushSeg2D(outLines, pl, tip, w2, col);
            pushSeg2D(outLines, pl, w1,  w2, col);
        }
    } // namespace

    // =========================================================================
    // 1. 高级二维轮廓构造器（三点圆、三点圆弧、相切圆弧、长圆直槽口、正多边形）
    // =========================================================================
    MxGcs::EntityId MxSketchDocument::addCircleBy3Points2D(const QVector2D& p1,
                                                           const QVector2D& p2,
                                                           const QVector2D& p3,
                                                           bool construction)
    {
        QVector2D center;
        double radius = 0.0;
        if (!solveCircumcircle2D(p1, p2, p3, center, radius))
            return 0;
        return addCircle2D(center.x(), center.y(), radius, construction);
    }

    MxGcs::EntityId MxSketchDocument::addArcBy3Points2D(const QVector2D& pStart,
                                                        const QVector2D& pOnArc,
                                                        const QVector2D& pEnd,
                                                        bool construction)
    {
        QVector2D center;
        double radius = 0.0;
        if (!solveCircumcircle2D(pStart, pOnArc, pEnd, center, radius))
            return addLineSegment2D(pStart.x(), pStart.y(), pEnd.x(), pEnd.y(), construction);

        const double aS = std::atan2(pStart.y() - center.y(), pStart.x() - center.x());
        const double aM = std::atan2(pOnArc.y() - center.y(), pOnArc.x() - center.x());
        const double aE = std::atan2(pEnd.y()   - center.y(), pEnd.x()   - center.x());

        const MxGcs::EntityId cId = findOrAddPoint2D(center.x(), center.y(), 0.5, false);
        const MxGcs::EntityId sId = findOrAddPoint2D(pStart.x(), pStart.y(), 1.2, false);
        const MxGcs::EntityId eId = findOrAddPoint2D(pEnd.x(),   pEnd.y(),   1.2, false);
        ++m_geoStamp;
        if (angleInCcwArc(aM, aS, aE))
            return m_solver.addArc2D(cId, sId, eId, radius, construction);
        return m_solver.addArc2D(cId, eId, sId, radius, construction);
    }

    MxGcs::EntityId MxSketchDocument::addTangentArcFromEndpoint2D(const QVector2D& startUv,
                                                                  const QVector2D& startTangentDir,
                                                                  const QVector2D& endUv,
                                                                  bool construction)
    {
        const QVector2D chord = endUv - startUv;
        if (chord.length() < 0.2f || startTangentDir.lengthSquared() < 1.0e-8f)
            return 0;
        const QVector2D t = startTangentDir.normalized();
        const QVector2D n(-t.y(), t.x());
        const double denom = 2.0 * (chord.x() * n.x() + chord.y() * n.y());
        if (std::abs(denom) < 1.0e-3)
            return addLineSegment2D(startUv.x(), startUv.y(), endUv.x(), endUv.y(), construction);

        const double signedR = double(chord.lengthSquared()) / denom;
        const double r = std::abs(signedR);
        const QVector2D center = startUv + n * float(signedR);

        const QVector2D r0 = startUv - center;
        const double crossZ = r0.x() * t.y() - r0.y() * t.x();
        const MxGcs::EntityId cId = m_solver.addPoint2D(center.x(), center.y(), false);
        const MxGcs::EntityId sId = findOrAddPoint2D(startUv.x(), startUv.y(), 1.2, false);
        const MxGcs::EntityId eId = findOrAddPoint2D(endUv.x(),   endUv.y(),   1.2, false);
        ++m_geoStamp;
        return (crossZ >= 0.0)
            ? m_solver.addArc2D(cId, sId, eId, r, construction)
            : m_solver.addArc2D(cId, eId, sId, r, construction);
    }

    SlotEntities MxSketchDocument::addStraightSlot2D(const QVector2D& centerA,
                                                     const QVector2D& centerB,
                                                     double widthMm,
                                                     bool construction)
    {
        SlotEntities slot;
        const double r = 0.5 * std::max(0.4, std::abs(widthMm));
        const QVector2D delta = centerB - centerA;
        if (delta.length() < 0.2f)
        {
            slot.arcA = addCircle2D(centerA.x(), centerA.y(), r, construction);
            return slot;
        }

        const QVector2D dir = delta.normalized();
        const QVector2D nrm(-dir.y(), dir.x());

        const QVector2D aTop = centerA + nrm * float(r);
        const QVector2D aBot = centerA - nrm * float(r);
        const QVector2D bTop = centerB + nrm * float(r);
        const QVector2D bBot = centerB - nrm * float(r);

        slot.centerA  = m_solver.addPoint2D(centerA.x(), centerA.y(), false);
        slot.centerB  = m_solver.addPoint2D(centerB.x(), centerB.y(), false);
        slot.axisLine = m_solver.addLine2D(slot.centerA, slot.centerB, true);

        const MxGcs::EntityId pATop = m_solver.addPoint2D(aTop.x(), aTop.y(), false);
        const MxGcs::EntityId pABot = m_solver.addPoint2D(aBot.x(), aBot.y(), false);
        const MxGcs::EntityId pBTop = m_solver.addPoint2D(bTop.x(), bTop.y(), false);
        const MxGcs::EntityId pBBot = m_solver.addPoint2D(bBot.x(), bBot.y(), false);

        slot.sideLine1 = m_solver.addLine2D(pBTop, pATop, construction);
        slot.sideLine2 = m_solver.addLine2D(pABot, pBBot, construction);
        // CCW 左半圆：aTop -> aBot；CCW 右半圆：bBot -> bTop
        slot.arcA = m_solver.addArc2D(slot.centerA, pATop, pABot, r, construction);
        slot.arcB = m_solver.addArc2D(slot.centerB, pBBot, pBTop, r, construction);

        // 四处切线相切 + 两端圆弧等半径 + 圆弧端点半径一致 (共9个线性无关方程，14变量-9方程=5自由度：位置x,y、倾角θ、槽长L、槽宽2R，侧边平行已由几何内蕴，不再重复注入平行方程以免雅可比秩亏)
        m_solver.addTangent(slot.sideLine1, slot.arcA);
        m_solver.addTangent(slot.sideLine2, slot.arcA);
        m_solver.addTangent(slot.sideLine1, slot.arcB);
        m_solver.addTangent(slot.sideLine2, slot.arcB);
        m_solver.addEqual(slot.arcA, slot.arcB);

        ++m_geoStamp;
        return slot;
    }

    std::vector<MxGcs::EntityId> MxSketchDocument::addRegularPolygon2D(const QVector2D& centerUv,
                                                                       double radiusMm,
                                                                       int numSides,
                                                                       double rotationRad,
                                                                       bool inscribed,
                                                                       bool construction)
    {
        std::vector<MxGcs::EntityId> edgeIds;
        const int n = std::clamp(numSides, 3, 24);
        const double r = std::max(0.5, std::abs(radiusMm));
        const double vertexR = inscribed ? r : (r / std::cos(kPi / n));

        findOrAddPoint2D(centerUv.x(), centerUv.y(), 0.8, false);
        std::vector<MxGcs::EntityId> ptIds;
        ptIds.reserve(static_cast<std::size_t>(n));
        for (int i = 0; i < n; ++i)
        {
            const double ang = rotationRad + kTwoPi * (static_cast<double>(i) / n);
            ptIds.push_back(m_solver.addPoint2D(
                centerUv.x() + vertexR * std::cos(ang),
                centerUv.y() + vertexR * std::sin(ang),
                false));
        }
        for (int i = 0; i < n; ++i)
        {
            edgeIds.push_back(m_solver.addLine2D(
                ptIds[static_cast<std::size_t>(i)],
                ptIds[static_cast<std::size_t>((i + 1) % n)],
                construction));
        }
        for (int i = 1; i < n; ++i)
            m_solver.addEqual(edgeIds[0], edgeIds[static_cast<std::size_t>(i)]);

        ++m_geoStamp;
        return edgeIds;
    }

    // =========================================================================
    // 2. 二维曲线编辑（删除、构造线切换、快速修剪、快速延伸、二维倒圆/倒角、偏置、镜像、阵列、三维边投影）
    // =========================================================================
    bool MxSketchDocument::deleteSketchEntity(MxGcs::EntityId entityId)
    {
        if (!m_solver.removeEntity(entityId))
            return false;
        solveAndDiagnose();
        return true;
    }

    bool MxSketchDocument::toggleEntityConstruction(MxGcs::EntityId entityId)
    {
        if (!m_solver.toggleEntityConstruction(entityId))
            return false;
        ++m_geoStamp;
        return true;
    }

    bool MxSketchDocument::quickTrimAt2D(const QVector2D& clickUv, double pickTolMm)
    {
        if (m_is3D)
            return false;

        // 查找离 clickUv 最近的非点曲线图元
        MxGcs::EntityId bestCurveId = 0;
        double bestDist = pickTolMm;
        for (const auto& e : m_solver.entities())
        {
            if (e.kind == MxGcs::SketchEntityKind::Line2D && e.subEntities.size() >= 2)
            {
                const QVector2D a = m_solver.getPoint2D(e.subEntities[0]);
                const QVector2D b = m_solver.getPoint2D(e.subEntities[1]);
                const QVector2D ab = b - a;
                const double len2 = std::max(double(ab.lengthSquared()), 1.0e-9);
                const double t = std::clamp(double(QVector2D::dotProduct(clickUv - a, ab)) / len2, 0.0, 1.0);
                const double d = (clickUv - (a + ab * float(t))).length();
                if (d < bestDist) { bestDist = d; bestCurveId = e.id; }
            }
            else if (e.kind == MxGcs::SketchEntityKind::Circle2D && !e.subEntities.empty())
            {
                const QVector2D c = m_solver.getPoint2D(e.subEntities[0]);
                const double r = m_solver.getCircleRadius(e.id);
                const double d = std::abs((clickUv - c).length() - r);
                if (d < bestDist) { bestDist = d; bestCurveId = e.id; }
            }
            else if (e.kind == MxGcs::SketchEntityKind::Arc2D && e.subEntities.size() >= 3)
            {
                const QVector2D c = m_solver.getPoint2D(e.subEntities[0]);
                const QVector2D s = m_solver.getPoint2D(e.subEntities[1]) - c;
                const QVector2D t = m_solver.getPoint2D(e.subEntities[2]) - c;
                const double r = m_solver.getCircleRadius(e.id);
                const double ang = std::atan2(clickUv.y() - c.y(), clickUv.x() - c.x());
                if (angleInCcwArc(ang, std::atan2(s.y(), s.x()), std::atan2(t.y(), t.x())))
                {
                    const double d = std::abs((clickUv - c).length() - r);
                    if (d < bestDist) { bestDist = d; bestCurveId = e.id; }
                }
            }
            else if (e.kind == MxGcs::SketchEntityKind::Ellipse2D && !e.subEntities.empty())
            {
                const QVector2D c = m_solver.getPoint2D(e.subEntities[0]);
                const double a = m_solver.getEllipseMajorRadius(e.id);
                const double b = m_solver.getEllipseMinorRadius(e.id);
                const double d = std::abs((clickUv - c).length() - 0.5 * (a + b));
                if (d < bestDist) { bestDist = d; bestCurveId = e.id; }
            }
        }

        const MxGcs::GcsEntity* targetPtr = m_solver.entity(bestCurveId);
        if (!targetPtr)
            return false;
        const MxGcs::GcsEntity target = *targetPtr;

        std::vector<QVector2D> rawHits;
        for (const auto& other : m_solver.entities())
        {
            if (other.id == target.id)
                continue;
            computeEntityPairIntersections(m_solver, target, other, rawHits);
        }

        if (target.kind == MxGcs::SketchEntityKind::Line2D && target.subEntities.size() >= 2)
        {
            const QVector2D a = m_solver.getPoint2D(target.subEntities[0]);
            const QVector2D b = m_solver.getPoint2D(target.subEntities[1]);
            const QVector2D ab = b - a;
            const double len2 = std::max(double(ab.lengthSquared()), 1.0e-9);
            const double tClick = std::clamp(double(QVector2D::dotProduct(clickUv - a, ab)) / len2, 0.0, 1.0);

            std::vector<double> cuts = {0.0, 1.0};
            for (const QVector2D& hp : rawHits)
            {
                const double th = double(QVector2D::dotProduct(hp - a, ab)) / len2;
                if (th > 1.0e-3 && th < 1.0 - 1.0e-3)
                    cuts.push_back(th);
            }
            std::sort(cuts.begin(), cuts.end());
            cuts.erase(std::unique(cuts.begin(), cuts.end(), [](double x, double y) { return std::abs(x - y) < 1.0e-3; }), cuts.end());

            if (cuts.size() <= 2)
                return deleteSketchEntity(target.id);

            double tLo = 0.0, tHi = 1.0;
            for (std::size_t i = 0; i + 1 < cuts.size(); ++i)
            {
                if (tClick >= cuts[i] - 1.0e-5 && tClick <= cuts[i + 1] + 1.0e-5)
                {
                    tLo = cuts[i];
                    tHi = cuts[i + 1];
                    break;
                }
            }
            m_solver.removeEntity(target.id);
            if (tLo > 1.0e-3)
            {
                const QVector2D pCut = a + ab * float(tLo);
                addLineSegment2D(a.x(), a.y(), pCut.x(), pCut.y(), target.isConstruction);
            }
            if (tHi < 1.0 - 1.0e-3)
            {
                const QVector2D pCut = a + ab * float(tHi);
                addLineSegment2D(pCut.x(), pCut.y(), b.x(), b.y(), target.isConstruction);
            }
            solveAndDiagnose();
            return true;
        }

        if (target.kind == MxGcs::SketchEntityKind::Circle2D && !target.subEntities.empty())
        {
            const QVector2D c = m_solver.getPoint2D(target.subEntities[0]);
            const double r = m_solver.getCircleRadius(target.id);
            std::vector<double> angs;
            for (const QVector2D& hp : rawHits)
                angs.push_back(normAngle0To2Pi(std::atan2(hp.y() - c.y(), hp.x() - c.x())));
            std::sort(angs.begin(), angs.end());
            angs.erase(std::unique(angs.begin(), angs.end(), [](double x, double y) { return std::abs(x - y) < 1.0e-3; }), angs.end());
            if (angs.size() >= 2 && (kTwoPi - angs.back() + angs.front()) < 1.0e-3)
                angs.pop_back();

            if (angs.size() < 2)
                return deleteSketchEntity(target.id);

            const double angClick = normAngle0To2Pi(std::atan2(clickUv.y() - c.y(), clickUv.x() - c.x()));
            std::size_t sector = angs.size() - 1;
            for (std::size_t i = 0; i + 1 < angs.size(); ++i)
            {
                if (angClick >= angs[i] && angClick <= angs[i + 1])
                {
                    sector = i;
                    break;
                }
            }
            const double keepStartRad = angs[(sector + 1) % angs.size()];
            double keepEndRad = angs[sector];
            while (keepEndRad <= keepStartRad + 1.0e-4)
                keepEndRad += kTwoPi;

            m_solver.removeEntity(target.id);
            addArc2D(c.x(), c.y(), r, keepStartRad * 180.0 / kPi, keepEndRad * 180.0 / kPi, target.isConstruction);
            solveAndDiagnose();
            return true;
        }

        if (target.kind == MxGcs::SketchEntityKind::Arc2D && target.subEntities.size() >= 3)
        {
            const QVector2D c = m_solver.getPoint2D(target.subEntities[0]);
            const QVector2D s = m_solver.getPoint2D(target.subEntities[1]) - c;
            const QVector2D t = m_solver.getPoint2D(target.subEntities[2]) - c;
            const double r = m_solver.getCircleRadius(target.id);
            const double a0 = normAngle0To2Pi(std::atan2(s.y(), s.x()));
            double a1 = normAngle0To2Pi(std::atan2(t.y(), t.x()));
            while (a1 <= a0 + 1.0e-6) a1 += kTwoPi;

            auto toArcSpan = [&](double rawAng) {
                double u = normAngle0To2Pi(rawAng);
                while (u < a0 - 1.0e-5) u += kTwoPi;
                return u;
            };

            std::vector<double> cuts = {a0, a1};
            for (const QVector2D& hp : rawHits)
            {
                const double ah = toArcSpan(std::atan2(hp.y() - c.y(), hp.x() - c.x()));
                if (ah > a0 + 1.0e-3 && ah < a1 - 1.0e-3)
                    cuts.push_back(ah);
            }
            std::sort(cuts.begin(), cuts.end());
            cuts.erase(std::unique(cuts.begin(), cuts.end(), [](double x, double y) { return std::abs(x - y) < 1.0e-3; }), cuts.end());
            if (cuts.size() <= 2)
                return deleteSketchEntity(target.id);

            const double aClick = std::clamp(toArcSpan(std::atan2(clickUv.y() - c.y(), clickUv.x() - c.x())), a0, a1);
            double aLo = a0, aHi = a1;
            for (std::size_t i = 0; i + 1 < cuts.size(); ++i)
            {
                if (aClick >= cuts[i] - 1.0e-5 && aClick <= cuts[i + 1] + 1.0e-5)
                {
                    aLo = cuts[i];
                    aHi = cuts[i + 1];
                    break;
                }
            }
            m_solver.removeEntity(target.id);
            if (aLo > a0 + 1.0e-3)
                addArc2D(c.x(), c.y(), r, a0 * 180.0 / kPi, aLo * 180.0 / kPi, target.isConstruction);
            if (aHi < a1 - 1.0e-3)
                addArc2D(c.x(), c.y(), r, aHi * 180.0 / kPi, a1 * 180.0 / kPi, target.isConstruction);
            solveAndDiagnose();
            return true;
        }

        return deleteSketchEntity(target.id);
    }

    bool MxSketchDocument::quickExtendAt2D(const QVector2D& clickUv, double pickTolMm)
    {
        if (m_is3D)
            return false;

        MxGcs::EntityId bestLineId = 0;
        double bestDist = pickTolMm;
        for (const auto& e : m_solver.entities())
        {
            if (e.kind == MxGcs::SketchEntityKind::Line2D && e.subEntities.size() >= 2)
            {
                const QVector2D a = m_solver.getPoint2D(e.subEntities[0]);
                const QVector2D b = m_solver.getPoint2D(e.subEntities[1]);
                const QVector2D ab = b - a;
                const double len2 = std::max(double(ab.lengthSquared()), 1.0e-9);
                const double t = std::clamp(double(QVector2D::dotProduct(clickUv - a, ab)) / len2, 0.0, 1.0);
                const double d = (clickUv - (a + ab * float(t))).length();
                if (d < bestDist) { bestDist = d; bestLineId = e.id; }
            }
        }
        const MxGcs::GcsEntity* lineEnt = m_solver.entity(bestLineId);
        if (!lineEnt || lineEnt->subEntities.size() < 2)
            return false;

        const MxGcs::EntityId id0 = lineEnt->subEntities[0];
        const MxGcs::EntityId id1 = lineEnt->subEntities[1];
        const QVector2D p0 = m_solver.getPoint2D(id0);
        const QVector2D p1 = m_solver.getPoint2D(id1);
        const bool extendEnd1 = ((clickUv - p1).lengthSquared() <= (clickUv - p0).lengthSquared());
        const QVector2D farPt  = extendEnd1 ? p0 : p1;
        const QVector2D nearPt = extendEnd1 ? p1 : p0;
        const MxGcs::EntityId movePtId = extendEnd1 ? id1 : id0;

        double bestT = 1.0e30;
        QVector2D bestHitPt;
        for (const auto& other : m_solver.entities())
        {
            if (other.id == bestLineId)
                continue;
            if (other.kind == MxGcs::SketchEntityKind::Line2D && other.subEntities.size() >= 2)
            {
                const QVector2D b1 = m_solver.getPoint2D(other.subEntities[0]);
                const QVector2D b2 = m_solver.getPoint2D(other.subEntities[1]);
                QVector2D ip;
                double ta = 0.0, tb = 0.0;
                if (intersectInfiniteLines2D(farPt, nearPt, b1, b2, ip, &ta, &tb))
                {
                    if (ta > 1.001 && tb >= -0.05 && tb <= 1.05 && ta < bestT)
                    {
                        bestT = ta;
                        bestHitPt = ip;
                    }
                }
            }
            else if ((other.kind == MxGcs::SketchEntityKind::Circle2D || other.kind == MxGcs::SketchEntityKind::Arc2D)
                     && !other.subEntities.empty())
            {
                const QVector2D c = m_solver.getPoint2D(other.subEntities[0]);
                const double r = m_solver.getCircleRadius(other.id);
                double ts[2]{};
                const int n = intersectLineCircleParams(farPt, nearPt, c, r, ts);
                for (int i = 0; i < n; ++i)
                {
                    if (ts[i] > 1.001 && ts[i] < bestT)
                    {
                        const QVector2D ip = farPt + (nearPt - farPt) * float(ts[i]);
                        bestT = ts[i];
                        bestHitPt = ip;
                    }
                }
            }
        }

        if (bestT >= 1.0e20)
            return false;

        if (const MxGcs::GcsEntity* pe = m_solver.entity(movePtId); pe && pe->params.size() >= 2)
        {
            m_solver.setParameterValue(pe->params[0], bestHitPt.x());
            m_solver.setParameterValue(pe->params[1], bestHitPt.y());
            solveAndDiagnose();
            return true;
        }
        return false;
    }

    bool MxSketchDocument::makeCorner2D(MxGcs::EntityId lineAId,
                                        const QVector2D& keepClickAUv,
                                        MxGcs::EntityId lineBId,
                                        const QVector2D& keepClickBUv,
                                        QString* outError)
    {
        if (m_is3D || lineAId == 0 || lineBId == 0 || lineAId == lineBId)
        {
            if (outError) *outError = QStringLiteral("制作拐角需要依次选择两条不同的二维直线。");
            return false;
        }
        const MxGcs::GcsEntity* eA = m_solver.entity(lineAId);
        const MxGcs::GcsEntity* eB = m_solver.entity(lineBId);
        if (!eA || !eB || eA->kind != MxGcs::SketchEntityKind::Line2D || eB->kind != MxGcs::SketchEntityKind::Line2D
            || eA->subEntities.size() < 2 || eB->subEntities.size() < 2)
        {
            if (outError) *outError = QStringLiteral("制作拐角仅支持两条直线段求交修剪/延伸。");
            return false;
        }

        const QVector2D a0 = m_solver.getPoint2D(eA->subEntities[0]);
        const QVector2D a1 = m_solver.getPoint2D(eA->subEntities[1]);
        const QVector2D b0 = m_solver.getPoint2D(eB->subEntities[0]);
        const QVector2D b1 = m_solver.getPoint2D(eB->subEntities[1]);

        QVector2D corner;
        double ta = 0.0, tb = 0.0;
        if (!intersectInfiniteLines2D(a0, a1, b0, b1, corner, &ta, &tb))
        {
            if (outError) *outError = QStringLiteral("所选两条直线平行或共线，无法求交制作拐角。");
            return false;
        }

        const QVector2D da = a1 - a0;
        const QVector2D db = b1 - b0;
        const double lenA2 = std::max(double(da.lengthSquared()), 1.0e-8);
        const double lenB2 = std::max(double(db.lengthSquared()), 1.0e-8);
        const double tClickA = double(QVector2D::dotProduct(keepClickAUv - a0, da)) / lenA2;
        const double tClickB = double(QVector2D::dotProduct(keepClickBUv - b0, db)) / lenB2;

        bool keepA0 = (std::abs(tClickA - ta) > 1.0e-3)
            ? (tClickA < ta)
            : ((a0 - corner).lengthSquared() >= (a1 - corner).lengthSquared());
        bool keepB0 = (std::abs(tClickB - tb) > 1.0e-3)
            ? (tClickB < tb)
            : ((b0 - corner).lengthSquared() >= (b1 - corner).lengthSquared());

        const QVector2D keepPosA = keepA0 ? a0 : a1;
        const QVector2D keepPosB = keepB0 ? b0 : b1;
        if ((keepPosA - corner).length() < 1.0e-3f || (keepPosB - corner).length() < 1.0e-3f)
        {
            if (outError) *outError = QStringLiteral("所选保留侧与交点重合，请点击需要保留的线段一侧。");
            return false;
        }

        const MxGcs::EntityId keepPtAId = keepA0 ? eA->subEntities[0] : eA->subEntities[1];
        const MxGcs::EntityId keepPtBId = keepB0 ? eB->subEntities[0] : eB->subEntities[1];
        const bool constrA = eA->isConstruction;
        const bool constrB = eB->isConstruction;
        const QVector2D uA = (keepPosA - corner).normalized();
        const QVector2D uB = (keepPosB - corner).normalized();

        m_solver.removeEntity(lineAId);
        m_solver.removeEntity(lineBId);

        const MxGcs::EntityId cornerPtId = findOrAddPoint2D(corner.x(), corner.y(), 0.35, false);
        const MxGcs::EntityId newLineA = m_solver.addLine2D(keepPtAId, cornerPtId, constrA);
        const MxGcs::EntityId newLineB = m_solver.addLine2D(cornerPtId, keepPtBId, constrB);

        if (std::abs(uA.y()) < 1.0e-3f)      m_solver.addHorizontal2D(newLineA);
        else if (std::abs(uA.x()) < 1.0e-3f) m_solver.addVertical2D(newLineA);
        if (std::abs(uB.y()) < 1.0e-3f)      m_solver.addHorizontal2D(newLineB);
        else if (std::abs(uB.x()) < 1.0e-3f) m_solver.addVertical2D(newLineB);

        solveAndDiagnose();
        return true;
    }

    bool MxSketchDocument::makeCornerAtPoint2D(const QVector2D& clickUv, double pickTolMm, QString* outError)
    {
        MxGcs::EntityId bestA = 0, bestB = 0;
        QVector2D keepA, keepB;
        double bestDist = pickTolMm;

        std::vector<const MxGcs::GcsEntity*> lines;
        for (const auto& e : m_solver.entities())
            if (e.kind == MxGcs::SketchEntityKind::Line2D && e.subEntities.size() >= 2 && !e.isConstruction)
                lines.push_back(&e);

        for (std::size_t i = 0; i < lines.size(); ++i)
        {
            for (std::size_t j = i + 1; j < lines.size(); ++j)
            {
                const QVector2D a0 = m_solver.getPoint2D(lines[i]->subEntities[0]);
                const QVector2D a1 = m_solver.getPoint2D(lines[i]->subEntities[1]);
                const QVector2D b0 = m_solver.getPoint2D(lines[j]->subEntities[0]);
                const QVector2D b1 = m_solver.getPoint2D(lines[j]->subEntities[1]);
                QVector2D ip;
                if (intersectInfiniteLines2D(a0, a1, b0, b1, ip))
                {
                    const double d = (ip - clickUv).length();
                    if (d < bestDist)
                    {
                        bestDist = d;
                        bestA = lines[i]->id;
                        bestB = lines[j]->id;
                        keepA = ((a0 - ip).lengthSquared() >= (a1 - ip).lengthSquared()) ? a0 : a1;
                        keepB = ((b0 - ip).lengthSquared() >= (b1 - ip).lengthSquared()) ? b0 : b1;
                    }
                }
            }
        }
        if (bestA == 0 || bestB == 0)
        {
            if (outError) *outError = QStringLiteral("请依次点击需要制作拐角的两条直线的保留侧。");
            return false;
        }
        return makeCorner2D(bestA, keepA, bestB, keepB, outError);
    }

    MxGcs::EntityId MxSketchDocument::pickNearestCircleRim2D(const QVector3D& rayOrig,
                                                             const QVector3D& rayDir,
                                                             float maxWorldDistMm,
                                                             QVector2D* outPlaneUv) const
    {
        if (m_is3D)
            return 0;
        QVector2D planeUv;
        if (!m_plane.intersectRay(rayOrig, rayDir.normalized(), planeUv))
            return 0;
        if (outPlaneUv)
            *outPlaneUv = planeUv;

        MxGcs::EntityId bestId = 0;
        float bestDist = maxWorldDistMm;
        for (const auto& e : m_solver.entities())
        {
            if (e.kind == MxGcs::SketchEntityKind::Circle2D && !e.subEntities.empty())
            {
                const QVector2D c = m_solver.getPoint2D(e.subEntities[0]);
                const float r = static_cast<float>(m_solver.getCircleRadius(e.id));
                const float d = std::abs((planeUv - c).length() - r);
                if (d < bestDist)
                {
                    bestDist = d;
                    bestId = e.id;
                }
            }
            else if (e.kind == MxGcs::SketchEntityKind::Arc2D && e.subEntities.size() >= 3)
            {
                const QVector2D c = m_solver.getPoint2D(e.subEntities[0]);
                const QVector2D s = m_solver.getPoint2D(e.subEntities[1]) - c;
                const QVector2D t = m_solver.getPoint2D(e.subEntities[2]) - c;
                const float r = static_cast<float>(m_solver.getCircleRadius(e.id));
                if (angleInCcwArc(std::atan2(planeUv.y() - c.y(), planeUv.x() - c.x()),
                                  std::atan2(s.y(), s.x()), std::atan2(t.y(), t.x())))
                {
                    const float d = std::abs((planeUv - c).length() - r);
                    if (d < bestDist)
                    {
                        bestDist = d;
                        bestId = e.id;
                    }
                }
            }
        }
        return bestId;
    }

    MxGcs::ConstraintId MxSketchDocument::attachCircleDimension2D(MxGcs::EntityId circleOrArcId,
                                                                  bool asDiameter,
                                                                  bool isAutoPreview)
    {
        const auto* e = m_solver.entity(circleOrArcId);
        if (!e || (e->kind != MxGcs::SketchEntityKind::Circle2D && e->kind != MxGcs::SketchEntityKind::Arc2D))
            return 0;
        const double r = m_solver.getCircleRadius(circleOrArcId);
        if (r <= 1.0e-4)
            return 0;
        const double val = asDiameter ? (2.0 * r) : r;
        const MxGcs::ConstraintId cid = m_solver.addRadius(circleOrArcId, val, asDiameter, isAutoPreview);
        ++m_geoStamp;
        return cid;
    }

    void MxSketchDocument::attachRectangleDimensions2D(const RectangleEntities& rect,
                                                       double widthMm,
                                                       double heightMm,
                                                       bool isAutoPreview)
    {
        if (rect.p0 == 0 || rect.p1 == 0 || rect.p2 == 0 || widthMm <= 0.1 || heightMm <= 0.1)
            return;
        const MxGcs::ConstraintId cw = m_solver.addDistance(rect.p0, rect.p1, widthMm, 1, isAutoPreview);
        const MxGcs::ConstraintId ch = m_solver.addDistance(rect.p1, rect.p2, heightMm, 2, isAutoPreview);
        m_solver.setConstraintLabelOffset(cw, 0.0, -std::clamp(heightMm * 0.24, 7.5, 22.0));
        m_solver.setConstraintLabelOffset(ch, std::clamp(widthMm * 0.22, 8.5, 24.0), 0.0);
        ++m_geoStamp;
    }

    MxGcs::ConstraintId MxSketchDocument::attachLineLengthDimension2D(MxGcs::EntityId lineId,
                                                                      int orthoAxis,
                                                                      bool isAutoPreview)
    {
        const auto* e = m_solver.entity(lineId);
        if (!e || e->kind != MxGcs::SketchEntityKind::Line2D || e->subEntities.size() < 2)
            return 0;
        const QVector2D p0 = m_solver.getPoint2D(e->subEntities[0]);
        const QVector2D p1 = m_solver.getPoint2D(e->subEntities[1]);
        const int axisMode = (orthoAxis == 0) ? 1 : ((orthoAxis == 1) ? 2 : 0);
        double val = double((p1 - p0).length());
        if (axisMode == 1)      val = std::abs(double(p1.x() - p0.x()));
        else if (axisMode == 2) val = std::abs(double(p1.y() - p0.y()));
        if (val <= 0.1)
            return 0;
        const MxGcs::ConstraintId cid = m_solver.addDistance(e->subEntities[0], e->subEntities[1], val, axisMode, isAutoPreview);
        ++m_geoStamp;
        return cid;
    }

    void MxSketchDocument::attachSlotDimensions2D(const SlotEntities& slot,
                                                  double axisLenMm,
                                                  double widthMm,
                                                  bool isAutoPreview)
    {
        if (slot.centerA != 0 && slot.centerB != 0 && axisLenMm > 0.2)
            m_solver.addDistance(slot.centerA, slot.centerB, axisLenMm, 0, isAutoPreview);
        if (slot.arcA != 0 && widthMm > 0.2)
            m_solver.addRadius(slot.arcA, 0.5 * widthMm, false, isAutoPreview);
        ++m_geoStamp;
    }

    MxGcs::ConstraintId MxSketchDocument::createRapidDimension2D(MxGcs::EntityId entityA,
                                                                 MxGcs::EntityId entityB,
                                                                 const QVector2D& placementUv,
                                                                 int forcedMode,
                                                                 bool isAutoPreview)
    {
        if (m_is3D || entityA == 0)
            return 0;
        const auto* eA = m_solver.entity(entityA);
        if (!eA)
            return 0;

        auto resolveRepresentativePoint = [&](const MxGcs::GcsEntity* e, MxGcs::EntityId& outPtId, QVector2D& outUv) -> bool {
            if (!e) return false;
            if (e->kind == MxGcs::SketchEntityKind::Point2D)
            {
                outPtId = e->id;
                outUv = m_solver.getPoint2D(e->id);
                return true;
            }
            if ((e->kind == MxGcs::SketchEntityKind::Circle2D || e->kind == MxGcs::SketchEntityKind::Arc2D) && !e->subEntities.empty())
            {
                outPtId = e->subEntities[0];
                outUv = m_solver.getPoint2D(outPtId);
                return true;
            }
            return false;
        };

        auto inferAxisModeFromPlacement = [&](const QVector2D& pA, const QVector2D& pB) -> int {
            if (forcedMode == 0 || forcedMode == 1 || forcedMode == 2)
                return forcedMode;
            const float dx = std::abs(pB.x() - pA.x());
            const float dy = std::abs(pB.y() - pA.y());
            if (dy < 0.35f && dx > 0.35f) return 1;
            if (dx < 0.35f && dy > 0.35f) return 2;
            const float minX = std::min(pA.x(), pB.x()), maxX = std::max(pA.x(), pB.x());
            const float minY = std::min(pA.y(), pB.y()), maxY = std::max(pA.y(), pB.y());
            const bool inSpanX = (placementUv.x() >= minX - 2.0f && placementUv.x() <= maxX + 2.0f);
            const bool inSpanY = (placementUv.y() >= minY - 2.0f && placementUv.y() <= maxY + 2.0f);
            const bool outY    = (placementUv.y() < minY - 3.0f || placementUv.y() > maxY + 3.0f);
            const bool outX    = (placementUv.x() < minX - 3.0f || placementUv.x() > maxX + 3.0f);
            if (inSpanX && outY && dx > 0.5f) return 1; // 光标拖至上下象限 -> 水平尺寸
            if (inSpanY && outX && dy > 0.5f) return 2; // 光标拖至左右象限 -> 竖直尺寸
            return 0; // 对齐欧氏尺寸
        };

        // 1. 单图元快速标注
        if (entityB == 0 || entityB == entityA)
        {
            if ((eA->kind == MxGcs::SketchEntityKind::Circle2D || eA->kind == MxGcs::SketchEntityKind::Arc2D) && !eA->subEntities.empty())
            {
                const bool asDiam = (forcedMode == 3) ? true
                                  : (forcedMode == 4) ? false
                                  : (eA->kind == MxGcs::SketchEntityKind::Circle2D);
                const double r = m_solver.getCircleRadius(eA->id);
                const MxGcs::ConstraintId cid = m_solver.addRadius(eA->id, asDiam ? (2.0 * r) : r, asDiam, isAutoPreview);
                const QVector2D ctr = m_solver.getPoint2D(eA->subEntities[0]);
                const QVector2D off = placementUv - ctr;
                if (off.lengthSquared() > 1.0f)
                    m_solver.setConstraintLabelOffset(cid, off.x(), off.y());
                solveAndDiagnose();
                return cid;
            }
            if (eA->kind == MxGcs::SketchEntityKind::Line2D && eA->subEntities.size() >= 2)
            {
                const QVector2D p0 = m_solver.getPoint2D(eA->subEntities[0]);
                const QVector2D p1 = m_solver.getPoint2D(eA->subEntities[1]);
                const int axisMode = inferAxisModeFromPlacement(p0, p1);
                double val = double((p1 - p0).length());
                if (axisMode == 1)      val = std::abs(double(p1.x() - p0.x()));
                else if (axisMode == 2) val = std::abs(double(p1.y() - p0.y()));
                if (val < 0.05) return 0;
                const MxGcs::ConstraintId cid = m_solver.addDistance(eA->subEntities[0], eA->subEntities[1], val, axisMode, isAutoPreview);
                const QVector2D mid = 0.5f * (p0 + p1);
                const QVector2D off = placementUv - mid;
                if (off.lengthSquared() > 1.0f)
                    m_solver.setConstraintLabelOffset(cid, off.x(), off.y());
                solveAndDiagnose();
                return cid;
            }
            return 0;
        }

        // 2. 双图元快速标注（两点/圆心间距、点到线垂直距、两平行线间距、两相交线夹角）
        const auto* eB = m_solver.entity(entityB);
        if (!eB)
            return 0;

        MxGcs::EntityId ptA = 0, ptB = 0;
        QVector2D uvA, uvB;
        const bool isPtLikeA = resolveRepresentativePoint(eA, ptA, uvA);
        const bool isPtLikeB = resolveRepresentativePoint(eB, ptB, uvB);
        if (isPtLikeA && isPtLikeB && ptA != ptB)
        {
            const int axisMode = inferAxisModeFromPlacement(uvA, uvB);
            double val = double((uvB - uvA).length());
            if (axisMode == 1)      val = std::abs(double(uvB.x() - uvA.x()));
            else if (axisMode == 2) val = std::abs(double(uvB.y() - uvA.y()));
            if (val < 0.05) return 0;
            const MxGcs::ConstraintId cid = m_solver.addDistance(ptA, ptB, val, axisMode, isAutoPreview);
            const QVector2D mid = 0.5f * (uvA + uvB);
            m_solver.setConstraintLabelOffset(cid, placementUv.x() - mid.x(), placementUv.y() - mid.y());
            solveAndDiagnose();
            return cid;
        }

        if (eA->kind == MxGcs::SketchEntityKind::Line2D && eB->kind == MxGcs::SketchEntityKind::Line2D
            && eA->subEntities.size() >= 2 && eB->subEntities.size() >= 2)
        {
            const QVector2D a0 = m_solver.getPoint2D(eA->subEntities[0]);
            const QVector2D a1 = m_solver.getPoint2D(eA->subEntities[1]);
            const QVector2D b0 = m_solver.getPoint2D(eB->subEntities[0]);
            const QVector2D b1 = m_solver.getPoint2D(eB->subEntities[1]);
            const QVector2D da = a1 - a0, db = b1 - b0;
            const double lenProd = std::max(double(da.length()) * double(db.length()), 1.0e-6);
            const double sinVal = std::abs(double(da.x() * db.y() - da.y() * db.x())) / lenProd;
            if (forcedMode == 5 || (forcedMode == -1 && sinVal > 0.04))
            {
                const double cosVal = std::clamp(double(QVector2D::dotProduct(da, db)) / lenProd, -1.0, 1.0);
                double deg = std::acos(cosVal) * 180.0 / kPi;
                if (deg < 0.1) deg = 0.1;
                const MxGcs::ConstraintId cid = m_solver.addAngleDegrees(eA->id, eB->id, deg, isAutoPreview);
                solveAndDiagnose();
                return cid;
            }
            // 两平行线间法向距离
            const QVector2D midA = 0.5f * (a0 + a1);
            const double lb = std::max(double(db.length()), 1.0e-6);
            const double dist = std::abs(double((midA.x() - b0.x()) * db.y() - (midA.y() - b0.y()) * db.x())) / lb;
            const MxGcs::ConstraintId cid = m_solver.addDistance(eA->id, eB->id, dist, 0, isAutoPreview);
            solveAndDiagnose();
            return cid;
        }

        if ((isPtLikeA && eB->kind == MxGcs::SketchEntityKind::Line2D && eB->subEntities.size() >= 2)
            || (isPtLikeB && eA->kind == MxGcs::SketchEntityKind::Line2D && eA->subEntities.size() >= 2))
        {
            const MxGcs::EntityId ptId = isPtLikeA ? ptA : ptB;
            const QVector2D pUv = isPtLikeA ? uvA : uvB;
            const auto* ln = isPtLikeA ? eB : eA;
            const QVector2D l0 = m_solver.getPoint2D(ln->subEntities[0]);
            const QVector2D l1 = m_solver.getPoint2D(ln->subEntities[1]);
            const QVector2D dl = l1 - l0;
            const double len = std::max(double(dl.length()), 1.0e-6);
            const double dist = std::abs(double((pUv.x() - l0.x()) * dl.y() - (pUv.y() - l0.y()) * dl.x())) / len;
            const MxGcs::ConstraintId cid = m_solver.addDistance(ptId, ln->id, dist, 0, isAutoPreview);
            solveAndDiagnose();
            return cid;
        }
        return 0;
    }

    MxGcs::EntityId MxSketchDocument::filletCorner2D(MxGcs::EntityId lineAId,
                                                     MxGcs::EntityId lineBId,
                                                     double radiusMm,
                                                     QString* outError)
    {
        if (lineAId == lineBId || radiusMm <= 0.05)
        {
            if (outError) *outError = QStringLiteral("请选择两条不共线的相交直线并输入大于 0.05 mm 的倒圆半径。");
            return 0;
        }
        const MxGcs::GcsEntity* eA = m_solver.entity(lineAId);
        const MxGcs::GcsEntity* eB = m_solver.entity(lineBId);
        if (!eA || !eB || eA->kind != MxGcs::SketchEntityKind::Line2D || eB->kind != MxGcs::SketchEntityKind::Line2D
            || eA->subEntities.size() < 2 || eB->subEntities.size() < 2)
        {
            if (outError) *outError = QStringLiteral("二维草图倒圆需要拾取两条直线图元。");
            return 0;
        }

        const QVector2D a0 = m_solver.getPoint2D(eA->subEntities[0]);
        const QVector2D a1 = m_solver.getPoint2D(eA->subEntities[1]);
        const QVector2D b0 = m_solver.getPoint2D(eB->subEntities[0]);
        const QVector2D b1 = m_solver.getPoint2D(eB->subEntities[1]);

        QVector2D corner;
        if (!intersectInfiniteLines2D(a0, a1, b0, b1, corner))
        {
            if (outError) *outError = QStringLiteral("所选两条直线相互平行，无法制作拐角倒圆。");
            return 0;
        }

        const bool trimA1 = ((a1 - corner).lengthSquared() < (a0 - corner).lengthSquared());
        const bool trimB1 = ((b1 - corner).lengthSquared() < (b0 - corner).lengthSquared());
        const QVector2D keepA = trimA1 ? a0 : a1;
        const QVector2D keepB = trimB1 ? b0 : b1;
        const double lenA = (keepA - corner).length();
        const double lenB = (keepB - corner).length();
        if (lenA < 1.0e-3 || lenB < 1.0e-3)
            return 0;

        const QVector2D uA = (keepA - corner).normalized();
        const QVector2D uB = (keepB - corner).normalized();
        const double cosAng = std::clamp(double(QVector2D::dotProduct(uA, uB)), -0.999, 0.999);
        const double halfAng = 0.5 * std::acos(cosAng);
        const double trimDist = radiusMm / std::max(1.0e-4, std::tan(halfAng));
        if (trimDist >= 0.92 * std::min(lenA, lenB))
        {
            if (outError) *outError = QStringLiteral("倒圆半径 R=%1 mm 超出拐角相邻边长限制。").arg(radiusMm);
            return 0;
        }

        const QVector2D tanPtA = corner + uA * float(trimDist);
        const QVector2D tanPtB = corner + uB * float(trimDist);
        const QVector2D bisector = (uA + uB).normalized();
        const QVector2D arcCenter = corner + bisector * float(radiusMm / std::sin(halfAng));

        // 创建两个独立切点（避免共享原顶点同时拉伸两条边），将原两条边靠近拐角的一端替换为对应切点
        const MxGcs::EntityId keepPtAId = trimA1 ? eA->subEntities[0] : eA->subEntities[1];
        const MxGcs::EntityId keepPtBId = trimB1 ? eB->subEntities[0] : eB->subEntities[1];
        const MxGcs::EntityId trimmedPtAId = trimA1 ? eA->subEntities[1] : eA->subEntities[0];
        const MxGcs::EntityId trimmedPtBId = trimB1 ? eB->subEntities[1] : eB->subEntities[0];
        const bool constr = eA->isConstruction && eB->isConstruction;

        m_solver.removeEntity(lineAId);
        m_solver.removeEntity(lineBId);

        // 若原拐角顶点上仅残留辅助构造对角线（已无任何轮廓边相连），同步清理该悬空构造对角线
        auto pruneDanglingConstructionAtCorner = [&](MxGcs::EntityId oldCornerPt) {
            if (oldCornerPt == 0 || oldCornerPt == keepPtAId || oldCornerPt == keepPtBId)
                return;
            std::vector<MxGcs::EntityId> constrLines;
            for (const auto& ent : m_solver.entities())
            {
                if (ent.id == oldCornerPt)
                    continue;
                for (MxGcs::EntityId sub : ent.subEntities)
                {
                    if (sub == oldCornerPt)
                    {
                        if (!ent.isConstruction)
                            return; // 仍有实轮廓曲线引用该顶点，保留
                        constrLines.push_back(ent.id);
                    }
                }
            }
            for (MxGcs::EntityId cid : constrLines)
                m_solver.removeEntity(cid);
        };
        pruneDanglingConstructionAtCorner(trimmedPtAId);
        if (trimmedPtBId != trimmedPtAId)
            pruneDanglingConstructionAtCorner(trimmedPtBId);

        const MxGcs::EntityId pTanA = m_solver.addPoint2D(tanPtA.x(), tanPtA.y(), false);
        const MxGcs::EntityId pTanB = m_solver.addPoint2D(tanPtB.x(), tanPtB.y(), false);
        const MxGcs::EntityId pCtr  = m_solver.addPoint2D(arcCenter.x(), arcCenter.y(), false);

        const MxGcs::EntityId newLineA = m_solver.addLine2D(keepPtAId, pTanA, constr);
        const MxGcs::EntityId newLineB = m_solver.addLine2D(keepPtBId, pTanB, constr);

        // 保持原水平/竖直姿态
        if (std::abs(uA.y()) < 1.0e-3f) m_solver.addHorizontal2D(newLineA);
        else if (std::abs(uA.x()) < 1.0e-3f) m_solver.addVertical2D(newLineA);
        if (std::abs(uB.y()) < 1.0e-3f) m_solver.addHorizontal2D(newLineB);
        else if (std::abs(uB.x()) < 1.0e-3f) m_solver.addVertical2D(newLineB);

        const QVector2D rA = tanPtA - arcCenter;
        const QVector2D rB = tanPtB - arcCenter;
        const double crossZ = rA.x() * rB.y() - rA.y() * rB.x();
        const MxGcs::EntityId arcId = (crossZ >= 0.0)
            ? m_solver.addArc2D(pCtr, pTanA, pTanB, radiusMm, constr)
            : m_solver.addArc2D(pCtr, pTanB, pTanA, radiusMm, constr);

        m_solver.addTangent(newLineA, arcId);
        m_solver.addTangent(newLineB, arcId);
        m_solver.addRadius(arcId, radiusMm, false);
        solveAndDiagnose();
        return arcId;
    }

    MxGcs::EntityId MxSketchDocument::filletAtPoint2D(const QVector2D& clickUv,
                                                      double radiusMm,
                                                      double pickTolMm,
                                                      QString* outError)
    {
        // 查找离 clickUv 最近的由两条直线共享的拐角点（或两条直线的最近交点）
        MxGcs::EntityId bestLineA = 0, bestLineB = 0;
        double bestDist = pickTolMm;

        std::vector<const MxGcs::GcsEntity*> lines;
        for (const auto& e : m_solver.entities())
            if (e.kind == MxGcs::SketchEntityKind::Line2D && e.subEntities.size() >= 2 && !e.isConstruction)
                lines.push_back(&e);

        for (std::size_t i = 0; i < lines.size(); ++i)
        {
            for (std::size_t j = i + 1; j < lines.size(); ++j)
            {
                const QVector2D a0 = m_solver.getPoint2D(lines[i]->subEntities[0]);
                const QVector2D a1 = m_solver.getPoint2D(lines[i]->subEntities[1]);
                const QVector2D b0 = m_solver.getPoint2D(lines[j]->subEntities[0]);
                const QVector2D b1 = m_solver.getPoint2D(lines[j]->subEntities[1]);
                QVector2D ip;
                double ta = 0.0, tb = 0.0;
                if (intersectInfiniteLines2D(a0, a1, b0, b1, ip, &ta, &tb))
                {
                    if (ta >= -0.25 && ta <= 1.25 && tb >= -0.25 && tb <= 1.25)
                    {
                        const double d = (ip - clickUv).length();
                        if (d < bestDist)
                        {
                            bestDist = d;
                            bestLineA = lines[i]->id;
                            bestLineB = lines[j]->id;
                        }
                    }
                }
            }
        }
        if (bestLineA == 0 || bestLineB == 0)
        {
            if (outError) *outError = QStringLiteral("未在点击位置附近找到可倒圆的两条相交直线拐角。");
            return 0;
        }
        return filletCorner2D(bestLineA, bestLineB, radiusMm, outError);
    }

    MxGcs::EntityId MxSketchDocument::chamferCorner2D(MxGcs::EntityId lineAId,
                                                      MxGcs::EntityId lineBId,
                                                      double dist1Mm,
                                                      double dist2Mm,
                                                      QString* outError)
    {
        if (lineAId == lineBId || dist1Mm <= 0.05 || dist2Mm <= 0.05)
        {
            if (outError) *outError = QStringLiteral("请选择两条相交直线并输入大于 0.05 mm 的倒角距离。");
            return 0;
        }
        const MxGcs::GcsEntity* eA = m_solver.entity(lineAId);
        const MxGcs::GcsEntity* eB = m_solver.entity(lineBId);
        if (!eA || !eB || eA->kind != MxGcs::SketchEntityKind::Line2D || eB->kind != MxGcs::SketchEntityKind::Line2D
            || eA->subEntities.size() < 2 || eB->subEntities.size() < 2)
        {
            if (outError) *outError = QStringLiteral("二维草图倒角需要拾取两条直线图元。");
            return 0;
        }

        const QVector2D a0 = m_solver.getPoint2D(eA->subEntities[0]);
        const QVector2D a1 = m_solver.getPoint2D(eA->subEntities[1]);
        const QVector2D b0 = m_solver.getPoint2D(eB->subEntities[0]);
        const QVector2D b1 = m_solver.getPoint2D(eB->subEntities[1]);

        QVector2D corner;
        if (!intersectInfiniteLines2D(a0, a1, b0, b1, corner))
        {
            if (outError) *outError = QStringLiteral("所选两条直线平行，无法制作拐角倒斜角。");
            return 0;
        }

        const bool trimA1 = ((a1 - corner).lengthSquared() < (a0 - corner).lengthSquared());
        const bool trimB1 = ((b1 - corner).lengthSquared() < (b0 - corner).lengthSquared());
        const QVector2D keepA = trimA1 ? a0 : a1;
        const QVector2D keepB = trimB1 ? b0 : b1;
        const double lenA = (keepA - corner).length();
        const double lenB = (keepB - corner).length();
        if (dist1Mm >= 0.94 * lenA || dist2Mm >= 0.94 * lenB)
        {
            if (outError) *outError = QStringLiteral("倒角尺寸超出相邻边长限制。");
            return 0;
        }

        const QVector2D uA = (keepA - corner).normalized();
        const QVector2D uB = (keepB - corner).normalized();
        const QVector2D chPtA = corner + uA * float(dist1Mm);
        const QVector2D chPtB = corner + uB * float(dist2Mm);

        const MxGcs::EntityId keepPtAId = trimA1 ? eA->subEntities[0] : eA->subEntities[1];
        const MxGcs::EntityId keepPtBId = trimB1 ? eB->subEntities[0] : eB->subEntities[1];
        const MxGcs::EntityId trimmedPtAId = trimA1 ? eA->subEntities[1] : eA->subEntities[0];
        const MxGcs::EntityId trimmedPtBId = trimB1 ? eB->subEntities[1] : eB->subEntities[0];
        const bool constr = eA->isConstruction && eB->isConstruction;

        m_solver.removeEntity(lineAId);
        m_solver.removeEntity(lineBId);

        // 若原拐角顶点上仅残留辅助构造对角线（已无任何轮廓边相连），同步清理该悬空构造对角线
        auto pruneDanglingConstructionAtCorner = [&](MxGcs::EntityId oldCornerPt) {
            if (oldCornerPt == 0 || oldCornerPt == keepPtAId || oldCornerPt == keepPtBId)
                return;
            std::vector<MxGcs::EntityId> constrLines;
            for (const auto& ent : m_solver.entities())
            {
                if (ent.id == oldCornerPt)
                    continue;
                for (MxGcs::EntityId sub : ent.subEntities)
                {
                    if (sub == oldCornerPt)
                    {
                        if (!ent.isConstruction)
                            return; // 仍有实轮廓曲线引用该顶点，保留
                        constrLines.push_back(ent.id);
                    }
                }
            }
            for (MxGcs::EntityId cid : constrLines)
                m_solver.removeEntity(cid);
        };
        pruneDanglingConstructionAtCorner(trimmedPtAId);
        if (trimmedPtBId != trimmedPtAId)
            pruneDanglingConstructionAtCorner(trimmedPtBId);

        const MxGcs::EntityId pChA = m_solver.addPoint2D(chPtA.x(), chPtA.y(), false);
        const MxGcs::EntityId pChB = m_solver.addPoint2D(chPtB.x(), chPtB.y(), false);

        const MxGcs::EntityId newLineA = m_solver.addLine2D(keepPtAId, pChA, constr);
        const MxGcs::EntityId newLineB = m_solver.addLine2D(keepPtBId, pChB, constr);
        if (std::abs(uA.y()) < 1.0e-3f) m_solver.addHorizontal2D(newLineA);
        else if (std::abs(uA.x()) < 1.0e-3f) m_solver.addVertical2D(newLineA);
        if (std::abs(uB.y()) < 1.0e-3f) m_solver.addHorizontal2D(newLineB);
        else if (std::abs(uB.x()) < 1.0e-3f) m_solver.addVertical2D(newLineB);

        const MxGcs::EntityId bevelId = m_solver.addLine2D(pChA, pChB, constr);
        solveAndDiagnose();
        return bevelId;
    }

    MxGcs::EntityId MxSketchDocument::chamferAtPoint2D(const QVector2D& clickUv,
                                                       double dist1Mm,
                                                       double dist2Mm,
                                                       double pickTolMm,
                                                       QString* outError)
    {
        MxGcs::EntityId bestLineA = 0, bestLineB = 0;
        double bestDist = pickTolMm;
        std::vector<const MxGcs::GcsEntity*> lines;
        for (const auto& e : m_solver.entities())
            if (e.kind == MxGcs::SketchEntityKind::Line2D && e.subEntities.size() >= 2 && !e.isConstruction)
                lines.push_back(&e);

        for (std::size_t i = 0; i < lines.size(); ++i)
        {
            for (std::size_t j = i + 1; j < lines.size(); ++j)
            {
                const QVector2D a0 = m_solver.getPoint2D(lines[i]->subEntities[0]);
                const QVector2D a1 = m_solver.getPoint2D(lines[i]->subEntities[1]);
                const QVector2D b0 = m_solver.getPoint2D(lines[j]->subEntities[0]);
                const QVector2D b1 = m_solver.getPoint2D(lines[j]->subEntities[1]);
                QVector2D ip;
                double ta = 0.0, tb = 0.0;
                if (intersectInfiniteLines2D(a0, a1, b0, b1, ip, &ta, &tb)
                    && ta >= -0.25 && ta <= 1.25 && tb >= -0.25 && tb <= 1.25)
                {
                    const double d = (ip - clickUv).length();
                    if (d < bestDist) { bestDist = d; bestLineA = lines[i]->id; bestLineB = lines[j]->id; }
                }
            }
        }
        if (bestLineA == 0 || bestLineB == 0)
        {
            if (outError) *outError = QStringLiteral("未在点击位置附近找到可倒斜角的直线拐角。");
            return 0;
        }
        return chamferCorner2D(bestLineA, bestLineB, dist1Mm, dist2Mm, outError);
    }

    std::vector<MxGcs::EntityId> MxSketchDocument::offsetCurves2D(const std::vector<MxGcs::EntityId>& sourceIds,
                                                                  double signedOffsetMm)
    {
        std::vector<MxGcs::EntityId> created;
        if (m_is3D || std::abs(signedOffsetMm) < 1.0e-4)
            return created;

        std::vector<MxGcs::GcsEntity> targets;
        if (!sourceIds.empty())
        {
            for (MxGcs::EntityId id : sourceIds)
                if (const auto* e = m_solver.entity(id))
                    targets.push_back(*e);
        }
        else
        {
            for (const auto& e : m_solver.entities())
                if (!e.isConstruction && e.kind != MxGcs::SketchEntityKind::Point2D)
                    targets.push_back(e);
        }

        // 1. 圆、圆弧与椭圆直接半径等距偏置
        std::vector<MxGcs::GcsEntity> lineTargets;
        for (const auto& e : targets)
        {
            if (e.kind == MxGcs::SketchEntityKind::Circle2D && !e.subEntities.empty())
            {
                const QVector2D c = m_solver.getPoint2D(e.subEntities[0]);
                const double newR = m_solver.getCircleRadius(e.id) + signedOffsetMm;
                if (newR > 0.1)
                    created.push_back(addCircle2D(c.x(), c.y(), newR, e.isConstruction));
            }
            else if (e.kind == MxGcs::SketchEntityKind::Arc2D && e.subEntities.size() >= 3)
            {
                const QVector2D c = m_solver.getPoint2D(e.subEntities[0]);
                const QVector2D s = m_solver.getPoint2D(e.subEntities[1]) - c;
                const QVector2D t = m_solver.getPoint2D(e.subEntities[2]) - c;
                const double newR = m_solver.getCircleRadius(e.id) + signedOffsetMm;
                if (newR > 0.1)
                {
                    const double a0 = std::atan2(s.y(), s.x()) * 180.0 / kPi;
                    double a1 = std::atan2(t.y(), t.x()) * 180.0 / kPi;
                    while (a1 <= a0) a1 += 360.0;
                    created.push_back(addArc2D(c.x(), c.y(), newR, a0, a1, e.isConstruction));
                }
            }
            else if (e.kind == MxGcs::SketchEntityKind::Ellipse2D && !e.subEntities.empty())
            {
                const QVector2D c = m_solver.getPoint2D(e.subEntities[0]);
                const double newA = m_solver.getEllipseMajorRadius(e.id) + signedOffsetMm;
                const double newB = m_solver.getEllipseMinorRadius(e.id) + signedOffsetMm;
                if (newA > 0.1 && newB > 0.1)
                    created.push_back(addEllipse2D(c, newA, newB, m_solver.getEllipseAngleRad(e.id), e.isConstruction));
            }
            else if (e.kind == MxGcs::SketchEntityKind::Line2D && e.subEntities.size() >= 2)
            {
                lineTargets.push_back(e);
            }
        }

        // 2. 直线段与闭合折线环偏置（自动朝环外侧统一法向并在相邻顶点斜接求交封闭！）
        if (!lineTargets.empty())
        {
            QVector2D centroid(0.0f, 0.0f);
            for (const auto& le : lineTargets)
            {
                centroid += m_solver.getPoint2D(le.subEntities[0]);
                centroid += m_solver.getPoint2D(le.subEntities[1]);
            }
            centroid /= float(lineTargets.size() * 2);

            struct OffsetLineSeg
            {
                MxGcs::EntityId origP0 = 0, origP1 = 0;
                QVector2D s0, s1;
                bool construction = false;
            };
            std::vector<OffsetLineSeg> shifted;
            shifted.reserve(lineTargets.size());
            for (const auto& le : lineTargets)
            {
                const QVector2D a = m_solver.getPoint2D(le.subEntities[0]);
                const QVector2D b = m_solver.getPoint2D(le.subEntities[1]);
                const QVector2D d = b - a;
                if (d.lengthSquared() < 1.0e-6f)
                    continue;
                QVector2D n(-d.y(), d.x());
                n.normalize();
                if (lineTargets.size() >= 2)
                {
                    const QVector2D mid = 0.5f * (a + b);
                    if (QVector2D::dotProduct(n, mid - centroid) < 0.0f)
                        n = -n;
                }
                const QVector2D off = n * float(signedOffsetMm);
                shifted.push_back({le.subEntities[0], le.subEntities[1], a + off, b + off, le.isConstruction});
            }

            // 对共享原端点的相邻偏置边求斜接交点，确保矩形/多边形偏置后严格闭合
            std::unordered_map<MxGcs::EntityId, QVector2D> miterVertexPos;
            for (std::size_t i = 0; i < shifted.size(); ++i)
            {
                for (std::size_t j = i + 1; j < shifted.size(); ++j)
                {
                    MxGcs::EntityId sharedPt = 0;
                    if (shifted[i].origP0 == shifted[j].origP0 || shifted[i].origP0 == shifted[j].origP1)
                        sharedPt = shifted[i].origP0;
                    else if (shifted[i].origP1 == shifted[j].origP0 || shifted[i].origP1 == shifted[j].origP1)
                        sharedPt = shifted[i].origP1;
                    if (sharedPt != 0)
                    {
                        QVector2D ip;
                        if (intersectInfiniteLines2D(shifted[i].s0, shifted[i].s1, shifted[j].s0, shifted[j].s1, ip))
                            miterVertexPos[sharedPt] = ip;
                    }
                }
            }

            for (const auto& seg : shifted)
            {
                const QVector2D pA = miterVertexPos.count(seg.origP0) ? miterVertexPos[seg.origP0] : seg.s0;
                const QVector2D pB = miterVertexPos.count(seg.origP1) ? miterVertexPos[seg.origP1] : seg.s1;
                if ((pB - pA).length() > 1.0e-3f)
                    created.push_back(addLineSegment2D(pA.x(), pA.y(), pB.x(), pB.y(), seg.construction));
            }
        }

        solveAndDiagnose();
        return created;
    }

    std::vector<MxGcs::EntityId> MxSketchDocument::mirrorCurves2D(const std::vector<MxGcs::EntityId>& sourceIds,
                                                                  MxGcs::EntityId mirrorAxisLineId)
    {
        std::vector<MxGcs::EntityId> created;
        const MxGcs::GcsEntity* axEnt = m_solver.entity(mirrorAxisLineId);
        if (m_is3D || !axEnt || axEnt->kind != MxGcs::SketchEntityKind::Line2D || axEnt->subEntities.size() < 2)
            return created;

        const QVector2D l0 = m_solver.getPoint2D(axEnt->subEntities[0]);
        const QVector2D l1 = m_solver.getPoint2D(axEnt->subEntities[1]);
        const QVector2D dir = (l1 - l0).normalized();
        if (dir.lengthSquared() < 1.0e-6f)
            return created;

        auto reflectUv = [&](const QVector2D& p) -> QVector2D {
            const QVector2D v = p - l0;
            const QVector2D proj = l0 + dir * QVector2D::dotProduct(v, dir);
            return proj * 2.0f - p;
        };

        std::unordered_map<MxGcs::EntityId, MxGcs::EntityId> mirroredPts;
        auto getMirroredPt = [&](MxGcs::EntityId srcPtId) -> MxGcs::EntityId {
            auto it = mirroredPts.find(srcPtId);
            if (it != mirroredPts.end())
                return it->second;
            const QVector2D sp = m_solver.getPoint2D(srcPtId);
            const QVector2D mp = reflectUv(sp);
            if ((mp - sp).length() < 1.0e-3f)
            {
                mirroredPts[srcPtId] = srcPtId;
                return srcPtId;
            }
            const MxGcs::EntityId newPid = m_solver.addPoint2D(mp.x(), mp.y(), false);
            m_solver.addSymmetric2D(srcPtId, newPid, mirrorAxisLineId);
            mirroredPts[srcPtId] = newPid;
            return newPid;
        };

        std::vector<MxGcs::GcsEntity> targets;
        for (MxGcs::EntityId id : sourceIds)
        {
            if (id == mirrorAxisLineId) continue;
            if (const auto* e = m_solver.entity(id))
                targets.push_back(*e);
        }

        for (const auto& e : targets)
        {
            if (e.kind == MxGcs::SketchEntityKind::Point2D)
            {
                created.push_back(getMirroredPt(e.id));
            }
            else if (e.kind == MxGcs::SketchEntityKind::Line2D && e.subEntities.size() >= 2)
            {
                const MxGcs::EntityId mp0 = getMirroredPt(e.subEntities[0]);
                const MxGcs::EntityId mp1 = getMirroredPt(e.subEntities[1]);
                created.push_back(m_solver.addLine2D(mp0, mp1, e.isConstruction));
            }
            else if (e.kind == MxGcs::SketchEntityKind::Circle2D && !e.subEntities.empty())
            {
                const MxGcs::EntityId mc = getMirroredPt(e.subEntities[0]);
                const MxGcs::EntityId nc = m_solver.addCircle2D(mc, m_solver.getCircleRadius(e.id), e.isConstruction);
                m_solver.addEqual(e.id, nc);
                created.push_back(nc);
            }
            else if (e.kind == MxGcs::SketchEntityKind::Arc2D && e.subEntities.size() >= 3)
            {
                const MxGcs::EntityId mc = getMirroredPt(e.subEntities[0]);
                const MxGcs::EntityId ms = getMirroredPt(e.subEntities[1]);
                const MxGcs::EntityId me = getMirroredPt(e.subEntities[2]);
                // 镜像翻转手性：CCW 圆弧镜像后起终点互换保持 CCW
                const MxGcs::EntityId na = m_solver.addArc2D(mc, me, ms, m_solver.getCircleRadius(e.id), e.isConstruction);
                m_solver.addEqual(e.id, na);
                created.push_back(na);
            }
        }
        solveAndDiagnose();
        return created;
    }

    std::vector<MxGcs::EntityId> MxSketchDocument::patternCurvesLinear2D(const std::vector<MxGcs::EntityId>& sourceIds,
                                                                         int countU,
                                                                         double pitchUMm,
                                                                         int countV,
                                                                         double pitchVMm)
    {
        std::vector<MxGcs::EntityId> created;
        const int nU = std::clamp(countU, 1, 64);
        const int nV = std::clamp(countV, 1, 64);
        if (m_is3D || (nU * nV <= 1))
            return created;

        std::vector<MxGcs::GcsEntity> targets;
        if (!sourceIds.empty())
        {
            for (MxGcs::EntityId id : sourceIds)
                if (const auto* e = m_solver.entity(id)) targets.push_back(*e);
        }
        else
        {
            for (const auto& e : m_solver.entities())
                if (!e.isConstruction && e.kind != MxGcs::SketchEntityKind::Point2D) targets.push_back(e);
        }

        for (int iu = 0; iu < nU; ++iu)
        {
            for (int iv = 0; iv < nV; ++iv)
            {
                if (iu == 0 && iv == 0) continue;
                const QVector2D shift(float(iu * pitchUMm), float(iv * pitchVMm));
                for (const auto& e : targets)
                {
                    if (e.kind == MxGcs::SketchEntityKind::Line2D && e.subEntities.size() >= 2)
                    {
                        const QVector2D a = m_solver.getPoint2D(e.subEntities[0]) + shift;
                        const QVector2D b = m_solver.getPoint2D(e.subEntities[1]) + shift;
                        created.push_back(addLineSegment2D(a.x(), a.y(), b.x(), b.y(), e.isConstruction));
                    }
                    else if (e.kind == MxGcs::SketchEntityKind::Circle2D && !e.subEntities.empty())
                    {
                        const QVector2D c = m_solver.getPoint2D(e.subEntities[0]) + shift;
                        created.push_back(addCircle2D(c.x(), c.y(), m_solver.getCircleRadius(e.id), e.isConstruction));
                    }
                    else if (e.kind == MxGcs::SketchEntityKind::Arc2D && e.subEntities.size() >= 3)
                    {
                        const QVector2D c = m_solver.getPoint2D(e.subEntities[0]);
                        const QVector2D s = m_solver.getPoint2D(e.subEntities[1]) - c;
                        const QVector2D t = m_solver.getPoint2D(e.subEntities[2]) - c;
                        const double a0 = std::atan2(s.y(), s.x()) * 180.0 / kPi;
                        double a1 = std::atan2(t.y(), t.x()) * 180.0 / kPi;
                        while (a1 <= a0) a1 += 360.0;
                        const QVector2D cs = c + shift;
                        created.push_back(addArc2D(cs.x(), cs.y(), m_solver.getCircleRadius(e.id), a0, a1, e.isConstruction));
                    }
                }
            }
        }
        solveAndDiagnose();
        return created;
    }

    std::vector<MxGcs::EntityId> MxSketchDocument::patternCurvesCircular2D(const std::vector<MxGcs::EntityId>& sourceIds,
                                                                           const QVector2D& centerUv,
                                                                           int totalCount,
                                                                           double totalSpanDeg)
    {
        std::vector<MxGcs::EntityId> created;
        const int cnt = std::clamp(totalCount, 2, 120);
        if (m_is3D)
            return created;

        std::vector<MxGcs::GcsEntity> targets;
        if (!sourceIds.empty())
        {
            for (MxGcs::EntityId id : sourceIds)
                if (const auto* e = m_solver.entity(id)) targets.push_back(*e);
        }
        else
        {
            for (const auto& e : m_solver.entities())
                if (!e.isConstruction && e.kind != MxGcs::SketchEntityKind::Point2D) targets.push_back(e);
        }

        const bool fullCircle = std::abs(totalSpanDeg - 360.0) < 1.0e-3;
        const double stepDeg = fullCircle ? (360.0 / cnt) : (totalSpanDeg / std::max(1, cnt - 1));
        auto rotPt = [&](const QVector2D& p, double deg) -> QVector2D {
            const double rad = deg * (kPi / 180.0);
            const float cs = float(std::cos(rad)), sn = float(std::sin(rad));
            const QVector2D d = p - centerUv;
            return centerUv + QVector2D(d.x() * cs - d.y() * sn, d.x() * sn + d.y() * cs);
        };

        for (int k = 1; k < cnt; ++k)
        {
            const double angDeg = k * stepDeg;
            for (const auto& e : targets)
            {
                if (e.kind == MxGcs::SketchEntityKind::Line2D && e.subEntities.size() >= 2)
                {
                    const QVector2D a = rotPt(m_solver.getPoint2D(e.subEntities[0]), angDeg);
                    const QVector2D b = rotPt(m_solver.getPoint2D(e.subEntities[1]), angDeg);
                    created.push_back(addLineSegment2D(a.x(), a.y(), b.x(), b.y(), e.isConstruction));
                }
                else if (e.kind == MxGcs::SketchEntityKind::Circle2D && !e.subEntities.empty())
                {
                    const QVector2D c = rotPt(m_solver.getPoint2D(e.subEntities[0]), angDeg);
                    created.push_back(addCircle2D(c.x(), c.y(), m_solver.getCircleRadius(e.id), e.isConstruction));
                }
                else if (e.kind == MxGcs::SketchEntityKind::Arc2D && e.subEntities.size() >= 3)
                {
                    const QVector2D c = m_solver.getPoint2D(e.subEntities[0]);
                    const QVector2D s = m_solver.getPoint2D(e.subEntities[1]) - c;
                    const QVector2D t = m_solver.getPoint2D(e.subEntities[2]) - c;
                    const double a0 = std::atan2(s.y(), s.x()) * 180.0 / kPi + angDeg;
                    double a1 = std::atan2(t.y(), t.x()) * 180.0 / kPi + angDeg;
                    while (a1 <= a0) a1 += 360.0;
                    const QVector2D cr = rotPt(c, angDeg);
                    created.push_back(addArc2D(cr.x(), cr.y(), m_solver.getCircleRadius(e.id), a0, a1, e.isConstruction));
                }
            }
        }
        solveAndDiagnose();
        return created;
    }

    std::vector<MxGcs::EntityId> MxSketchDocument::projectExternalBRepTo2D(const MxGeo::MxAssemblyDocument& doc,
                                                                           const MxGeo::SmartPickHit& hit,
                                                                           bool asConstruction,
                                                                           float explosionFactor)
    {
        std::vector<MxGcs::EntityId> created;
        if (m_is3D || !hit.isValid())
            return created;

        if (hit.topoKind == MxGeo::TopoKind::Vertex)
        {
            created.push_back(projectExternalPointTo2D(hit.worldHitPoint));
            solveAndDiagnose();
            return created;
        }

        auto projectSingleWorldEdge = [&](const TopoDS_Edge& wEdge) {
            try
            {
                if (wEdge.IsNull() || BRep_Tool::Degenerated(wEdge))
                    return;
                BRepAdaptor_Curve crv(wEdge);
                const double f = crv.FirstParameter();
                const double l = crv.LastParameter();
                if (crv.GetType() == GeomAbs_Line)
                {
                    const gp_Pnt p0 = crv.Value(f);
                    const gp_Pnt p1 = crv.Value(l);
                    const QVector2D uv0 = m_plane.toLocal(QVector3D(float(p0.X()), float(p0.Y()), float(p0.Z())));
                    const QVector2D uv1 = m_plane.toLocal(QVector3D(float(p1.X()), float(p1.Y()), float(p1.Z())));
                    if ((uv1 - uv0).length() > 1.0e-3f)
                    {
                        const MxGcs::EntityId aId = findOrAddPoint2D(uv0.x(), uv0.y(), 0.8, true);
                        const MxGcs::EntityId bId = findOrAddPoint2D(uv1.x(), uv1.y(), 0.8, true);
                        created.push_back(m_solver.addLine2D(aId, bId, asConstruction));
                    }
                    else
                    {
                        // 与草图平面法向平行的正交三维棱边投影为锚定二维参考点
                        created.push_back(findOrAddPoint2D(uv0.x(), uv0.y(), 0.5, true));
                    }
                    return;
                }
                if (crv.GetType() == GeomAbs_Circle)
                {
                    const gp_Circ circ = crv.Circle();
                    const gp_Dir ax = circ.Axis().Direction();
                    const QVector3D cAx(float(ax.X()), float(ax.Y()), float(ax.Z()));
                    if (std::abs(QVector3D::dotProduct(cAx.normalized(), m_plane.normal.normalized())) > 0.985f)
                    {
                        const gp_Pnt c3 = circ.Location();
                        const QVector2D cuv = m_plane.toLocal(QVector3D(float(c3.X()), float(c3.Y()), float(c3.Z())));
                        const double r = circ.Radius();
                        if (std::abs(l - f) >= kTwoPi - 1.0e-3)
                        {
                            const MxGcs::EntityId cId = findOrAddPoint2D(cuv.x(), cuv.y(), 0.5, true);
                            created.push_back(m_solver.addCircle2D(cId, r, asConstruction));
                        }
                        else
                        {
                            const gp_Pnt ps = crv.Value(f);
                            const gp_Pnt pm = crv.Value(0.5 * (f + l));
                            const gp_Pnt pe = crv.Value(l);
                            const QVector2D uS = m_plane.toLocal(QVector3D(float(ps.X()), float(ps.Y()), float(ps.Z())));
                            const QVector2D uM = m_plane.toLocal(QVector3D(float(pm.X()), float(pm.Y()), float(pm.Z())));
                            const QVector2D uE = m_plane.toLocal(QVector3D(float(pe.X()), float(pe.Y()), float(pe.Z())));
                            created.push_back(addArcBy3Points2D(uS, uM, uE, asConstruction));
                        }
                        return;
                    }
                }

                // 任意空间曲线或倾斜圆：自适应折线投影到草图平面
                GCPnts_QuasiUniformDeflection sampler(crv, 0.35);
                if (sampler.IsDone() && sampler.NbPoints() >= 2)
                {
                    for (int i = 1; i < sampler.NbPoints(); ++i)
                    {
                        const gp_Pnt p0 = sampler.Value(i);
                        const gp_Pnt p1 = sampler.Value(i + 1);
                        const QVector2D u0 = m_plane.toLocal(QVector3D(float(p0.X()), float(p0.Y()), float(p0.Z())));
                        const QVector2D u1 = m_plane.toLocal(QVector3D(float(p1.X()), float(p1.Y()), float(p1.Z())));
                        if ((u1 - u0).length() > 1.0e-3f)
                            created.push_back(addLineSegment2D(u0.x(), u0.y(), u1.x(), u1.y(), asConstruction));
                    }
                }
            }
            catch (...) {}
        };

        const TopoDS_Shape wSh = doc.extractSubShapeInWorld(hit.instanceNodeId, hit.topoKind, hit.subShapeIndex, explosionFactor);
        if (wSh.IsNull())
            return created;

        if (hit.topoKind == MxGeo::TopoKind::Edge && wSh.ShapeType() == TopAbs_EDGE)
        {
            projectSingleWorldEdge(TopoDS::Edge(wSh));
        }
        else
        {
            TopTools_IndexedMapOfShape edgeMap;
            TopExp::MapShapes(wSh, TopAbs_EDGE, edgeMap);
            for (int i = 1; i <= edgeMap.Extent(); ++i)
                projectSingleWorldEdge(TopoDS::Edge(edgeMap(i)));
        }

        solveAndDiagnose();
        return created;
    }

    // =========================================================================
    // 3. 智能特征点捕捉（原点 / 端点 / 圆心 / 中点 / 象限点 / 曲线交点 / 曲线上点）
    // =========================================================================
    SketchSnapResult MxSketchDocument::snapCursor2D(const QVector2D& rawUv, float snapTolMm) const
    {
        SketchSnapResult res;
        res.uv = rawUv;
        float bestDist = snapTolMm;

        // 1. 草图原点 (0,0)
        if (rawUv.length() < bestDist)
        {
            bestDist = rawUv.length();
            res.uv = QVector2D(0.0f, 0.0f);
            res.snapLabel = QStringLiteral("原点");
            res.snapped = true;
        }

        // 2. 已有草图端点与圆心
        for (const auto& e : m_solver.entities())
        {
            if (e.kind == MxGcs::SketchEntityKind::Point2D)
            {
                const QVector2D pt = m_solver.getPoint2D(e.id);
                const float d = (pt - rawUv).length();
                if (d < bestDist)
                {
                    bestDist = d;
                    res.uv = pt;
                    res.snappedPointId = e.id;
                    res.snapLabel = QStringLiteral("端点/圆心");
                    res.snapped = true;
                }
            }
        }
        if (res.snapped)
            return res;

        // 3. 直线中点与圆/圆弧象限点
        for (const auto& e : m_solver.entities())
        {
            if (e.kind == MxGcs::SketchEntityKind::Line2D && e.subEntities.size() >= 2)
            {
                const QVector2D mid = 0.5f * (m_solver.getPoint2D(e.subEntities[0]) + m_solver.getPoint2D(e.subEntities[1]));
                const float d = (mid - rawUv).length();
                if (d < bestDist)
                {
                    bestDist = d;
                    res.uv = mid;
                    res.snappedCurveId = e.id;
                    res.snapLabel = QStringLiteral("中点");
                    res.snapped = true;
                }
            }
            else if (e.kind == MxGcs::SketchEntityKind::Circle2D && !e.subEntities.empty())
            {
                const QVector2D c = m_solver.getPoint2D(e.subEntities[0]);
                const float r = static_cast<float>(m_solver.getCircleRadius(e.id));
                const QVector2D quads[4] = {c + QVector2D(r, 0), c + QVector2D(-r, 0), c + QVector2D(0, r), c + QVector2D(0, -r)};
                for (const QVector2D& q : quads)
                {
                    const float d = (q - rawUv).length();
                    if (d < bestDist)
                    {
                        bestDist = d;
                        res.uv = q;
                        res.snappedCurveId = e.id;
                        res.snapLabel = QStringLiteral("象限点");
                        res.snapped = true;
                    }
                }
            }
        }
        if (res.snapped)
            return res;

        // 4. 曲线-曲线交点捕捉
        const auto& ents = m_solver.entities();
        for (std::size_t i = 0; i < ents.size(); ++i)
        {
            if (ents[i].kind == MxGcs::SketchEntityKind::Point2D) continue;
            for (std::size_t j = i + 1; j < ents.size(); ++j)
            {
                if (ents[j].kind == MxGcs::SketchEntityKind::Point2D) continue;
                std::vector<QVector2D> hits;
                computeEntityPairIntersections(m_solver, ents[i], ents[j], hits);
                for (const QVector2D& hp : hits)
                {
                    const float d = (hp - rawUv).length();
                    if (d < bestDist)
                    {
                        bestDist = d;
                        res.uv = hp;
                        res.snappedCurveId = ents[i].id;
                        res.snapLabel = QStringLiteral("交点");
                        res.snapped = true;
                    }
                }
            }
        }
        return res;
    }

    // =========================================================================
    // 4. 封闭轮廓半透明着色三角网格生成（按 m_geoStamp 增量缓存，静态帧零开销）
    // =========================================================================
    void MxSketchDocument::buildShadedProfileTriangles(std::vector<MxGeo::RenderSolidVertex>& outTris) const
    {
        outTris.clear();
        if (m_is3D || !m_showShadedRegions)
            return;

        const uint32_t themeKey = static_cast<uint32_t>(MxFunctions::UiPalette::theme());
        if (m_cachedShadedStamp == m_geoStamp && m_cachedShadedTheme == themeKey)
        {
            outTris = m_cachedShadedTris;
            return;
        }

        m_cachedShadedTris.clear();
        m_cachedShadedStamp = m_geoStamp;
        m_cachedShadedTheme = themeKey;

        QString dummyErr;
        const TopoDS_Shape prof = buildPlanarProfileFace(dummyErr);
        if (prof.IsNull())
            return;

        try
        {
            BRepMesh_IncrementalMesh mesher(prof, 1.25, false, 0.45, true);
            (void)mesher;
        }
        catch (...)
        {
            return;
        }

        const bool isDark = (MxFunctions::UiPalette::theme() == MxFunctions::UiPalette::Theme::Dark);
        const uint32_t fillCol = isDark
            ? packAbgrCol(56, 189, 248, 72)
            : packAbgrCol(37, 132, 238, 56);
        const QVector3D nrm = m_plane.normal.normalized();

        for (TopExp_Explorer expF(prof, TopAbs_FACE); expF.More(); expF.Next())
        {
            const TopoDS_Face f = TopoDS::Face(expF.Current());
            const bool rev = (f.Orientation() == TopAbs_REVERSED);
            TopLoc_Location loc;
            const Handle(Poly_Triangulation) tri = BRep_Tool::Triangulation(f, loc);
            if (tri.IsNull() || tri->NbTriangles() < 1)
                continue;
            const gp_Trsf tr = loc.Transformation();
            for (int ti = 1; ti <= tri->NbTriangles(); ++ti)
            {
                int i1 = 0, i2 = 0, i3 = 0;
                tri->Triangle(ti).Get(i1, i2, i3);
                if (rev) std::swap(i2, i3);
                const gp_Pnt p1 = tri->Node(i1).Transformed(tr);
                const gp_Pnt p2 = tri->Node(i2).Transformed(tr);
                const gp_Pnt p3 = tri->Node(i3).Transformed(tr);
                m_cachedShadedTris.push_back({float(p1.X()), float(p1.Y()), float(p1.Z()), nrm.x(), nrm.y(), nrm.z(), fillCol, 0.0f, 0.0f});
                m_cachedShadedTris.push_back({float(p2.X()), float(p2.Y()), float(p2.Z()), nrm.x(), nrm.y(), nrm.z(), fillCol, 0.0f, 0.0f});
                m_cachedShadedTris.push_back({float(p3.X()), float(p3.Y()), float(p3.Z()), nrm.x(), nrm.y(), nrm.z(), fillCol, 0.0f, 0.0f});
            }
        }
        outTris = m_cachedShadedTris;
    }

    // =========================================================================
    // 5. 画布尺寸标注定位、点击拾取与几何约束徽标叠加绘制
    // =========================================================================
    std::vector<DimensionCallout2D> MxSketchDocument::collectDimensionCallouts(float worldUnitsPerPixel) const
    {
        std::vector<DimensionCallout2D> list;
        if (m_is3D)
            return list;

        const float px = std::max(worldUnitsPerPixel, 0.05f);
        const float defaultOff = std::clamp(px * 28.0f, 7.0f, 36.0f);

        for (const auto& c : m_solver.constraints())
        {
            if (c.kind == MxGcs::ConstraintKind::Distance)
            {
                QVector2D pA, pB;
                bool validPts = false;
                const auto* eA = m_solver.entity(c.entityA);
                const auto* eB = m_solver.entity(c.entityB);
                if (c.entityB == 0 && eA && eA->kind == MxGcs::SketchEntityKind::Line2D && eA->subEntities.size() >= 2)
                {
                    pA = m_solver.getPoint2D(eA->subEntities[0]);
                    pB = m_solver.getPoint2D(eA->subEntities[1]);
                    validPts = true;
                }
                else if (eA && eB && eA->kind == MxGcs::SketchEntityKind::Point2D && eB->kind == MxGcs::SketchEntityKind::Point2D)
                {
                    pA = m_solver.getPoint2D(eA->id);
                    pB = m_solver.getPoint2D(eB->id);
                    validPts = true;
                }
                else if (eA && eB && eA->kind == MxGcs::SketchEntityKind::Point2D && eB->kind == MxGcs::SketchEntityKind::Line2D && eB->subEntities.size() >= 2)
                {
                    pA = m_solver.getPoint2D(eA->id);
                    const QVector2D l0 = m_solver.getPoint2D(eB->subEntities[0]);
                    const QVector2D l1 = m_solver.getPoint2D(eB->subEntities[1]);
                    const QVector2D ld = l1 - l0;
                    const float t = QVector2D::dotProduct(pA - l0, ld) / std::max(ld.lengthSquared(), 1.0e-6f);
                    pB = l0 + ld * t;
                    validPts = true;
                }
                if (!validPts)
                    continue;

                QVector2D dir = pB - pA;
                if (c.entityC == 1) dir = QVector2D(pB.x() - pA.x(), 0.0f);
                if (c.entityC == 2) dir = QVector2D(0.0f, pB.y() - pA.y());
                QVector2D nrm = (dir.lengthSquared() > 1.0e-5f) ? QVector2D(-dir.y(), dir.x()).normalized() : QVector2D(0.0f, 1.0f);
                if (nrm.y() < -0.2f) nrm = -nrm;

                const QVector2D mid = 0.5f * (pA + pB);
                const QVector2D customOff(float(c.auxValueX), float(c.auxValueY));
                const QVector2D lblUv = (customOff.lengthSquared() > 1.0e-3f) ? (mid + customOff) : (mid + nrm * defaultOff);

                DimensionCallout2D dc;
                dc.constraintId = c.id;
                dc.kind = c.kind;
                dc.value = c.value;
                dc.isAutoPreview = c.isAutoPreview;
                dc.labelUv = lblUv;
                dc.labelWorld = m_plane.toWorld(lblUv);
                dc.displayText = QString::number(c.value, 'f', (std::abs(c.value - std::round(c.value)) < 1e-3) ? 1 : 2);
                list.push_back(std::move(dc));
            }
            else if (c.kind == MxGcs::ConstraintKind::DiameterOrRadius)
            {
                const auto* eA = m_solver.entity(c.entityA);
                if (!eA || eA->subEntities.empty())
                    continue;
                const QVector2D ctr = m_solver.getPoint2D(eA->subEntities[0]);
                const float r = static_cast<float>(m_solver.getCircleRadius(eA->id));
                const QVector2D customOff(float(c.auxValueX), float(c.auxValueY));
                QVector2D lblUv;
                if (customOff.lengthSquared() > 1.0f)
                {
                    lblUv = ctr + customOff;
                }
                else
                {
                    float ang = 0.68f; // ~39°
                    if (eA->kind == MxGcs::SketchEntityKind::Arc2D && eA->subEntities.size() >= 3)
                    {
                        const QVector2D s = m_solver.getPoint2D(eA->subEntities[1]) - ctr;
                        const QVector2D t = m_solver.getPoint2D(eA->subEntities[2]) - ctr;
                        float a0 = std::atan2(s.y(), s.x());
                        float a1 = std::atan2(t.y(), t.x());
                        while (a1 <= a0) a1 += float(kTwoPi);
                        ang = 0.5f * (a0 + a1);
                    }
                    const QVector2D radial(std::cos(ang), std::sin(ang));
                    lblUv = ctr + radial * (r + defaultOff * 0.85f);
                }

                DimensionCallout2D dc;
                dc.constraintId = c.id;
                dc.kind = c.kind;
                dc.value = c.value;
                dc.isDiameter = c.isDiameter;
                dc.isAutoPreview = c.isAutoPreview;
                dc.labelUv = lblUv;
                dc.labelWorld = m_plane.toWorld(lblUv);
                dc.displayText = (c.isDiameter ? QString::fromUtf8("\xC3\x98 ") : QStringLiteral("R "))
                               + QString::number(c.value, 'f', (std::abs(c.value - std::round(c.value)) < 1e-3) ? 1 : 2);
                list.push_back(std::move(dc));
            }
            else if (c.kind == MxGcs::ConstraintKind::Angle)
            {
                const auto* eA = m_solver.entity(c.entityA);
                const auto* eB = m_solver.entity(c.entityB);
                if (!eA || !eB || eA->subEntities.size() < 2 || eB->subEntities.size() < 2)
                    continue;
                const QVector2D a0 = m_solver.getPoint2D(eA->subEntities[0]);
                const QVector2D a1 = m_solver.getPoint2D(eA->subEntities[1]);
                const QVector2D b0 = m_solver.getPoint2D(eB->subEntities[0]);
                const QVector2D b1 = m_solver.getPoint2D(eB->subEntities[1]);
                QVector2D vtx = 0.25f * (a0 + a1 + b0 + b1);
                intersectInfiniteLines2D(a0, a1, b0, b1, vtx);
                const QVector2D uA = ((a0 + a1) * 0.5f - vtx).normalized();
                const QVector2D uB = ((b0 + b1) * 0.5f - vtx).normalized();
                QVector2D bis = uA + uB;
                if (bis.lengthSquared() < 1.0e-4f) bis = QVector2D(0.707f, 0.707f);
                bis.normalize();
                const QVector2D lblUv = vtx + bis * (defaultOff * 1.35f);

                DimensionCallout2D dc;
                dc.constraintId = c.id;
                dc.kind = c.kind;
                dc.value = c.value;
                dc.isAutoPreview = c.isAutoPreview;
                dc.labelUv = lblUv;
                dc.labelWorld = m_plane.toWorld(lblUv);
                dc.displayText = QString::number(c.value, 'f', 1) + QChar(0x00B0);
                list.push_back(std::move(dc));
            }
        }
        return list;
    }

    std::vector<ConstraintBadge2D> MxSketchDocument::collectConstraintBadges(float worldUnitsPerPixel) const
    {
        std::vector<ConstraintBadge2D> badges;
        if (m_is3D || !m_showConstraintBadges)
            return badges;

        const float px = std::clamp(worldUnitsPerPixel, 0.04f, 4.0f);
        const float badgeH   = std::clamp(px * 10.0f, 2.2f, 16.0f);
        const float badgeOff = std::clamp(px * 14.0f, 3.0f, 22.0f);

        std::unordered_map<uint32_t, int> entityBadgeSlot;
        auto pushBadge = [&](MxGcs::ConstraintId cid, MxGcs::EntityId eid, const QString& sym) {
            const auto* e = m_solver.entity(eid);
            if (!e) return;
            const int slot = entityBadgeSlot[eid]++;
            QVector2D baseUv(0.0f, 0.0f);
            QVector2D nrm(0.0f, 1.0f);
            if (e->kind == MxGcs::SketchEntityKind::Point2D)
            {
                baseUv = m_solver.getPoint2D(e->id);
                nrm = QVector2D(0.707f, 0.707f);
            }
            else if (e->kind == MxGcs::SketchEntityKind::Line2D && e->subEntities.size() >= 2)
            {
                const QVector2D a = m_solver.getPoint2D(e->subEntities[0]);
                const QVector2D b = m_solver.getPoint2D(e->subEntities[1]);
                baseUv = 0.5f * (a + b);
                const QVector2D d = b - a;
                if (d.lengthSquared() > 1.0e-5f)
                    nrm = QVector2D(-d.y(), d.x()).normalized();
            }
            else if ((e->kind == MxGcs::SketchEntityKind::Circle2D || e->kind == MxGcs::SketchEntityKind::Arc2D) && !e->subEntities.empty())
            {
                const QVector2D c = m_solver.getPoint2D(e->subEntities[0]);
                const float r = static_cast<float>(m_solver.getCircleRadius(e->id));
                baseUv = c + QVector2D(-0.707f * r, 0.707f * r);
                nrm = QVector2D(-0.707f, 0.707f);
            }
            else
            {
                return;
            }
            const QVector2D tangent(-nrm.y(), nrm.x());
            const QVector2D pos = baseUv + nrm * badgeOff + tangent * (float(slot) * badgeH * 1.75f);
            badges.push_back({cid, eid, pos, m_plane.toWorld(pos), sym});
        };

        for (const auto& c : m_solver.constraints())
        {
            switch (c.kind)
            {
            case MxGcs::ConstraintKind::Horizontal2D:        pushBadge(c.id, c.entityA, QStringLiteral("H")); break;
            case MxGcs::ConstraintKind::Vertical2D:          pushBadge(c.id, c.entityA, QStringLiteral("V")); break;
            case MxGcs::ConstraintKind::Tangent:             pushBadge(c.id, c.entityA, QStringLiteral("T")); break;
            case MxGcs::ConstraintKind::Perpendicular:       pushBadge(c.id, c.entityA, QString(QChar(0x22A5))); break;
            case MxGcs::ConstraintKind::Parallel:            pushBadge(c.id, c.entityA, QString(QChar(0x2225))); break;
            case MxGcs::ConstraintKind::Collinear:           pushBadge(c.id, c.entityA, QStringLiteral("COL")); break;
            case MxGcs::ConstraintKind::Concentric:          pushBadge(c.id, c.entityA, QString(QChar(0x25CE))); break;
            case MxGcs::ConstraintKind::EqualLengthOrRadius: pushBadge(c.id, c.entityA, QStringLiteral("=")); break;
            case MxGcs::ConstraintKind::Midpoint:            pushBadge(c.id, c.entityA, QStringLiteral("M")); break;
            case MxGcs::ConstraintKind::Symmetric:           pushBadge(c.id, c.entityA, QStringLiteral("SYM")); break;
            case MxGcs::ConstraintKind::Fixed:               pushBadge(c.id, c.entityA, QStringLiteral("FIX")); break;
            default: break;
            }
        }
        return badges;
    }

    MxGcs::ConstraintId MxSketchDocument::pickDimensionCallout(const QVector3D& rayOrig,
                                                               const QVector3D& rayDir,
                                                               float worldUnitsPerPixel) const
    {
        if (m_is3D || !m_showDimensions)
            return 0;
        QVector2D hitUv;
        if (!m_plane.intersectRay(rayOrig, rayDir.normalized(), hitUv))
            return 0;

        const float px = std::max(worldUnitsPerPixel, 0.05f);
        const auto callouts = collectDimensionCallouts(px);
        MxGcs::ConstraintId bestId = 0;
        float bestDist = px * 26.0f;
        for (const auto& dc : callouts)
        {
            const float halfW = std::max(px * 22.0f, float(dc.displayText.size()) * px * 5.8f);
            const float halfH = px * 12.0f;
            if (std::abs(hitUv.x() - dc.labelUv.x()) <= halfW && std::abs(hitUv.y() - dc.labelUv.y()) <= halfH)
            {
                const float d = (hitUv - dc.labelUv).length();
                if (d < bestDist)
                {
                    bestDist = d;
                    bestId = dc.constraintId;
                }
            }
        }
        return bestId;
    }

    void appendSketchAnnotationsToOverlay(const MxSketchDocument& sk,
                                          std::vector<MxGeo::RenderEdgeVertex>& outLines,
                                          float worldPerPx,
                                          bool isDarkTheme)
    {
        const auto& pl = sk.sketchPlane();
        const auto& solver = sk.solver();
        const float px = std::clamp(worldPerPx, 0.04f, 4.0f);

        // 1. 绘制驱动/自动预览尺寸标注（延伸界线 + 尺寸线 + 双向箭头；文字胶丸默认交由 D3D11 屏幕空间 QPainter 抗锯齿 HUD 通道渲染）
        if (sk.showDimensionsOnCanvas())
        {
            const uint32_t hardLineCol = isDarkTheme ? packAbgrCol(56, 189, 248, 228)  : packAbgrCol(3, 105, 161, 232);
            const uint32_t autoLineCol = isDarkTheme ? packAbgrCol(167, 139, 250, 198) : packAbgrCol(109, 40, 217, 196);
            const uint32_t dimTextCol  = isDarkTheme ? packAbgrCol(253, 224, 71, 255)  : packAbgrCol(180, 83, 9, 255);
            const uint32_t dimBoxCol   = isDarkTheme ? packAbgrCol(52, 211, 153, 195)  : packAbgrCol(13, 148, 136, 195);
            const float charH    = std::clamp(px * 12.5f, 2.6f, 22.0f);
            const float arrowLen = std::clamp(px * 8.5f,  1.8f, 14.0f);
            const float extGap   = std::clamp(px * 3.5f,  0.8f, 5.0f);
            const float extOver  = std::clamp(px * 5.0f,  1.2f, 8.0f);

            const auto callouts = sk.collectDimensionCallouts(px);
            for (const auto& dc : callouts)
            {
                const auto* c = solver.constraint(dc.constraintId);
                if (!c) continue;
                const uint32_t dimLineCol = dc.isAutoPreview ? autoLineCol : hardLineCol;

                if (c->kind == MxGcs::ConstraintKind::Distance)
                {
                    QVector2D pA, pB;
                    bool ok = false;
                    const auto* eA = solver.entity(c->entityA);
                    const auto* eB = solver.entity(c->entityB);
                    if (c->entityB == 0 && eA && eA->kind == MxGcs::SketchEntityKind::Line2D && eA->subEntities.size() >= 2)
                    {
                        pA = solver.getPoint2D(eA->subEntities[0]);
                        pB = solver.getPoint2D(eA->subEntities[1]);
                        ok = true;
                    }
                    else if (eA && eB && eA->kind == MxGcs::SketchEntityKind::Point2D && eB->kind == MxGcs::SketchEntityKind::Point2D)
                    {
                        pA = solver.getPoint2D(eA->id);
                        pB = solver.getPoint2D(eB->id);
                        ok = true;
                    }
                    if (ok && (pB - pA).length() > 1.0e-3f)
                    {
                        QVector2D dir = (pB - pA).normalized();
                        if (c->entityC == 1) dir = QVector2D((pB.x() >= pA.x()) ? 1.0f : -1.0f, 0.0f);
                        if (c->entityC == 2) dir = QVector2D(0.0f, (pB.y() >= pA.y()) ? 1.0f : -1.0f);
                        const QVector2D nrm(-dir.y(), dir.x());
                        const float offProj = QVector2D::dotProduct(dc.labelUv - 0.5f * (pA + pB), nrm);
                        const QVector2D offVec = nrm * offProj;
                        const QVector2D sideN = (offProj >= 0.0f) ? nrm : -nrm;

                        const QVector2D dA = pA + offVec;
                        const QVector2D dB = pB + offVec;
                        pushSeg2D(outLines, pl, pA + sideN * extGap, dA + sideN * extOver, dimLineCol);
                        pushSeg2D(outLines, pl, pB + sideN * extGap, dB + sideN * extOver, dimLineCol);

                        // 尺寸线留出中间数字空白区
                        const float span = QVector2D::dotProduct(dB - dA, dir);
                        const float textGapHalf = float(dc.displayText.size()) * charH * 0.45f + charH * 0.5f;
                        if (std::abs(span) > textGapHalf * 2.3f)
                        {
                            const QVector2D mA = dc.labelUv - dir * textGapHalf;
                            const QVector2D mB = dc.labelUv + dir * textGapHalf;
                            pushSeg2D(outLines, pl, dA, mA, dimLineCol);
                            pushSeg2D(outLines, pl, mB, dB, dimLineCol);
                        }
                        else
                        {
                            pushSeg2D(outLines, pl, dA, dB, dimLineCol);
                        }
                        drawArrowhead2D(outLines, pl, dA, -dir, arrowLen, dimLineCol);
                        drawArrowhead2D(outLines, pl, dB,  dir, arrowLen, dimLineCol);
                    }
                }
                else if (c->kind == MxGcs::ConstraintKind::DiameterOrRadius)
                {
                    const auto* eA = solver.entity(c->entityA);
                    if (eA && !eA->subEntities.empty())
                    {
                        const QVector2D ctr = solver.getPoint2D(eA->subEntities[0]);
                        const float r = static_cast<float>(solver.getCircleRadius(eA->id));
                        QVector2D radial = dc.labelUv - ctr;
                        radial = (radial.lengthSquared() > 1.0e-5f) ? radial.normalized() : QVector2D(0.777f, 0.629f);
                        const QVector2D rimPt = ctr + radial * r;
                        const float textGapHalf = float(dc.displayText.size()) * charH * 0.45f + charH * 0.5f;
                        const QVector2D leadEnd = dc.labelUv - radial * std::min(textGapHalf, std::max(0.0f, (dc.labelUv - rimPt).length() * 0.65f));
                        if (c->isDiameter && eA->kind == MxGcs::SketchEntityKind::Circle2D)
                        {
                            const QVector2D oppRim = ctr - radial * r;
                            pushSeg2D(outLines, pl, oppRim, rimPt, dimLineCol);
                            drawArrowhead2D(outLines, pl, oppRim, -radial, arrowLen, dimLineCol);
                        }
                        else
                        {
                            pushSeg2D(outLines, pl, ctr, rimPt, dimLineCol);
                        }
                        pushSeg2D(outLines, pl, rimPt, leadEnd, dimLineCol);
                        drawArrowhead2D(outLines, pl, rimPt, radial, arrowLen, dimLineCol);
                    }
                }

                if (!sk.useScreenSpaceAnnotationHud())
                    drawVectorStringCentered2D(outLines, pl, dc.labelUv, charH, dc.displayText, dimTextCol, true, dimBoxCol);
            }
        }

        // 2. 绘制持久几何关系徽标（默认交由屏幕空间 QPainter 抗锯齿 HUD 渲染，离线矢量回退模式保留笔画绘制）
        if (sk.showConstraintsOnCanvas() && !sk.useScreenSpaceAnnotationHud())
        {
            const uint32_t badgeCol = isDarkTheme ? packAbgrCol(125, 211, 252, 235) : packAbgrCol(2, 132, 199, 235);
            const uint32_t pillCol  = isDarkTheme ? packAbgrCol(56, 189, 248, 170)  : packAbgrCol(14, 116, 144, 175);
            const float badgeH = std::clamp(px * 9.5f, 2.0f, 15.0f);
            const float badgeOff = std::clamp(px * 13.0f, 2.8f, 20.0f);

            std::unordered_map<uint32_t, int> entityBadgeSlot;
            auto placeNearEntity = [&](MxGcs::EntityId eid, QChar sym) {
                const auto* e = solver.entity(eid);
                if (!e) return;
                const int slot = entityBadgeSlot[eid]++;
                QVector2D baseUv(0.0f, 0.0f);
                QVector2D nrm(0.0f, 1.0f);
                if (e->kind == MxGcs::SketchEntityKind::Point2D)
                {
                    baseUv = solver.getPoint2D(e->id);
                    nrm = QVector2D(0.707f, 0.707f);
                }
                else if (e->kind == MxGcs::SketchEntityKind::Line2D && e->subEntities.size() >= 2)
                {
                    const QVector2D a = solver.getPoint2D(e->subEntities[0]);
                    const QVector2D b = solver.getPoint2D(e->subEntities[1]);
                    baseUv = 0.5f * (a + b);
                    const QVector2D d = b - a;
                    if (d.lengthSquared() > 1.0e-5f)
                        nrm = QVector2D(-d.y(), d.x()).normalized();
                }
                else if ((e->kind == MxGcs::SketchEntityKind::Circle2D || e->kind == MxGcs::SketchEntityKind::Arc2D) && !e->subEntities.empty())
                {
                    const QVector2D c = solver.getPoint2D(e->subEntities[0]);
                    const float r = static_cast<float>(solver.getCircleRadius(e->id));
                    baseUv = c + QVector2D(-0.707f * r, 0.707f * r);
                    nrm = QVector2D(-0.707f, 0.707f);
                }
                else
                {
                    return;
                }
                const QVector2D tangent(-nrm.y(), nrm.x());
                const QVector2D pos = baseUv + nrm * badgeOff + tangent * (float(slot) * badgeH * 1.6f);
                drawVectorStringCentered2D(outLines, pl, pos, badgeH, QString(sym), badgeCol, true, pillCol);
            };

            for (const auto& c : solver.constraints())
            {
                switch (c.kind)
                {
                case MxGcs::ConstraintKind::Horizontal2D:        placeNearEntity(c.entityA, QLatin1Char('H')); break;
                case MxGcs::ConstraintKind::Vertical2D:          placeNearEntity(c.entityA, QLatin1Char('V')); break;
                case MxGcs::ConstraintKind::Tangent:             placeNearEntity(c.entityA, QLatin1Char('T')); break;
                case MxGcs::ConstraintKind::Perpendicular:       placeNearEntity(c.entityA, QChar(0x22A5));    break;
                case MxGcs::ConstraintKind::Parallel:            placeNearEntity(c.entityA, QChar(0x2225));    break;
                case MxGcs::ConstraintKind::Collinear:           placeNearEntity(c.entityA, QLatin1Char('C')); break;
                case MxGcs::ConstraintKind::Concentric:          placeNearEntity(c.entityA, QChar(0x25CE));    break;
                case MxGcs::ConstraintKind::EqualLengthOrRadius: placeNearEntity(c.entityA, QLatin1Char('=')); break;
                case MxGcs::ConstraintKind::Midpoint:            placeNearEntity(c.entityA, QLatin1Char('M')); break;
                case MxGcs::ConstraintKind::Symmetric:           placeNearEntity(c.entityA, QLatin1Char('S')); break;
                case MxGcs::ConstraintKind::Fixed:               placeNearEntity(c.entityA, QLatin1Char('F')); break;
                default: break;
                }
            }
        }
    }
} // namespace MxSketch
