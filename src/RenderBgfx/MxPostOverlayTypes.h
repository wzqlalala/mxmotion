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
        CaeRainbow = 0, // 经典工业 CAE 12 级彩虹色标（深蓝 -> 青 -> 翠绿 -> 黄 -> 橙 -> 鲜红）
        Turbo      = 1, // 感知均匀高对比度光谱色标
        Viridis    = 2, // 科研级 Viridis 色标
        CoolWarm   = 3  // 双极正负对称色标（蓝负 <-> 银白零 <-> 红正，适于正应力/主应力分量）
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
            Gear,
            Generic
        } kind = Kind::Revolute;

        QVector3D originWorld{0.0f, 0.0f, 0.0f};
        QVector3D axisWorld{0.0f, 0.0f, 1.0f};
        float scaleMm = 14.0f;
        bool highlighted = false;
    };

    struct HelicalSpring3D
    {
        QVector3D endAWorld{0.0f, 0.0f, 0.0f};
        QVector3D endBWorld{0.0f, 0.0f, 30.0f};
        float coilRadiusMm = 5.5f;
        int coilTurns = 8;
        QColor color{230, 142, 36};
        bool highlighted = false;
    };

    struct ForceVectorGlyph3D
    {
        QVector3D originWorld{0.0f, 0.0f, 0.0f};
        QVector3D directionWorld{0.0f, 0.0f, -1.0f};
        float lengthMm = 28.0f;
        bool isTorque = false;
        QColor color{226, 66, 58};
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

    // 前后处理大一统动态场景叠加态（挂载于 SceneSelectionState，零侵入前处理渲染）
    struct UnifiedPostRenderState
    {
        bool postAnimationActive = false;

        // 刚体实例 O(1) 动态位姿覆盖表 (nodeId -> T_post_world)；零顶点重传！
        std::unordered_map<uint32_t, QMatrix4x4> postNodeWorldMatrices;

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
        std::vector<TrajectoryTrail3D>   trajectories;

        // 左上角科学色标图例与时间步 HUD
        ContourLegendHudState legendHud;

        void clearPostResults()
        {
            postAnimationActive = false;
            postNodeWorldMatrices.clear();
            hiddenRigidNodeIds.clear();
            deformedFlexBatches.clear();
            trajectories.clear();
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
            std::vector<MxGeo::RenderEdgeVertex>& outWireLines);

        // 将三维运动副、动态伸缩螺旋弹簧、载荷箭头与运动轨迹烘焙为 D3D11 实体/线框缓冲
        static void buildMultibodySymbolPrimitives(
            const UnifiedPostRenderState& state,
            std::vector<MxGeo::RenderSolidVertex>& outSolidTris,
            std::vector<MxGeo::RenderEdgeVertex>& outEdgeLines);

        // 渲染高清抗锯齿科学色标图例卡片 QImage (RGBA8888)，直传 D3D11 HUD 纹理层
        static QImage renderLegendHudImage(const ContourLegendHudState& hud,
                                           bool darkTheme,
                                           int viewportHeightPx);
    };
}
