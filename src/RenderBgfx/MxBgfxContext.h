#pragma once

#include "GeoKernel/MxAssemblyDocument.h"
#include "MeshKernel/MxMeshTypes.h"
#include "RenderBgfx/MxCamera.h"
#include "RenderBgfx/MxPostOverlayTypes.h"

#include <bgfx/bgfx.h>

#include <QColor>
#include <QImage>
#include <QObject>
#include <QPoint>
#include <QRect>
#include <QTimer>
#include <QVector2D>

#include <cstdint>
#include <functional>
#include <memory>
#include <unordered_map>
#include <vector>

namespace MxSketch
{
    class MxSketchDocument;
}

namespace MxMesh
{
    struct PartMeshData;
}

namespace MxRender
{
    class MxBgfxViewport;
    class MxTransformGizmo;

    enum class DisplayMode : uint8_t
    {
        ShadedWithEdges = 0, // 着色带边（默认工业 CAE 模式）
        ShadedOnly,          // 纯着色
        Wireframe,           // 纯线框
        HiddenLineDash       // 消隐虚线（可见边实线 + 遮挡边虚线 HLR）
    };

    enum class FemEdgeDisplayMode : uint8_t
    {
        ElementAndFeatureEdges = 0, // 着色 + 全部单元边与特征轮廓边（默认商业 CAE 网格视图）
        FeatureEdgesOnly       = 1, // 着色 + 仅特征轮廓边（大装配清爽网格视图）
        NoMeshEdges            = 2  // 纯着色无网格边
    };

    enum class PickFilterMode : uint8_t
    {
        SmartAll = 0,        // 智能全拓扑（自动按 顶点 8px > 边 6px > 面 优先级拾取）
        FaceOnly,            // 仅拾取几何曲面
        EdgeOnly,            // 仅拾取拓扑边
        VertexOnly,          // 仅拾取拓扑顶点
        PartOnly             // 零件级整选
    };

    // 三维视口键鼠交互风格模板（默认：迈曦风格，支持首选项切换与持久化）
    enum class ViewportNavigationPreset : uint8_t
    {
        MxSimStyle         = 0, // 迈曦风格：左键旋转、中键平移、滚轮缩放、Ctrl+左键单选拾取、Shift+左键框选
        MidOrbitCadStyle   = 1, // 三维造型中键旋转风格：左键点选与拖框、中键旋转、Shift+中键平移、滚轮缩放
        RightOrbitCaeStyle = 2, // 仿真前处理右键旋转风格：左键点选与拖框、右键旋转、中键平移、滚轮缩放
        CtrlModCaeStyle    = 3, // 组合键协同前处理风格：左键点选与拖框、Ctrl+中键旋转、中键或Ctrl+右键平移、滚轮缩放
        MiddleChordStyle   = 4  // 中键平移，加按左键或右键旋转，轻点后拖动缩放
    };

    // 三维视口相机旋转中心模式（默认：模型旋转中心，支持自定义三维旋转中心与视图中心）
    enum class RotationCenterMode : uint8_t
    {
        ModelCenter  = 0, // 模型旋转中心（默认：围绕可见装配模型包围盒中心旋转）
        CustomCenter = 1, // 自定义旋转中心（围绕用户拾取或指定的三维空间坐标旋转）
        ViewCenter   = 2  // 视图旋转中心（围绕当前视口屏幕中心观察点旋转）
    };

    enum class TriadHitZone : uint8_t
    {
        None = 0,
        PosX,
        NegX,
        PosY,
        NegY,
        PosZ,
        NegZ,
        Isometric
    };

