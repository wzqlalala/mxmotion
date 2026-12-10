#pragma once

#include "Foundation/MxGcsTypes.h"
#include "GeoKernel/MxAssemblyDocument.h"
#include "RenderBgfx/MxBgfxContext.h"
#include "RenderBgfx/MxCamera.h"

#include <QImage>
#include <QPoint>
#include <QString>
#include <QWidget>

namespace MxRender
{
    class MxBgfxViewport : public QWidget
    {
        Q_OBJECT
    public:
        explicit MxBgfxViewport(const QString& viewportTitle, QWidget* parent = nullptr);
        ~MxBgfxViewport() override;

        // 禁止 Qt GDI/Raster 背景擦除，交由原生 D3D11 SwapChain 直接呈现
        QPaintEngine* paintEngine() const override { return nullptr; }

        void setDocument(MxGeo::MxAssemblyDocument* doc);
        MxGeo::MxAssemblyDocument* document() const { return m_doc; }

        void setSharedSelection(SceneSelectionState* sharedSel);
        SceneSelectionState* sharedSelection() const { return m_selection; }

        MxCamera& camera() { return m_camera; }
        const MxCamera& camera() const { return m_camera; }

        ViewportRenderSettings& renderSettings() { return m_settings; }
        const ViewportRenderSettings& renderSettings() const { return m_settings; }

        void setPickFilterMode(PickFilterMode mode) { m_pickFilter = mode; }
        PickFilterMode pickFilterMode() const { return m_pickFilter; }

        QString viewportTitle() const { return m_title; }
        void setViewportTitle(const QString& title) { m_title = title; }

        void fitAll();
        void setStandardView(StandardView view);
        void alignCameraToPlane(const QVector3D& origin,
                                const QVector3D& xAxis,
                                const QVector3D& yAxis,
                                const QVector3D& normal);

        // 供 MxBgfxContext 在帧渲染循环中调用
        bool prepareAndSubmit(bgfx::ViewId baseViewId);
        void releaseGpuResources();

        // 抓取与当前视口状态严格一致的 D3D11 离屏图像（用于自动化像素校验和复合 UI 截图）
        QImage grabFramebufferImage() const;

        // 触发指定屏幕坐标（逻辑像素）智能拾取或深度穿透轮换
        MxGeo::SmartPickHit performSmartPickAt(const QPoint& logicalPos, bool cycleNextDepthLayer = false);

        int swapChainRebuildCount() const { return m_swapChainRebuildCount; }
        int depthLayerCountAtCursor() const { return static_cast<int>(m_depthLayersCache.size()); }
        int currentDepthLayerIndex() const { return m_depthLayerCursor; }

    signals:
        void hoverHitChanged(const MxGeo::SmartPickHit& hit, int depthLayerIdx, int totalDepthLayers);
        void selectionChanged();
        void viewportActivated(MxBgfxViewport* vp);
        void gizmoDragging(const QString& liveStatusText);
        void gizmoTransformCommitted(uint32_t nodeId, const QMatrix4x4& startWorldMtx, const QMatrix4x4& finalWorldMtx);
        void sketchModified();

    protected:
        bool event(QEvent* ev) override;
        void paintEvent(QPaintEvent* ev) override;
        void resizeEvent(QResizeEvent* ev) override;
        void showEvent(QShowEvent* ev) override;
        void mousePressEvent(QMouseEvent* ev) override;
        void mouseMoveEvent(QMouseEvent* ev) override;
        void mouseReleaseEvent(QMouseEvent* ev) override;
        void wheelEvent(QWheelEvent* ev) override;
        void keyPressEvent(QKeyEvent* ev) override;
        void leaveEvent(QEvent* ev) override;

    private:
        void ensureSwapChainAndOitTargets();
        void destroyOitTargets();

        QString m_title;
        MxGeo::MxAssemblyDocument* m_doc = nullptr;
        SceneSelectionState* m_selection = nullptr;
        SceneSelectionState m_localFallbackSelection;

        MxCamera m_camera;
        ViewportRenderSettings m_settings;
        PickFilterMode m_pickFilter = PickFilterMode::SmartAll;

        void* m_boundHwnd = nullptr;
        int m_fbWidth = 0;
        int m_fbHeight = 0;
        bool m_hwndDirty = true;
        int m_swapChainRebuildCount = 0;

        bgfx::FrameBufferHandle m_swapChainFb  = BGFX_INVALID_HANDLE;
        bgfx::FrameBufferHandle m_oitFb        = BGFX_INVALID_HANDLE;
        bgfx::TextureHandle     m_oitAccumTex  = BGFX_INVALID_HANDLE;
        bgfx::TextureHandle     m_oitRevealTex = BGFX_INVALID_HANDLE;
        bgfx::TextureHandle     m_depthTex     = BGFX_INVALID_HANDLE;

        // 鼠标交互与深度穿透拾取缓存
        enum class DragMode : uint8_t { None = 0, Orbit, Pan, GizmoDrag, SketchPointDrag };
        DragMode m_dragMode = DragMode::None;
        MxGcs::EntityId m_draggedSketchPt = 0;
        QPoint m_pressPos;
        QPoint m_lastMousePos;
        bool m_dragMoved = false;

        QPoint m_lastPickPos{-9999, -9999};
        std::vector<MxGeo::SmartPickHit> m_depthLayersCache;
        int m_depthLayerCursor = 0;
    };
} // namespace MxRender
