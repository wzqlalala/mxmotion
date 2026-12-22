#pragma once

#include "GeoKernel/MxAssemblyDocument.h"

#include <QColor>
#include <QImage>
#include <QMatrix4x4>
#include <QString>
#include <QVector3D>

#include <cstdint>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace MxRender
{
    enum class ContourColormapKind : uint8_t
    {
        CaeRainbow  = 0, // 经典工业 CAE 12 级彩虹色标（深蓝 -> 青 -> 翠绿 -> 黄 -> 橙 -> 鲜红）
        Turbo       = 1, // 感知均匀高对比度光谱色标
        Viridis     = 2, // 科研级 Viridis 色标
        CoolWarm    = 3, // 双极正负对称色标（蓝负 <-> 银白零 <-> 红正，适于正应力/主应力分量）
        MeshQuality = 4  // 有限元单元质量色标（0.0 深红差 -> 0.28 琥珀橙 -> 0.55 柠檬黄 -> 1.0 翠绿优）
    };

    QColor sampleContourColormap(double t01,
                                 ContourColormapKind kind,
                                 bool discreteBands = true,
                                 int bandCount = 12);

    struct DeformedBodyRenderBatch
    {
        int bodyId = -1;
        std::vector<MxGeo::RenderSolidVertex> solidTris;
        std::vector<MxGeo::RenderEdgeVertex>  wireLines;
        bool hasScalarField = true;
        bool hasHotspot = false;
        QVector3D hotspotWorldPos{0.0f, 0.0f, 0.0f};
    };

    struct JointGlyph3D
    {
        enum class Kind : uint8_t
        {
            Revolute = 0,
            Prismatic,
            Cylindrical,
            Spherical,
            Fixed,
            Universal,
            ConstantVelocity,
            Screw,
            Planar,
            PointLine,
            PointPlane,
            PointOnSurface,
            PointOnCurve,
            CurveOnCurve,
            Parallel,
            Perpendicular,
            Direction,
            Gear,               // 1:1 原版 buildGearCouplingSymbol（支持正外啮合与负内啮合）
            GearRack,           // 1:1 原版 buildRackPinionCouplingSymbol
            CableCoupling,      // 绳索耦合双滑轮与切线连接符号
            DriveRotary,        // 1:1 原版 createOrUpdateDriveSymbol(isRotation=true) 蓝 (0,120,255)
            DriveLinear,        // 1:1 原版 createOrUpdateDriveSymbol(isRotation=false) 蓝 (0,120,255)
            TranslationalSpring,// 1:1 原版 buildTranslationalSpringSymbolImpl（6折线弹簧 + 可选 C-T 阻尼筒，蓝 0,128,255）
            TorsionSpring,      // 1:1 原版 buildTorsionalSpringSymbolImpl（u-v 并联回路弹簧 + 可选 C-T 阻尼筒，橙 255,128,0）
            Bushing,            // 1:1 原版 buildBushingSymbol（双端同心环 + 4条正弦波纹橡胶母线，金褐 204,153,0）
            Gravity,            // 1:1 原版 createOrUpdateGravitySymbol（三环质心球 + 立体箭头 + 三维 "G" 标识，橙红 230,95,0）
            MarkerTriad,
            StrainProbe,
            Generic
        } kind = Kind::Revolute;

        QVector3D originWorld{0.0f, 0.0f, 0.0f};
        QVector3D secondOriginWorld{0.0f, 0.0f, 0.0f}; // 耦合副第二运动副原点
        QVector3D axisWorld{0.0f, 0.0f, 1.0f};
        QVector3D secondaryAxisWorld{1.0f, 0.0f, 0.0f};
        QVector3D tertiaryAxisWorld{0.0f, 1.0f, 0.0f};   // 万向节基本体自旋轴
        QVector3D quaternaryAxisWorld{0.0f, 0.0f, 1.0f}; // 万向节基本体十字销轴
        double    paramValue = 1.0;                      // 齿轮传动比 ratio 或齿条每弧度位移
        bool      dampingEnabled = false;                // 弹簧是否叠加同轴/并联 C-T 型阻尼缸筒与活塞
        float     scaleMm = 14.0f;                       // 原版 computeSceneScale 世界基础尺度
        bool      highlighted = false;
        QString   entityCollection;
        int       entityId = -1;
    };

    struct HelicalSpring3D
    {
        QVector3D endAWorld{0.0f, 0.0f, 0.0f};
        QVector3D endBWorld{0.0f, 0.0f, 30.0f};
        float coilRadiusMm = 5.5f;
        float sceneScaleMm = 14.0f;
        int   coilTurns = 6;
        bool  dampingEnabled = true; // 1:1 原版体点弹簧：启用阻尼时在 I->J 连线上同轴绘制 C-T 型阻尼缸与活塞
        QColor color{0, 128, 255};
        bool highlighted = false;
        QString entityCollection;
        int entityId = -1;
    };

    struct ForceVectorGlyph3D
    {
        QVector3D originWorld{0.0f, 0.0f, 0.0f};
        QVector3D directionWorld{0.0f, 0.0f, -1.0f};
        float sceneScaleMm = 14.0f;
        float lengthMm = 28.0f;
        bool isTorque = false;
        bool highlighted = false;
        QColor color{204, 153, 0};
        QString entityCollection;
        int entityId = -1;
    };

    struct SpanOverlayGlyph3D
    {
        enum class Kind : uint8_t
        {
            HydraulicCylinder = 0,
            TensionCable,
            SoftStop,
            GearCouplingLink,
            DistanceSensor,
            ClearanceVector
        } kind = Kind::HydraulicCylinder;

        QVector3D pointAWorld{0.0f, 0.0f, 0.0f};
        QVector3D pointBWorld{0.0f, 0.0f, 40.0f};
        float scaleMm = 12.0f;
        QColor color{46, 152, 224};
        bool highlighted = false;
        bool isPreloaded = false;
        bool isSlack = false;
        QString entityCollection;
        int entityId = -1;
    };

    // 线缆预览。扁缆沿用求解前的截面网格，离散节点和夹持标记只在编辑时显示。
    struct CableRouteGlyph3D
    {
        std::vector<QVector3D> centerlinePoints;
        std::vector<QVector3D> feaNodePoints;
        std::vector<QVector3D> sectionTriangles;
        QVector3D anchorI{0.0f, 0.0f, 0.0f};
        QVector3D anchorJ{0.0f, 0.0f, 0.0f};
        std::vector<QVector3D> clampPoints;
        float radiusMm = 3.0f;
        bool bendWarning = false;
        bool isAncf = false;
        bool selected = false;
        bool toleranceEnvelope = false;
    bool isBranch = false;
    bool freeI = false;
    bool freeJ = false;
        QString entityCollection;
        int entityId = -1;
    };

    struct PulleySheaveGlyph3D
    {
        QVector3D center{0.0f, 0.0f, 0.0f};
        QVector3D axis{0.0f, 0.0f, 1.0f};
        float radiusMm = 10.0f;
        int wrapSide = 1;
        QVector3D reactionForceN{0.0f, 0.0f, 0.0f};
    };

    // 滑轮拉索三维可视化图元（三维带槽轮盘 + 轴销 + 绕绳包角段 + 滑轮轴承反力矢量）
    struct PulleyCableGlyph3D
    {
        QVector3D anchorI{0.0f, 0.0f, 0.0f};
        QVector3D anchorJ{0.0f, 0.0f, 0.0f};
        std::vector<PulleySheaveGlyph3D> pulleys;
        std::vector<QVector3D> cablePathPoints;
        float cableRadiusMm = 2.0f;
        bool isSlack = false;
        bool selected = false;
        QString entityCollection;
        int entityId = -1;
    };

    struct TrajectoryTrail3D
    {
        std::vector<QVector3D> points;
        int activePointIndex = -1;
        QColor color{32, 168, 232};
    };

    struct ContourLegendHudState
    {
        bool visible = false;
        QString quantityTitle;   // 例如: "Von Mises 等效应力"
        QString unitText;        // 例如: "MPa"
        QString timeStepBanner;  // 例如: "时间: 0.350 s  [帧 36/101]  变形放大: 25×"
        QString hotspotBanner;   // 例如: "峰值热点: 148.6 MPa"
        float minValue = 0.0f;
        float maxValue = 1.0f;
        ContourColormapKind colormap = ContourColormapKind::CaeRainbow;
        bool discreteBands = true;
        int bandCount = 12;

        uint64_t contentHash(bool darkTheme, int targetHeightPx) const;
    };

    struct ClearanceVisualOverlay
    {
        bool active = false;
        bool isInterference = false;
        bool isWarning = false;
        bool showCalloutHud = false;
        double signedDistMm = 0.0;
        double proxyVolumeMm3 = 0.0;
        QVector3D anchorWorld{0.0f, 0.0f, 0.0f};
        MxGeo::BBox3D focusBounds;
        std::vector<MxGeo::RenderSolidVertex> overlapSolidTris;
        QString titleText;
        QString subtitleText;

        void clear()
        {
            active = false;
            isInterference = false;
            isWarning = false;
            showCalloutHud = false;
            signedDistMm = 0.0;
            proxyVolumeMm3 = 0.0;
            anchorWorld = QVector3D(0.0f, 0.0f, 0.0f);
            focusBounds = MxGeo::BBox3D{};
            overlapSolidTris.clear();
            titleText.clear();
            subtitleText.clear();
        }
    };

    // 可视化只接收已换算的读数与世界坐标，不持有求解器或工程对象。
    struct MeasurementLabel {
        QString text;
        bool anchored=false, span=false;
        QVector3D a,b;
        bool force=false, directionOnly=false;
        QVector3D forceN;
        QString reading;       // 保留完整的数值及单位，长名称可单独省略。
        double rulerValue=0.;  // 当前显示单位的未取整读数，允许有向距离为负。
    };

    // 前后处理大一统动态场景叠加态（挂载于 SceneSelectionState，零侵入前处理渲染）
    struct UnifiedPostRenderState
    {
        bool postAnimationActive = false;
        MxGeo::BBox3D playbackBounds;

        // 刚体实例 O(1) 动态位姿覆盖表 (nodeId -> T_post_world)；零顶点重传！
        std::unordered_map<uint32_t, QMatrix4x4> postNodeWorldMatrices;

        // 后处理临时分层透明度覆盖表 (nodeId -> alpha in [0.08, 1.0])；不修改文档原始 transparencyPercent，自动走 WBOIT
        std::unordered_map<uint32_t, float> postNodeOpacityOverrides;

        // 已被柔性体变形网格接管显示的装配叶子节点集合（自动隐藏其原始未变形刚体外壳）
        std::unordered_set<uint32_t> hiddenRigidNodeIds;

        // 柔性体动态变形+物理量云图网格批次（含实时锯齿剖切面）
        std::vector<DeformedBodyRenderBatch> deformedFlexBatches;
        bool showDeformedWireframe = true;

        // 三维多体运动副、实时伸缩螺旋弹簧、外力/反力矢量与质心/测点轨迹线
        bool showMultibodySymbols = true;
        std::vector<JointGlyph3D>        jointGlyphs;
        std::vector<HelicalSpring3D>     springs;
        std::vector<ForceVectorGlyph3D>  forceVectors;
        std::vector<SpanOverlayGlyph3D>  spanGlyphs;
        std::vector<CableRouteGlyph3D>   cableRoutes;
        std::vector<PulleyCableGlyph3D>  pulleyCables;
        std::vector<TrajectoryTrail3D>   trajectories;

        // 间隙与干涉可视化叠层（穿透红区网格、三维红框与可选防遮挡引导标注）
        ClearanceVisualOverlay clearanceOverlay;
        std::vector<MeasurementLabel> measurementLabels;

        // 左上角科学色标图例与时间步 HUD
        ContourLegendHudState legendHud;

        void clearPostResults()
        {
            postAnimationActive = false;
            playbackBounds={};
            showMultibodySymbols = true;
            postNodeWorldMatrices.clear();
            postNodeOpacityOverrides.clear();
            hiddenRigidNodeIds.clear();
            deformedFlexBatches.clear();
            trajectories.clear();
            clearanceOverlay.clear();
            measurementLabels.clear();
            legendHud.visible = false;
        }
    };

    class MxPostOverlayBuilder
    {
    public:
        // 由四面体拓扑 (0-based 4*T) 或表面三角片 + 变形后节点世界坐标 + 节点标量场生成平滑光照云图网格（支持锯齿体剖切！）
        static void buildDeformedContourPrimitives(
            const std::vector<float>& deformedWorldXyz,
            const std::vector<float>& nodalScalars,
            const std::vector<int>& tetrahedraFlat,
            const std::vector<int>& surfaceTrisFlat,
            float minScalar,
            float maxScalar,
            ContourColormapKind colormap,
            bool discreteBands,
            int bandCount,
            bool sectionEnabled,
            const QVector3D& sectionNormal,
            float sectionOffset,
            bool generateWireframe,
            std::vector<MxGeo::RenderSolidVertex>& outSolidTris,
            std::vector<MxGeo::RenderEdgeVertex>& outWireLines,
            bool suppressInternalWireframe = false, QColor uniformSurface = QColor());

        // 将三维运动副、弹簧阻尼器、耦合齿轮齿条、驱动、载荷衬套、重力箭头与运动轨迹烘焙为叠加层三角面与抗锯齿线段
        static void buildMultibodySymbolPrimitives(
            const UnifiedPostRenderState& state,
            std::vector<MxGeo::RenderSolidVertex>& outSolidTris,
            std::vector<MxGeo::RenderEdgeVertex>& outEdgeLines,
            const QVector3D& cameraEyeWorld = QVector3D(250.0f, -250.0f, 220.0f),
            std::vector<MxGeo::RenderSolidVertex>* cableSurfaces = nullptr);

        // 渲染高清抗锯齿科学色标图例卡片 QImage (RGBA8888)，直传 D3D11 HUD 纹理层
        static QImage renderLegendHudImage(const ContourLegendHudState& hud,
                                           bool darkTheme,
                                           int viewportHeightPx);
    };
}