    enum class SketchDrawTool : uint8_t
    {
        SelectAndDrag = 0, // 选择图元 / 零空间拖拽控制点 / 点击尺寸改参
        DrawProfile,       // 连续轮廓线（直线与切向圆弧无缝切换，按 A 键切换弧段）
        DrawPoint,         // 绘制点
        DrawLine,          // 连续折线 / 直线（自动水平竖直与特征点捕捉）
        DrawRectangle,     // 两对角点绘制矩形
        DrawCenterRect,    // 中心点-角点绘制对称中心矩形
        DrawCircle,        // 圆心-半径绘制圆
        Draw3PtCircle,     // 三点定圆
        DrawCenterArc,     // 圆心-起点-终点绘制圆弧
        Draw3PtArc,        // 起点-弧上点-终点三点圆弧
        DrawSlot,          // 中心线两端点 + 槽宽绘制长圆直槽口
        DrawPolygon,       // 中心 + 半径绘制正多边形 (3..24 边)
        DrawEllipse,       // 中心 + 长半轴端点 + 短半轴绘制椭圆
        DrawSpline,        // 多控制点平滑样条曲线
        QuickTrim,         // 快速修剪（点击悬伸曲线段按最近交点裁剪）
        QuickExtend,       // 快速延伸（点击曲线端延伸至最近边界）
        MakeCorner,        // 制作拐角（依次点击两条相交/分离直线的保留侧求交成角）
        Fillet2D,          // 二维拐角倒圆（点击拐角或依次选两边自动修剪倒圆）
        Chamfer2D,         // 二维拐角倒斜角
        RapidDimension,    // 快速尺寸标注（点击1~2个图元并移动光标按象限放置驱动尺寸）
        Project3DEdge      // 拾取三维实体拓扑边/平面环投影至当前草图
    };

    struct SketchInteractivePreview
    {
        SketchDrawTool activeTool = SketchDrawTool::SelectAndDrag;
        int stepIndex = 0;            // 0=待首点, 1=已定首点, 2=待第三点（圆弧/槽宽/椭圆短轴/双图元标尺）
        QVector2D anchor0Uv{0.0f, 0.0f};
        QVector2D anchor1Uv{0.0f, 0.0f};
        QVector2D hoverUv{0.0f, 0.0f};
        QVector3D hoverWorld3D{0.0f, 0.0f, 0.0f};
        QPoint cursorPixel{0, 0};
        QVector2D prevTangentDir{1.0f, 0.0f};
        bool hasPrevTangent = false;
        bool profileArcMode = false;  // Profile 模式下 true=切向圆弧段，false=直线段
        bool drawAsConstruction = false;
        bool circleInputAsDiameter = true; // 画圆默认输入/显示直径 Ø（按 Tab 键实时切换半径 R）
        bool hasLockedPrimary = false;     // 左侧命令面板已输入锁定主尺寸（如直径 Ø / 半径 R / 宽 W / 长 L）
        double lockedPrimaryMm = 0.0;
        bool hasLockedSecondary = false;   // 左侧命令面板已输入锁定次尺寸（如高 H / 角度 ° / 槽宽 W）
        double lockedSecondaryMm = 0.0;
        int rapidDimMode = -1;             // -1=智能象限自动推断, 0=对齐, 1=水平, 2=竖直, 3=直径Ø, 4=半径R, 5=角度°
        uint32_t pendingEntityA = 0;       // RapidDimension / MakeCorner 首选图元 ID
        uint32_t pendingEntityB = 0;       // RapidDimension 第二图元 ID
        QVector2D pendingClickAUv{0.0f, 0.0f};
        bool dynamicPopupActive = false;   // 键盘激活可编辑浮窗时隐藏画布只读跟随框防重叠
        int polygonSides = 6;
        double filletRadiusMm = 5.0;
        double chamferDistMm = 4.0;
        bool hasHover = false;
        bool snappedToPoint = false;
        QString snapLabel;
        QString dynamicInputOverlay;  // 光标旁动态键盘输入缓冲（如 "L=50.0"）
        int orthoLockAxis = -1;       // -1=自由, 0=水平锁定, 1=竖直锁定
        std::vector<QVector2D> waypointsUv;
        std::vector<QVector3D> waypoints3D;
        std::vector<uint32_t> selectedSketchEntities;

