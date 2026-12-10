#pragma once

#include "GcsSolver/MxGcsSolver.h"
#include "GeoKernel/MxAssemblyDocument.h"

#include <QString>
#include <QVector2D>
#include <QVector3D>
#include <TopoDS_Shape.hxx>

#include <cstdint>
#include <vector>

namespace MxSketch
{
    struct SketchPlane
    {
        QVector3D origin{0.0f, 0.0f, 0.0f};
        QVector3D xAxis{1.0f, 0.0f, 0.0f};
        QVector3D yAxis{0.0f, 1.0f, 0.0f};
        QVector3D normal{0.0f, 0.0f, 1.0f};

        QVector3D toWorld(const QVector2D& uv) const
        {
            return origin + xAxis * uv.x() + yAxis * uv.y();
        }

        QVector2D toLocal(const QVector3D& worldPt) const
        {
            const QVector3D d = worldPt - origin;
            return QVector2D(QVector3D::dotProduct(d, xAxis),
                             QVector3D::dotProduct(d, yAxis));
        }

        bool intersectRay(const QVector3D& rayOrig, const QVector3D& rayDir, QVector2D& outUv, QVector3D* outWorld = nullptr) const
        {
            const float denom = QVector3D::dotProduct(rayDir, normal);
            if (std::abs(denom) < 1e-6f)
                return false;
            const float t = QVector3D::dotProduct(origin - rayOrig, normal) / denom;
            if (t < 0.0f)
                return false;
            const QVector3D wp = rayOrig + rayDir * t;
            if (outWorld)
                *outWorld = wp;
            outUv = toLocal(wp);
            return true;
        }
    };

    struct RectangleEntities
    {
        MxGcs::EntityId p0 = 0, p1 = 0, p2 = 0, p3 = 0;
        MxGcs::EntityId bottomLine = 0, rightLine = 0, topLine = 0, leftLine = 0;
    };

    class MxSketchDocument
    {
    public:
        explicit MxSketchDocument(const QString& name = QStringLiteral("草图_1"), bool is3D = false);

        void clear(bool is3D = false);

        QString name() const { return m_name; }
        void setName(const QString& n) { m_name = n; }

        bool is3DSketch() const { return m_is3D; }
        bool isActiveInViewport() const { return m_activeInViewport; }
        void setActiveInViewport(bool active) { m_activeInViewport = active; }

        const SketchPlane& sketchPlane() const { return m_plane; }
        void setPlaneFromDatum(int datumIndex /*0=XY, 1=XZ, 2=YZ*/, float offsetMm = 0.0f);
        bool setPlaneFromPickedFace(const MxGeo::SmartPickHit& faceHit);

        // 3D 空间草图辅助构造平面切换（等同于 Tab 切换 XY / YZ / ZX 正交引导面）
        int active3DGuidePlane() const { return m_guidePlane3D; }
        void cycle3DGuidePlane() { m_guidePlane3D = (m_guidePlane3D + 1) % 3; }

        MxGcs::MxGcsSolver& solver() { return m_solver; }
        const MxGcs::MxGcsSolver& solver() const { return m_solver; }
        const MxGcs::SolveDiagnosis& lastDiagnosis() const { return m_lastDiag; }

        // ==================== 二维平面草图快捷构造（自动端点捕捉与几何约束注入） ====================
        MxGcs::EntityId findOrAddPoint2D(double u, double v, double snapRadiusMm = 1.5, bool fixed = false);
        MxGcs::EntityId addLineSegment2D(double u1, double v1, double u2, double v2, bool construction = false);
        RectangleEntities addRectangle2D(double uMin, double vMin, double uMax, double vMax, bool anchorOriginCorner = false);
        MxGcs::EntityId addCircle2D(double cu, double cv, double radius, bool construction = false);
        MxGcs::EntityId addArc2D(double cu, double cv, double radius, double startDeg, double endDeg);

        // 投影外部三维零件孔心或顶点为草图固定参考锚点
        MxGcs::EntityId projectExternalPointTo2D(const QVector3D& worldPoint);

        // ==================== 三维空间草图快捷构造（空间折线管路与三维 B 样条） ====================
        MxGcs::EntityId addPoint3D(const QVector3D& worldPt, bool fixed = false);
        MxGcs::EntityId addLineSegment3D(MxGcs::EntityId p1, MxGcs::EntityId p2, int parallelAxis = -1);
        std::vector<MxGcs::EntityId> addSpatialPolyline3D(const std::vector<QVector3D>& waypoints,
                                                          bool autoLockOrthogonalAxes = true,
                                                          bool fixStartEnd = false);
        MxGcs::EntityId addSpatialSpline3D(const std::vector<QVector3D>& controlPoints);

        // 触发自研约束求解并刷新每个图元的 DOF 状态诊断
        MxGcs::SolveDiagnosis solveAndDiagnose();

        // 屏幕射线最近草图点拾取（用于视口交互拖拽欠约束草图连杆/顶点）
        MxGcs::EntityId pickNearestSketchPoint(const QVector3D& rayOrig,
                                               const QVector3D& rayDir,
                                               float maxWorldDistMm = 5.0f) const;

        // 生成用于 bgfx D3D11 实时绘制的矢量线段缓冲（含草图基准网格 + 欠约束蓝/全约束绿/过约束红图元 + 约束标记）
        void buildViewportOverlayLines(std::vector<MxGeo::RenderEdgeVertex>& outLines,
                                       bool drawSketchGrid = true) const;

        // ==================== 草图转精确 OCCT 7.9.1 三维 B-Rep 实体特征 ====================
        // 提取二维闭合轮廓面（自动识别外轮廓 Wire 与内部圆孔/内环孔洞 Wire！）
        TopoDS_Shape buildPlanarProfileFace(QString& outError) const;

        // 二维草图拉伸成体（支持单向拉伸与双向对称中面拉伸）
        TopoDS_Shape extrudeToSolid(double depthMm, bool symmetricMidplane, QString& outError) const;

        // 二维草图绕草图内指定构造轴线旋转成体
        TopoDS_Shape revolveToSolid(MxGcs::EntityId axisLine2DId, double angleDeg, QString& outError) const;

        // 三维空间草图沿路径扫掠圆截面实心轴或空心液压管路（支持折线拐角自动圆弧倒圆 bendRadiusMm！）
        TopoDS_Shape sweep3DPipeToSolid(double outerRadiusMm,
                                        double innerRadiusMm,
                                        double bendFilletRadiusMm,
                                        QString& outError) const;

        QString statusSummaryText() const;

    private:
        QString m_name;
        bool m_is3D = false;
        bool m_activeInViewport = false;
        int m_guidePlane3D = 0; // 0=XY, 1=XZ, 2=YZ
        SketchPlane m_plane;
        MxGcs::MxGcsSolver m_solver;
        MxGcs::SolveDiagnosis m_lastDiag;
    };
} // namespace MxSketch
