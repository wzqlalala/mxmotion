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
        MxGcs::EntityId centerPt = 0;
    };

    struct SlotEntities
    {
        MxGcs::EntityId centerA = 0, centerB = 0;
        MxGcs::EntityId axisLine = 0;
        MxGcs::EntityId sideLine1 = 0, sideLine2 = 0;
        MxGcs::EntityId arcA = 0, arcB = 0;
    };

    struct SketchSnapResult
    {
        QVector2D uv{0.0f, 0.0f};
        QString snapLabel;
        MxGcs::EntityId snappedPointId = 0;
        MxGcs::EntityId snappedCurveId = 0;
        bool snapped = false;
    };

    struct DimensionCallout2D
    {
        MxGcs::ConstraintId constraintId = 0;
        MxGcs::ConstraintKind kind = MxGcs::ConstraintKind::Distance;
        double value = 0.0;
        bool isDiameter = false;
        bool isAutoPreview = false;
        QVector2D labelUv{0.0f, 0.0f};
        QVector3D labelWorld{0.0f, 0.0f, 0.0f};
        QString displayText;
    };

    struct ConstraintBadge2D
    {
        MxGcs::ConstraintId constraintId = 0;
        MxGcs::EntityId entityId = 0;
        QVector2D badgeUv{0.0f, 0.0f};
        QVector3D badgeWorld{0.0f, 0.0f, 0.0f};
        QString symbolText;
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
        bool isVisible() const { return m_visible; }
        void setVisible(bool visible) { m_visible = visible; }

        const SketchPlane& sketchPlane() const { return m_plane; }
        void setSketchPlane(const SketchPlane& pl) { m_plane = pl; ++m_geoStamp; }
        void flipPlaneNormal();
        void setPlaneFromDatum(int datumIndex /*0=XY, 1=XZ, 2=YZ*/, float offsetMm = 0.0f);
        bool setPlaneFromDatumObject(const MxGeo::DatumObject& datum);
        bool setPlaneFromPickedFace(const MxGeo::SmartPickHit& faceHit);
        bool setPlaneFromDocumentFace(const MxGeo::MxAssemblyDocument& doc,
                                      const MxGeo::SmartPickHit& faceHit,
                                      float explosionFactor = 0.0f);

        // 画布可视化开关与创建自动标尺开关（封闭区域半透明着色、画布尺寸线/数值、几何约束关系徽标、连续自动标注）
        bool showShadedRegions() const { return m_showShadedRegions; }
        void setShowShadedRegions(bool on) { m_showShadedRegions = on; }
        bool showDimensionsOnCanvas() const { return m_showDimensions; }
        void setShowDimensionsOnCanvas(bool on) { m_showDimensions = on; }
        bool showConstraintsOnCanvas() const { return m_showConstraintBadges; }
        void setShowConstraintsOnCanvas(bool on) { m_showConstraintBadges = on; }
        bool autoDimensionOnCreate() const { return m_autoDimensionOnCreate; }
        void setAutoDimensionOnCreate(bool on) { m_autoDimensionOnCreate = on; }
        bool useScreenSpaceAnnotationHud() const { return m_useScreenSpaceAnnotHud; }
        void setUseScreenSpaceAnnotationHud(bool on) { m_useScreenSpaceAnnotHud = on; }

        void bumpGeometryStamp() { ++m_geoStamp; }
        uint64_t geometryStamp() const { return m_geoStamp; }

        // 3D 空间草图辅助构造平面切换（等同于 Tab 切换 XY / YZ / ZX 正交引导面）
        int active3DGuidePlane() const { return m_guidePlane3D; }
        void cycle3DGuidePlane() { m_guidePlane3D = (m_guidePlane3D + 1) % 3; }

        MxGcs::MxGcsSolver& solver() { return m_solver; }
        const MxGcs::MxGcsSolver& solver() const { return m_solver; }
        const MxGcs::SolveDiagnosis& lastDiagnosis() const { return m_lastDiag; }

        // ==================== 二维平面草图快捷构造（自动端点捕捉与几何约束注入） ====================
        MxGcs::EntityId findOrAddPoint2D(double u, double v, double snapRadiusMm = 1.5, bool fixed = false);
        MxGcs::EntityId addLineSegment2D(double u1, double v1, double u2, double v2, bool construction = false);
        RectangleEntities addRectangle2D(double uMin, double vMin, double uMax, double vMax, bool anchorOriginCorner = false, bool construction = false);
        RectangleEntities addCenterRectangle2D(double cu, double cv, double widthMm, double heightMm, bool construction = false);
        MxGcs::EntityId addCircle2D(double cu, double cv, double radius, bool construction = false);
        MxGcs::EntityId addCircleBy3Points2D(const QVector2D& p1, const QVector2D& p2, const QVector2D& p3, bool construction = false);
        MxGcs::EntityId addArc2D(double cu, double cv, double radius, double startDeg, double endDeg, bool construction = false);
        MxGcs::EntityId addArcBy3Points2D(const QVector2D& pStart, const QVector2D& pOnArc, const QVector2D& pEnd, bool construction = false);
        MxGcs::EntityId addTangentArcFromEndpoint2D(const QVector2D& startUv, const QVector2D& startTangentDir, const QVector2D& endUv, bool construction = false);
        SlotEntities addStraightSlot2D(const QVector2D& centerA, const QVector2D& centerB, double widthMm, bool construction = false);
        std::vector<MxGcs::EntityId> addRegularPolygon2D(const QVector2D& centerUv, double radiusMm, int numSides, double rotationRad = 0.0, bool inscribed = true, bool construction = false);
        MxGcs::EntityId addEllipse2D(const QVector2D& centerUv, double majorRadiusMm, double minorRadiusMm, double angleRad = 0.0, bool construction = false);
        std::vector<MxGcs::EntityId> addSmoothSpline2D(const std::vector<QVector2D>& controlPoints);

        // ==================== 二维曲线编辑与外部三维 B-Rep 边/面环投影 ====================
        bool deleteSketchEntity(MxGcs::EntityId entityId);
        bool toggleEntityConstruction(MxGcs::EntityId entityId);
        bool quickTrimAt2D(const QVector2D& clickUv, double pickTolMm = 5.0);
        bool quickExtendAt2D(const QVector2D& clickUv, double pickTolMm = 5.0);
        bool makeCorner2D(MxGcs::EntityId lineAId,
                          const QVector2D& keepClickAUv,
                          MxGcs::EntityId lineBId,
                          const QVector2D& keepClickBUv,
                          QString* outError = nullptr);
        bool makeCornerAtPoint2D(const QVector2D& clickUv, double pickTolMm = 10.0, QString* outError = nullptr);
        MxGcs::EntityId filletCorner2D(MxGcs::EntityId lineAId, MxGcs::EntityId lineBId, double radiusMm, QString* outError = nullptr);
        MxGcs::EntityId filletAtPoint2D(const QVector2D& clickUv, double radiusMm, double pickTolMm = 8.0, QString* outError = nullptr);
        MxGcs::EntityId chamferCorner2D(MxGcs::EntityId lineAId, MxGcs::EntityId lineBId, double dist1Mm, double dist2Mm, QString* outError = nullptr);
        MxGcs::EntityId chamferAtPoint2D(const QVector2D& clickUv, double dist1Mm, double dist2Mm, double pickTolMm = 8.0, QString* outError = nullptr);
        std::vector<MxGcs::EntityId> offsetCurves2D(const std::vector<MxGcs::EntityId>& sourceIds, double signedOffsetMm);
        std::vector<MxGcs::EntityId> mirrorCurves2D(const std::vector<MxGcs::EntityId>& sourceIds, MxGcs::EntityId mirrorAxisLineId);
        std::vector<MxGcs::EntityId> patternCurvesLinear2D(const std::vector<MxGcs::EntityId>& sourceIds, int countU, double pitchUMm, int countV = 1, double pitchVMm = 0.0);
        std::vector<MxGcs::EntityId> patternCurvesCircular2D(const std::vector<MxGcs::EntityId>& sourceIds, const QVector2D& centerUv, int totalCount, double totalSpanDeg = 360.0);

        // 投影外部三维零件孔心、顶点、拓扑边或整个平面边界环至二维草图平面
        MxGcs::EntityId projectExternalPointTo2D(const QVector3D& worldPoint);
        std::vector<MxGcs::EntityId> projectExternalBRepTo2D(const MxGeo::MxAssemblyDocument& doc,
                                                             const MxGeo::SmartPickHit& hit,
                                                             bool asConstruction = false,
                                                             float explosionFactor = 0.0f);

        // 智能特征点捕捉（原点 / 端点 / 圆心 / 中点 / 象限点 / 曲线交点 / 曲线上点）
        SketchSnapResult snapCursor2D(const QVector2D& rawUv, float snapTolMm) const;

        // ==================== 三维空间草图快捷构造（空间折线管路与三维 B 样条） ====================
        MxGcs::EntityId addPoint3D(const QVector3D& worldPt, bool fixed = false);
        MxGcs::EntityId addLineSegment3D(MxGcs::EntityId p1, MxGcs::EntityId p2, int parallelAxis = -1);
        std::vector<MxGcs::EntityId> addSpatialPolyline3D(const std::vector<QVector3D>& waypoints,
                                                          bool autoLockOrthogonalAxes = true,
                                                          bool fixStartEnd = false);
        MxGcs::EntityId addSpatialSpline3D(const std::vector<QVector3D>& controlPoints);

        // 触发自研约束求解并刷新每个图元的 DOF 状态诊断
        MxGcs::SolveDiagnosis solveAndDiagnose();

        // 屏幕射线最近草图点 / 圆周半径拖拽拾取 / 任意草图图元（点、直线、圆、圆弧）拾取
        MxGcs::EntityId pickNearestSketchPoint(const QVector3D& rayOrig,
                                               const QVector3D& rayDir,
                                               float maxWorldDistMm = 5.0f) const;
        MxGcs::EntityId pickNearestCircleRim2D(const QVector3D& rayOrig,
                                               const QVector3D& rayDir,
                                               float maxWorldDistMm = 6.0f,
                                               QVector2D* outPlaneUv = nullptr) const;
        MxGcs::EntityId pickNearestSketchEntity(const QVector3D& rayOrig,
                                                const QVector3D& rayDir,
                                                float maxWorldDistMm = 6.0f) const;

        // 连续自动尺寸标注与交互式快速尺寸（象限自适应识别水平/竖直/对齐/直径/半径/夹角）
        MxGcs::ConstraintId attachCircleDimension2D(MxGcs::EntityId circleOrArcId, bool asDiameter, bool isAutoPreview);
        void attachRectangleDimensions2D(const RectangleEntities& rect, double widthMm, double heightMm, bool isAutoPreview);
        MxGcs::ConstraintId attachLineLengthDimension2D(MxGcs::EntityId lineId, int orthoAxis, bool isAutoPreview);
        void attachSlotDimensions2D(const SlotEntities& slot, double axisLenMm, double widthMm, bool isAutoPreview);
        MxGcs::ConstraintId createRapidDimension2D(MxGcs::EntityId entityA,
                                                   MxGcs::EntityId entityB,
                                                   const QVector2D& placementUv,
                                                   int forcedMode = -1,
                                                   bool isAutoPreview = false);

        // 生成用于 bgfx D3D11 实时绘制的矢量线段缓冲（含基准网格、构造虚线、尺寸界线/箭头/数值及几何约束徽标）
        void buildViewportOverlayLines(std::vector<MxGeo::RenderEdgeVertex>& outLines,
                                       bool drawSketchGrid = true,
                                       const std::vector<MxGcs::EntityId>* selectedEntities = nullptr,
                                       float worldUnitsPerPixel = 0.35f) const;

        // 生成完成草图后的三维视口纯净曲线（不含二维背景网格、着色域与尺寸徽标杂讯，支持选中/悬停高亮与显隐控制）
        void buildFinished3DOverlayLines(std::vector<MxGeo::RenderEdgeVertex>& outLines,
                                         bool isSelected,
                                         bool isHovered,
                                         float worldUnitsPerPixel = 0.35f) const;

        // 计算当前草图图元的真实世界空间三维包围盒（供相机自适应视图与裁剪面包含完成态草图）
        MxGeo::BBox3D computeWorldBounds() const;

        // 生成闭合轮廓半透明着色三角网格（自动扣除内孔环，按几何修订号缓存零帧耗）
        void buildShadedProfileTriangles(std::vector<MxGeo::RenderSolidVertex>& outTris) const;

        // 提取画布尺寸标注热点与几何约束徽标列表并支持射线拾取（点击视口尺寸胶丸直接原位改参！）
        std::vector<DimensionCallout2D> collectDimensionCallouts(float worldUnitsPerPixel = 0.35f) const;
        std::vector<ConstraintBadge2D> collectConstraintBadges(float worldUnitsPerPixel = 0.35f) const;
        MxGcs::ConstraintId pickDimensionCallout(const QVector3D& rayOrig,
                                                 const QVector3D& rayDir,
                                                 float worldUnitsPerPixel = 0.35f) const;

        // ==================== 草图转精确 OCCT 7.9.1 三维 B-Rep 实体特征 ====================
        // 提取二维闭合轮廓面（自动识别外轮廓 Wire 与内部圆孔/内环孔洞 Wire！）
        TopoDS_Shape buildPlanarProfileFace(QString& outError) const;

        // 提取二维开放/闭合轮廓线框或三维空间草图引导脊线 Wire（供引导扫掠与加强筋使用）
        TopoDS_Shape buildCurveWireWorld(QString& outError) const;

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
        bool m_visible = true;
        bool m_showShadedRegions = true;
        bool m_showDimensions = true;
        bool m_showConstraintBadges = true;
        bool m_autoDimensionOnCreate = true;
        bool m_useScreenSpaceAnnotHud = true;
        int m_guidePlane3D = 0; // 0=XY, 1=XZ, 2=YZ
        SketchPlane m_plane;
        MxGcs::MxGcsSolver m_solver;
        MxGcs::SolveDiagnosis m_lastDiag;
        uint64_t m_geoStamp = 1;
        mutable uint64_t m_cachedShadedStamp = 0;
        mutable uint32_t m_cachedShadedTheme = 99;
        mutable std::vector<MxGeo::RenderSolidVertex> m_cachedShadedTris;
    };
} // namespace MxSketch