        void resetStroke()
        {
            stepIndex = 0;
            orthoLockAxis = -1;
            hasPrevTangent = false;
            profileArcMode = false;
            pendingEntityA = 0;
            pendingEntityB = 0;
            dynamicInputOverlay.clear();
            waypointsUv.clear();
            waypoints3D.clear();
        }

        void resetToolLocks()
        {
            hasLockedPrimary = false;
            lockedPrimaryMm = 0.0;
            hasLockedSecondary = false;
            lockedSecondaryMm = 0.0;
            rapidDimMode = -1;
        }
    };

    struct ViewportRenderSettings
    {
        DisplayMode displayMode = DisplayMode::ShadedWithEdges;
        bool showGroundGrid = false;               // 默认关闭地面重网格（对齐 MxSim 清爽视口）
        bool showBrandLogo  = true;                // 右上角 MxSim 半透明品牌水印
        bool showCoordTriad = true;                // 左下角可点击交互式三维 X/Y/Z 坐标轴
        TriadHitZone hoveredTriadZone = TriadHitZone::None;
        bool sectionEnabled = false;
        QVector3D sectionNormal{0.0f, 1.0f, 0.0f}; // 指向被裁掉半空间的单位法向
        float sectionOffset = 0.0f;                // 剖切平面过 sectionNormal * sectionOffset
        float explosionFactor = 0.0f;              // 0.0 .. 1.0 装配爆炸系数
        bool showFiniteElementMesh = true;         // 显示自研有限元网格及 RBE 蜘蛛网
        bool meshQualityColorMode  = false;        // 按单元质量云图着色（红/橙/黄/翠绿）
        FemEdgeDisplayMode femEdgeMode = FemEdgeDisplayMode::ElementAndFeatureEdges;
        bool meshShrinkEnabled     = false;        // 商业 CAE 单元向心内缩检视模式 (Shrink 0.86)
        ViewportNavigationPreset navigationPreset = ViewportNavigationPreset::MxSimStyle;
        RotationCenterMode rotationCenterMode     = RotationCenterMode::ModelCenter;
        bool hasCustomRotationCenter = false;
        QVector3D customRotationCenterWorld{0.0f, 0.0f, 0.0f};
        bool orbitPivotIndicatorActive = false;
        QVector3D activeOrbitPivotWorld{0.0f, 0.0f, 0.0f};
        bool ctrlClickAdditiveInMxStyle = false;   // false=迈曦风格 Ctrl+左键单选拾取（Ctrl+Shift+左键累加），true=连续累加
        bool doubleClickSetsCustomPivot = true;    // 双击三维几何表面原位设为自定义旋转中心
        bool invertWheelZoom            = false;   // 反向滚轮缩放方向
    };

    // 特征实时半透明预览网格与可直接拖拽的三维方向圆锥手柄（0=新建/合并翡翠青，1=减去切除珊瑚红，2=相交琥珀金）
    struct IndexedPreviewSurface
    {
        std::vector<MxGeo::RenderSolidVertex> vertices;
        std::vector<uint32_t> indices;
        QVector3D minimum,maximum;
    };

    struct ModelSymbol
    {
        QString owner;
        int entityId = -1;
        int bodyId = -1;
        QMatrix4x4 pose;
        MxGeo::BBox3D bounds;
        std::vector<MxGeo::RenderSolidVertex> vertices;
        std::vector<uint16_t> indices;
        std::vector<MxGeo::RenderEdgeVertex> grid, outline;
    };

