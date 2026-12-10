#pragma once

#include "GeoKernel/MxAssemblyDocument.h"
#include "RenderBgfx/MxCamera.h"
#include "RenderBgfx/MxPostOverlayTypes.h"

#include <bgfx/bgfx.h>

#include <QColor>
#include <QImage>
#include <QObject>
#include <QTimer>

#include <cstdint>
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

    enum class PickFilterMode : uint8_t
    {
        SmartAll = 0,        // 智能全拓扑（自动按 顶点 8px > 边 6px > 面 优先级拾取）
        FaceOnly,            // 仅拾取几何曲面
        EdgeOnly,            // 仅拾取拓扑边
        VertexOnly,          // 仅拾取拓扑顶点
        PartOnly             // 零件级整选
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
    };

    struct SceneSelectionState
    {
        MxGeo::SmartPickHit hoveredHit;
        std::vector<MxGeo::SmartPickHit> selectedHits;
        MxGeo::MinDistanceMeasurement activeMeasurement;
        MxSketch::MxSketchDocument* activeSketch = nullptr;
        MxTransformGizmo* transformGizmo = nullptr;
        const std::unordered_map<uint32_t, MxMesh::PartMeshData>* prototypeMeshes = nullptr;
        const UnifiedPostRenderState* postState = nullptr;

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
        bool homogeneousDepth() const { return m_homogeneousDepth; }

        void registerViewport(MxBgfxViewport* vp);
        void unregisterViewport(MxBgfxViewport* vp);

        void requestFrame();
        void renderAllViewportsNow();

        // 同步享元原型 GPU 顶点/索引缓冲缓存
        void syncDocumentGpuCache(const MxGeo::MxAssemblyDocument& doc);

        // 向指定目标缓冲（窗口 SwapChain 或离屏 FBO）提交完整多通道渲染管线
        void submitViewportPasses(bgfx::ViewId baseViewId,
                                  const ViewportTargets& targets,
                                  const MxGeo::MxAssemblyDocument& doc,
                                  const MxCamera& camera,
                                  const ViewportRenderSettings& settings,
                                  const SceneSelectionState& selection);

        // GPU 17x17 局部裁剪 2xRGBA8 MRT 子拓扑 ID 精确拾取 + 解析孔轴语义推理
        MxGeo::SmartPickHit pickAtPixel(const MxGeo::MxAssemblyDocument& doc,
                                        const MxCamera& camera,
                                        const ViewportRenderSettings& settings,
                                        PickFilterMode filter,
                                        int pixelX,
                                        int pixelY,
                                        int viewportWidth,
                                        int viewportHeight);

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

        uint32_t lastFrameDrawCalls() const { return m_lastDrawCalls; }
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

        void clearProtoGpuCache();
        void ensureBrandLogoTexture();
        void syncHudLegendTexture(const ContourLegendHudState& hud, bool darkTheme, int vpHeight);
        void ensurePickTargets(int minWidth, int minHeight);
        void destroyPickTargets();

        bool m_initialized = false;
        bool m_homogeneousDepth = false;
        bool m_renderingFrame = false;
        QTimer m_frameTimer;
        std::vector<MxBgfxViewport*> m_viewports;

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

        // 享元原型 GPU 缓冲池
        uint64_t m_cachedDocRevision = 0;
        const MxGeo::MxAssemblyDocument* m_cachedDocPtr = nullptr;
        std::unordered_map<uint32_t, ProtoGpuCache> m_protoCache;

        // GPU 17x17 局部 MRT ID 拾取缓冲与回读纹理
        int m_pickRtWidth  = 0;
        int m_pickRtHeight = 0;
        bgfx::TextureHandle     m_pickIdTex0     = BGFX_INVALID_HANDLE;
        bgfx::TextureHandle     m_pickIdTex1     = BGFX_INVALID_HANDLE;
        bgfx::TextureHandle     m_pickDepthTex   = BGFX_INVALID_HANDLE;
        bgfx::FrameBufferHandle m_pickFb         = BGFX_INVALID_HANDLE;
        bgfx::TextureHandle     m_pickReadback0  = BGFX_INVALID_HANDLE;
        bgfx::TextureHandle     m_pickReadback1  = BGFX_INVALID_HANDLE;

        uint32_t m_lastDrawCalls = 0;
    };
} // namespace MxRender