    struct FeaturePreviewGhost
    {
        bool active = false;
        int booleanPreviewStyle = 0;
        std::shared_ptr<const IndexedPreviewSurface> indexedSurface;
        bool hasSurface() const {return active && (indexedSurface || !solidTris.empty());}
        std::vector<MxGeo::RenderSolidVertex> solidTris;
        std::vector<MxGeo::RenderEdgeVertex>  edgeLines;
        bool showDirectionArrow = false;
        bool arrowHovered = false;
        QVector3D arrowOrigin{0.0f, 0.0f, 0.0f};
        QVector3D arrowDirection{0.0f, 0.0f, 1.0f};
        QVector3D arrowPositiveAxis{0.0f, 0.0f, 1.0f}; // 正参数轴向（用于拖拽有符号深度）
        float arrowLengthMm = 36.0f;
        double arrowBaseValueMm = 0.0;
        QString handleLabel; // 画布手柄旁实时数值胶丸（如 "距离: 25.0 mm"），点击可直接原位输入
        std::function<void(double newSignedValueMm, bool dragFinished)> onArrowDragged;
        std::function<void()> onArrowClicked; // 装配方向手柄，点击翻向，不改变偏置
        std::function<void(const QString&)> onDimensionEntered; // 装配双击原位编辑，复用面板单位校验

        void clear()
        {
            active = false;
            indexedSurface.reset();
            solidTris.clear();
            edgeLines.clear();
            showDirectionArrow = false;
            arrowHovered = false;
            handleLabel.clear();
            onArrowDragged = nullptr;
            onArrowClicked = nullptr;
            onDimensionEntered = nullptr;
        }
    };

    struct TransientPointMarker3D
    {
        QVector3D worldPos{0.0f, 0.0f, 0.0f};
        QColor color{255, 128, 0};
        float radiusPx = 5.0f; // 1:1 原版 mCommonShapeRender::appendPoint size=10.0 px 直径
    };

    struct ColoredTopoHighlight
    {
        const void* ownerTag = nullptr;
        MxGeo::SmartPickHit hit;
        QColor color{56, 148, 236}; // 非激活拾取控件已选子拓扑面/边/点的临时高亮色
    };

    struct TransientDirectionMarker3D
    {
        QVector3D worldStart{0.0f, 0.0f, 0.0f};
        QVector3D worldEnd{0.0f, 0.0f, 1.0f};
        QColor color{0, 128, 0};
        bool drawArrowHead = true;
    };

    struct SceneSelectionState
    {
        uint32_t activeAssemblyId = 0; // 当前操作层级，0 表示根装配
        bool pickingAssemblyMate = false;
        MxGeo::SmartPickHit hoveredHit;
        std::vector<MxGeo::SmartPickHit> selectedHits;
        // 当前面板内其余非激活拾取控件已绑定的子拓扑面/边/点临时高亮（切换激活控件时与 selectedHits 实时互换）
        std::vector<ColoredTopoHighlight> tempTopoHighlights;
        // 当前激活点拾取控件的“拾取态”亮蓝圆点（UiPalette::primary() #1890FF，与非激活态橙/品红/青语义临时点严格区分）
        bool hasActivePickerPoint = false;
        QVector3D activePickerPointWorld{0.0f, 0.0f, 0.0f};
        MxGeo::MinDistanceMeasurement activeMeasurement;
        MxSketch::MxSketchDocument* activeSketch = nullptr;
        const std::vector<std::unique_ptr<MxSketch::MxSketchDocument>>* allSketches = nullptr;
        int selectedFinishedSketchIndex = -1;
        int hoveredFinishedSketchIndex  = -1;
        SketchInteractivePreview sketchPreview;
        FeaturePreviewGhost featurePreview;
        std::vector<ModelSymbol> modelSymbols;
        QString selectedSymbolOwner;
        int selectedSymbolId = -1;
        bool showSelectedSurfaceGrid = false;
        bool symbolSelected(const ModelSymbol& s) const
        {
            return s.entityId == selectedSymbolId && s.owner == selectedSymbolOwner;
        }
        bool symbolPreviewed(const ModelSymbol& s) const
        {
            return symbolSelected(s) && !s.indices.empty() && featurePreview.active
                && featurePreview.booleanPreviewStyle == 4;
        }
        // 运动体面板专用多部件双色三维表面高亮（nodeId -> 覆盖高亮色：已分配部件暖橙色 + 列表当前选中项亮青蓝）
        std::unordered_map<uint32_t, QColor> partSurfaceHighlights;
        // 原版 HighStyle::PartAABB 三维线框包围盒高亮（动作体红 255,0,0 / 基本体蓝 0,0,255 / 运动体橙 255,140,0）
        std::unordered_map<uint32_t, QColor> partBoxHighlights;
        // 参数面板实时三维参考点（质心点/运动副原点/力作用点橙色、基本点品红、目标点青色）与方向圆柱箭头（绿色）
        std::vector<TransientPointMarker3D> transientPointMarkers;
        std::vector<TransientDirectionMarker3D> transientDirectionMarkers;
        // 视口矩形框选（Shift+左键框选 / Shift+右键框选移除）实时 GPU 橡皮筋叠加框
        bool boxSelectActive = false;
        QRect boxSelectRectPhysical;
        bool boxSelectRemoveMode = false;
        bool boxSelectCrossingMode = false;
        MxTransformGizmo* transformGizmo = nullptr;
        const std::unordered_map<uint32_t, MxMesh::PartMeshData>* instanceMeshes = nullptr;
        const std::unordered_map<uint32_t, MxMesh::PartMeshData>* prototypeMeshes = nullptr;
        const std::unordered_set<uint32_t>* protoMeshExcludedNodes = nullptr;
        const UnifiedPostRenderState* postState = nullptr;

        const MxMesh::PartMeshData* resolveMeshForNode(uint32_t nodeId, uint32_t protoId) const
        {
            return MxMesh::resolveNodeMesh(
                nodeId, protoId, instanceMeshes, prototypeMeshes, protoMeshExcludedNodes);
        }
        std::function<bool(const QVector3D& rayOrigin, const QVector3D& rayDir, float pickRadiusMm)> motionGlyphRayPicker;
        std::function<bool()> hasActive3DPickReceiver;

        bool isSelected(const MxGeo::SmartPickHit& h) const
        {
            for (const auto& s : selectedHits)
                if (s == h)
                    return true;
            return false;
        }
    };

    struct ViewportTargets
    {
        bgfx::FrameBufferHandle targetFb = BGFX_INVALID_HANDLE;
        bgfx::FrameBufferHandle oitFb    = BGFX_INVALID_HANDLE;
        bgfx::TextureHandle oitAccumTex  = BGFX_INVALID_HANDLE;
        bgfx::TextureHandle oitRevealTex = BGFX_INVALID_HANDLE;
        bgfx::TextureHandle depthTex     = BGFX_INVALID_HANDLE;
        int width  = 0;
        int height = 0;
    };

    class MxBgfxContext : public QObject
    {
        Q_OBJECT
    public:
        static MxBgfxContext& instance();

        bool initialize();
        void shutdown();
        bool isInitialized() const { return m_initialized; }

        bgfx::RendererType::Enum rendererType() const;
        QString rendererName() const;
        bool isSoftwareWarp() const { return m_isSoftwareWarp; }
        QString adapterSummary() const;
        bool homogeneousDepth() const { return m_homogeneousDepth; }

        void registerViewport(MxBgfxViewport* vp);
        void unregisterViewport(MxBgfxViewport* vp);

        void requestFrame();
        void renderAllViewportsNow();

        // 同步或显式清空享元原型 GPU 顶点/索引缓冲缓存
        void syncDocumentGpuCache(const MxGeo::MxAssemblyDocument& doc);
        void clearProtoGpuCache();

        // 向指定目标缓冲（窗口 SwapChain 或离屏 FBO）提交完整多通道渲染管线
        void submitViewportPasses(bgfx::ViewId baseViewId,
                                  const ViewportTargets& targets,
                                  const MxGeo::MxAssemblyDocument& doc,
                                  const MxCamera& camera,
                                  const ViewportRenderSettings& settings,
                                  const SceneSelectionState& selection);

        // GPU 帧级全视口缓存 MRT 子拓扑 ID 精确拾取 + 解析孔轴语义推理（静态悬停 O(1) 零 GPU 冲刷）
        MxGeo::SmartPickHit pickAtPixel(const MxGeo::MxAssemblyDocument& doc,
                                        const MxCamera& camera,
                                        const ViewportRenderSettings& settings,
                                        PickFilterMode filter,
                                        int pixelX,
                                        int pixelY,
                                        int viewportWidth,
                                        int viewportHeight);

        // 基于全视口 MRT 子拓扑 ID 帧缓存的矩形框选（精确服从前景深度遮挡与当前拓扑过滤模式）
        std::vector<MxGeo::SmartPickHit> pickInRect(const MxGeo::MxAssemblyDocument& doc,
                                                    const MxCamera& camera,
                                                    const ViewportRenderSettings& settings,
                                                    PickFilterMode filter,
                                                    const QRect& physicalRect,
                                                    int viewportWidth,
                                                    int viewportHeight);

        void invalidatePickCache() { m_cachedPickHash = 0; }
        uint64_t pickCacheHitCount() const { return m_pickCacheHits; }
        uint64_t pickCacheMissCount() const { return m_pickCacheMisses; }

        // 离屏完整渲染并回读为 QImage（用于自动化像素级校验及复合主窗截图）
        QImage renderOffscreenImage(const MxGeo::MxAssemblyDocument& doc,
                                    const MxCamera& camera,
                                    const ViewportRenderSettings& settings,
                                    const SceneSelectionState& selection,
                                    int width,
                                    int height);

        // 左下角三维坐标系点击/悬停命中判定：支持点击 X/Y/Z 正负轴与青色等轴测球切换标准视角（再次点击同一正轴自动翻转正负向）
        bool hitTestCoordTriad(const MxCamera& camera,
                               int pixelX,
                               int pixelY,
                               int viewportWidth,
                               int viewportHeight,
                               StandardView& outView,
                               TriadHitZone* outZone = nullptr) const;

        // 计算三维特征圆锥手柄旁实时数值胶丸的物理屏幕矩形（用于视口点击直接弹出原位改参框）
        bool computeFeatureHandleLabelScreenRect(const MxCamera& camera,
                                                 const FeaturePreviewGhost& fp,
                                                 int viewportWidth,
                                                 int viewportHeight,
                                                 QRect& outRect) const;

        uint32_t lastFrameDrawCalls() const { return m_lastDrawCalls; }
        uint64_t presentedFrameCount() const { return m_presentedFrameCount; }
        uint32_t cachedPrototypeBufferCount() const { return static_cast<uint32_t>(m_protoCache.size()); }

    private:
        explicit MxBgfxContext(QObject* parent = nullptr);
        ~MxBgfxContext() override;

        struct SubRange
        {
            uint32_t firstIndex = 0;
            uint32_t numIndices = 0;
        };

        struct ProtoGpuCache
        {
            const void* shapeIdentity = nullptr;
            std::size_t triVertCount  = 0;
            std::size_t edgeVertCount = 0;
            uint32_t defaultColorRgba = 0;
            uint32_t sampleVertexAbgr = 0;
            bgfx::VertexBufferHandle solidVb = BGFX_INVALID_HANDLE;
            bgfx::IndexBufferHandle  solidIb = BGFX_INVALID_HANDLE;
            uint32_t numSolidVertices = 0;
            uint32_t numSolidIndices  = 0;
            std::vector<SubRange> faceRanges; // 1-based faceId -> index range

            bgfx::VertexBufferHandle edgeVb = BGFX_INVALID_HANDLE;
            bgfx::IndexBufferHandle  edgeIb = BGFX_INVALID_HANDLE;
            uint32_t numEdgeVertices = 0;
            uint32_t numEdgeIndices  = 0;
            std::vector<SubRange> edgeRanges; // 1-based edgeId -> index range
        };

        struct FemProtoGpuCache
        {
            uint64_t signatureHash = 0;
            bgfx::VertexBufferHandle solidVb = BGFX_INVALID_HANDLE;
            bgfx::IndexBufferHandle  solidIb = BGFX_INVALID_HANDLE;
            uint32_t numSolidIndices   = 0;
            uint32_t numSurfaceIndices = 0;   // 有限元外表面三角面索引数（不含末尾 RBE 主控靶标）
            std::vector<SubRange> faceRanges; // 1-based geomFaceId -> FE 子曲面精确索引区间
            bgfx::VertexBufferHandle wireVb  = BGFX_INVALID_HANDLE;
            bgfx::IndexBufferHandle  wireIb  = BGFX_INVALID_HANDLE;
            uint32_t numWireIndices  = 0;
        };

        void ensureBrandLogoTexture();
        void syncHudLegendTexture(const ContourLegendHudState& hud, bool darkTheme, int vpHeight);
        bool syncCanvasAnnotationTexture(const MxCamera& renderCam,
                                         const SceneSelectionState& selection,
                                         bool darkTheme,
                                         int vpWidth,
                                         int vpHeight,
                                         float worldPerPx,
                                         float uiScale);
        void ensurePickTargets(int minWidth, int minHeight);
        void destroyPickTargets();

        bool m_initialized = false;
        bool m_homogeneousDepth = false;
        bool m_renderingFrame = false;
        bool m_pendingExtraFrame = false;
        uint64_t m_presentedFrameCount = 0;
        QTimer m_frameTimer;
        std::vector<MxBgfxViewport*> m_viewports;

        // 密集包络使用独立顶点和索引缓冲，整块提交，避免受单帧瞬时缓冲容量限制。
        std::weak_ptr<const IndexedPreviewSurface> m_surfaceSource;
        bgfx::VertexBufferHandle m_previewVb=BGFX_INVALID_HANDLE;
        bgfx::IndexBufferHandle m_previewIb=BGFX_INVALID_HANDLE;
        void clearPreviewSurface();
        bgfx::VertexLayout m_solidLayout;
        bgfx::VertexLayout m_edgeLayout;
        bgfx::VertexLayout m_screenQuadLayout;

        // 着色器程序句柄
        bgfx::ProgramHandle m_progSolid          = BGFX_INVALID_HANDLE;
        bgfx::ProgramHandle m_progSolidInstanced = BGFX_INVALID_HANDLE;
        bgfx::ProgramHandle m_progOitAccumInst   = BGFX_INVALID_HANDLE;
        bgfx::ProgramHandle m_progOitBlit        = BGFX_INVALID_HANDLE;
        bgfx::ProgramHandle m_progSkyBg          = BGFX_INVALID_HANDLE;
        bgfx::ProgramHandle m_progHudLogo        = BGFX_INVALID_HANDLE;
        bgfx::ProgramHandle m_progEdge           = BGFX_INVALID_HANDLE;
        bgfx::ProgramHandle m_progEdgeInstanced  = BGFX_INVALID_HANDLE;
        bgfx::ProgramHandle m_progPick           = BGFX_INVALID_HANDLE;
        bgfx::ProgramHandle m_progPickInstanced  = BGFX_INVALID_HANDLE;

        // Uniform 句柄
        bgfx::UniformHandle m_uBaseColor        = BGFX_INVALID_HANDLE;
        bgfx::UniformHandle m_uCameraAndFlags   = BGFX_INVALID_HANDLE;
        bgfx::UniformHandle m_uSectionPlane     = BGFX_INVALID_HANDLE;
        bgfx::UniformHandle m_uSectionStyle     = BGFX_INVALID_HANDLE;
        bgfx::UniformHandle m_uHighlightColor   = BGFX_INVALID_HANDLE;
        bgfx::UniformHandle m_uSkyTopColor      = BGFX_INVALID_HANDLE;
        bgfx::UniformHandle m_uSkyBottomColor   = BGFX_INVALID_HANDLE;
        bgfx::UniformHandle m_uEdgeParams       = BGFX_INVALID_HANDLE;
        bgfx::UniformHandle m_uEdgeScreenOffset = BGFX_INVALID_HANDLE;
        bgfx::UniformHandle m_uOitParams        = BGFX_INVALID_HANDLE;
        bgfx::UniformHandle m_uPickEntity       = BGFX_INVALID_HANDLE;
        bgfx::UniformHandle m_sOitAccum         = BGFX_INVALID_HANDLE;
        bgfx::UniformHandle m_sOitReveal        = BGFX_INVALID_HANDLE;
        bgfx::UniformHandle m_sLogoTex          = BGFX_INVALID_HANDLE;
        bgfx::UniformHandle m_uLogoParams       = BGFX_INVALID_HANDLE;

        // 右上角 MxSim 品牌水印 GPU 纹理与左上角后处理科学色标 HUD 纹理
        bgfx::TextureHandle m_brandLogoTex      = BGFX_INVALID_HANDLE;
        int m_brandLogoWidth  = 444;
        int m_brandLogoHeight = 138;
        bgfx::TextureHandle m_hudLegendTex      = BGFX_INVALID_HANDLE;
        int m_hudLegendWidth  = 0;
        int m_hudLegendHeight = 0;
        uint64_t m_hudLegendHash = 0;

        // 草图抗锯齿尺寸胶丸 / 几何约束徽标 / 光标跟随动态输入框 / 三维特征手柄胶丸局部脏区 HUD 纹理
        bgfx::TextureHandle m_canvasAnnotTex    = BGFX_INVALID_HANDLE;
        QRect m_canvasAnnotRect;
        uint64_t m_canvasAnnotHash = 0;

        // 享元原型与有限元网格签名 GPU 缓冲池
        uint64_t m_cachedDocRevision = 0;
        const MxGeo::MxAssemblyDocument* m_cachedDocPtr = nullptr;
        std::unordered_map<uint32_t, ProtoGpuCache> m_protoCache;
        std::unordered_map<uint64_t, FemProtoGpuCache> m_femProtoCache;

        // GPU 全视口帧级缓存 MRT ID 拾取缓冲与 O(1) 内存回读池（根除鼠标移动每像素 BGFX_FRAME_FLUSH 阻塞）
        int m_pickRtWidth  = 0;
        int m_pickRtHeight = 0;
        bgfx::TextureHandle     m_pickIdTex0         = BGFX_INVALID_HANDLE;
        bgfx::TextureHandle     m_pickIdTex1         = BGFX_INVALID_HANDLE;
        bgfx::TextureHandle     m_pickDepthTex       = BGFX_INVALID_HANDLE;
        bgfx::FrameBufferHandle m_pickFb             = BGFX_INVALID_HANDLE;
        bgfx::TextureHandle     m_pickReadback0      = BGFX_INVALID_HANDLE;
        bgfx::TextureHandle     m_pickReadback1      = BGFX_INVALID_HANDLE;
        bgfx::TextureHandle     m_pickFullReadback0  = BGFX_INVALID_HANDLE;
        bgfx::TextureHandle     m_pickFullReadback1  = BGFX_INVALID_HANDLE;
        uint64_t                m_cachedPickHash     = 0;
        int                     m_cachedPickW        = 0;
        int                     m_cachedPickH        = 0;
        std::vector<uint8_t>    m_cachedPickBuf0;
        std::vector<uint8_t>    m_cachedPickBuf1;
        uint64_t                m_pickCacheHits      = 0;
        uint64_t                m_pickCacheMisses    = 0;

        uint32_t m_lastDrawCalls = 0;
        bool m_isSoftwareWarp = false;
    };
} // namespace MxRender
