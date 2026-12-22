#pragma once

#include "Foundation/MxGcsTypes.h"
#include "GeoKernel/MxAssemblyDocument.h"
#include "RenderBgfx/MxBgfxContext.h"
#include "RenderBgfx/MxCamera.h"

#include <QElapsedTimer>
#include <QImage>
#include <QPoint>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QWidget>

#include <functional>

class QFrame;
class QLabel;
class QLineEdit;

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

        void setPickFilterMode(PickFilterMode mode)
        {
            if (m_pickFilter != mode)
            {
                m_pickFilter = mode;
                m_depthLayersCache.clear();
                m_depthLayerCursor = 0;
                m_lastPickPos = QPoint(-9999, -9999);
                if (m_selection)
                    m_selection->hoveredHit = MxGeo::SmartPickHit{};
                m_middleClickTimer.stop();
                emit pickFilterChanged();
            }
        }
        PickFilterMode pickFilterMode() const { return m_pickFilter; }
        void setMiddleClickConfirmTarget(const std::function<QWidget*()>& target)
        {
            m_middleClickTimer.stop();
            m_confirmTarget = target;
        }

        // 三维视口键鼠交互模板与旋转中心管理（默认迈曦风格 + 模型旋转中心）
        void setNavigationPreset(ViewportNavigationPreset preset);
        ViewportNavigationPreset navigationPreset() const { return m_settings.navigationPreset; }
        static QString navigationPresetDisplayName(ViewportNavigationPreset preset);

        void setRotationCenterMode(RotationCenterMode mode);
        RotationCenterMode rotationCenterMode() const { return m_settings.rotationCenterMode; }
        static QString rotationCenterModeDisplayName(RotationCenterMode mode);
        void setCustomRotationCenter(const QVector3D& worldPt);
        void beginPickCustomRotationCenter();
        bool isPickingCustomRotationCenter() const { return m_pickingCustomRotationCenter; }
        QVector3D resolveOrbitPivotWorld() const;
        bool pickSurfaceWorldPointAt(const QPoint& logicalPos, QVector3D& outWorldPt);
        QPoint lastContextMenuLocalPos() const { return m_lastContextMenuLocalPos; }

        // 二维/三维交互草图绘图工具切换（支持点击-移动-点击、单点定尺寸盖章与按下拖拽双模式绘制圆/直线/矩形/圆弧/样条）
        void setSketchDrawTool(SketchDrawTool tool);
        SketchDrawTool sketchDrawTool() const;
        void cancelActiveSketchStroke();
        bool forwardSketchKeyPress(QKeyEvent* ev);
        bool isDynamicInputHudVisible() const;
        QLineEdit* dynamicInputHudEdit() const { return m_dynHudEdit; }
        bool routeKeyToDynamicInputHud(QKeyEvent* ev);

        QString viewportTitle() const { return m_title; }
        void setViewportTitle(const QString& title) { m_title = title; }

        struct CameraPoseSnapshot
        {
            QVector3D target{0.0f, 0.0f, 0.0f};
            QQuaternion orientation;
            float distance = 360.0f;
            float orthoHalfHeight = 120.0f;
            bool orthographic = true;
            bool valid = false;
        };

        void fitAll();
        void setStandardView(StandardView view);
        void alignCameraToPlane(const QVector3D& origin,
                                const QVector3D& xAxis,
                                const QVector3D& yAxis,
                                const QVector3D& normal);
        CameraPoseSnapshot captureCameraPose() const;
        void animateCameraToPose(const CameraPoseSnapshot& dstPose, int durationMs = 420);
        void animateCameraToFocusBox(const MxGeo::BBox3D& focusBox,
                                     const QVector3D& preferredViewDir,
                                     float marginScale = 1.65f,
                                     int durationMs = 420);
        void cancelCameraAnimation();
        bool isCameraAnimating() const { return m_camAnimActive; }

        // 供 MxBgfxContext 在帧渲染循环中调用
        bool syncSwapChainBeforeSubmit();
        bool prepareAndSubmit(bgfx::ViewId baseViewId);
        void releaseGpuResources();

        // 抓取与当前视口状态严格一致的 D3D11 离屏图像（用于自动化像素校验和复合 UI 截图）
        QImage grabFramebufferImage() const;

        // 触发指定屏幕坐标（逻辑像素）智能拾取或深度穿透轮换
        MxGeo::SmartPickHit performSmartPickAt(const QPoint& logicalPos, bool cycleNextDepthLayer = false);
        using AssemblyDragPreview = std::function<QString(uint32_t,const QMatrix4x4&)>;
        void setAssemblyDragPreview(AssemblyDragPreview fn) { m_assemblyDragPreview=std::move(fn); }

        int swapChainRebuildCount() const { return m_swapChainRebuildCount; }
        int depthLayerCountAtCursor() const { return static_cast<int>(m_depthLayersCache.size()); }
        int currentDepthLayerIndex() const { return m_depthLayerCursor; }

    signals:
        void pickFilterChanged();
        void hoverHitChanged(const MxGeo::SmartPickHit& hit, int depthLayerIdx, int totalDepthLayers);
        void selectionChanged();
        void panelPickHitTriggered(const MxGeo::SmartPickHit& hit);
        void viewportActivated(MxBgfxViewport* vp);
        void gizmoDragging(const QString& liveStatusText);
        void gizmoTransformCommitted(uint32_t nodeId, const QMatrix4x4& startWorldMtx, const QMatrix4x4& finalWorldMtx);
        void sketchModified();
        void sketchStatusMessage(const QString& statusText);
        void sketchEntityPicked(MxGcs::EntityId entityId, bool ctrlMulti);
        void sketchToolChanged(MxRender::SketchDrawTool tool);
        void sketchCursorMoved(const QVector2D& uv, double livePrimaryMm, double liveSecondaryMm);
        void finishedSketchClicked(int sketchIndex);
        void finishedSketchDoubleClicked(int sketchIndex);
        void middleClickConfirmRequested();
        void viewportContextMenuRequested(const QPoint& globalPos);
        void deleteSelectionRequested();
        void cameraChanged();
        void rotationCenterChanged(MxRender::RotationCenterMode mode, const QVector3D& pivotWorld);
        void statusHintRequested(const QString& message);

    protected:
        bool event(QEvent* ev) override;
        bool eventFilter(QObject* watched, QEvent* ev) override;
        void paintEvent(QPaintEvent* ev) override;
        void resizeEvent(QResizeEvent* ev) override;
        void showEvent(QShowEvent* ev) override;
        void mousePressEvent(QMouseEvent* ev) override;
        void mouseDoubleClickEvent(QMouseEvent* ev) override;
        void mouseMoveEvent(QMouseEvent* ev) override;
        void mouseReleaseEvent(QMouseEvent* ev) override;
        void wheelEvent(QWheelEvent* ev) override;
        void keyPressEvent(QKeyEvent* ev) override;
        void leaveEvent(QEvent* ev) override;
        void focusOutEvent(QFocusEvent* ev) override;
        void hideEvent(QHideEvent* ev) override;

    private:
        void beginOrbitDrag();
        void beginBoxSelectDrag(const QPoint& startPos, bool removeMode, bool appendMode);
        void updateBoxSelectOverlay(const QPoint& currentPos);
        void cancelActiveBoxSelect();
        void commitBoxSelection(const QPoint& releasePos);
        void executeSinglePointPick(const QPoint& releasePos, bool appendOrToggle, bool subtractOnly);
        bool ensureSwapChainAndOitTargets();
        void destroyOitTargets();
        MxGeo::BBox3D computeEffectiveSceneBounds() const;
        bool resolveZoomWorldAnchor(const QPoint& logicalPos, QVector3D& outWorldPt);
        void invalidateZoomAnchor();
        int pickFinishedSketchAtRay(const QVector3D& rayO, const QVector3D& rayD, float tolMm) const;
        bool computeSketchCursorTarget(const QPoint& logicalPos,
                                       QVector2D& outUv,
                                       QVector3D& outWorld3D,
                                       bool& outSnapped,
                                       int& outOrthoAxis) const;
        bool commitActiveSketchSecondPoint(const QVector2D& targetUv, const QVector3D& targetWorld3D, int orthoAxis);
        bool hitTestFeatureDirectionArrow(const QVector3D& rayO, const QVector3D& rayD, int physH) const;
        float projectRayOntoAxisParam(const QVector3D& rayO,
                                      const QVector3D& rayD,
                                      const QVector3D& axisOrigin,
                                      const QVector3D& axisDir) const;
        void ensureDynamicInputHud();
        void openDynamicSketchInputHud(const QString& promptPrefix,
                                       const QString& initialText,
                                       MxGcs::ConstraintId editCid = 0,
                                       bool editingFeatureHandle = false);
        void commitDynamicInputHud();
        void hideDynamicInputHud();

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

        // 鼠标交互、三维特征圆锥手柄拖拽、动态输入浮窗与深度穿透拾取缓存
        enum class DragMode : uint8_t
        {
            None = 0,
            Orbit,
            Pan,
            ZoomDrag,
            BoxSelect,
            GizmoDrag,
            GizmoAttach,
            FeatureArrowDrag,
            SketchPointDrag,
            SketchCircleRimDrag,
            SketchDrawDrag
        };
        DragMode m_dragMode = DragMode::None;
        QVector3D m_activeOrbitPivot{0.0f, 0.0f, 0.0f};
        bool m_pickingCustomRotationCenter = false;
        bool m_boxSelectRemoveMode = false;
        bool m_boxSelectAppendMode = false;
        bool m_pendingPointPickOnRelease = false;
        bool m_pendingPointPickAppend    = false;
        bool m_pendingPointPickSubtract  = false;
        QPoint m_lastContextMenuLocalPos{-1, -1};
        MxGcs::EntityId m_draggedSketchPt = 0;
        MxGcs::EntityId m_draggedSketchCircle = 0;
        double m_featureArrowStartValue = 0.0;
        double m_featureArrowLastValue  = 0.0;
        float  m_featureArrowStartParam = 0.0f;
        QVector3D m_featureArrowAxis{0.0f, 0.0f, 1.0f};
        QVector3D m_featureArrowOrigin{0.0f, 0.0f, 0.0f};

        QFrame*    m_dynHudFrame = nullptr;
        QLabel*    m_dynHudLabel = nullptr;
        QLineEdit* m_dynHudEdit  = nullptr;
        MxGcs::ConstraintId m_editingDimensionCid = 0;
        bool       m_editingFeatureHandle = false;
        bool       m_suppressReleaseAfterHudOpen = false;

        QPoint m_pressPos;
        QPoint m_lastMousePos;
        Qt::MouseButton m_pressedButton = Qt::NoButton;
        bool m_dragMoved = false;
        // 先等系统双击间隔结束，再向按下时的面板确认或采用当时命中的模型点。
        QTimer m_middleClickTimer;
        std::function<QWidget*()> m_confirmTarget;
        QPointer<QWidget> m_pressedPanel;
        ViewportNavigationPreset m_pressedPreset = ViewportNavigationPreset::MxSimStyle;
        uint64_t m_pressedRevision = 0;
        QVector3D m_pendingPivot;
        bool m_middleGesture=false;
        bool m_middleUsedChord=false;
        Qt::MouseButton m_chordButton=Qt::NoButton;
        void resetMiddleGesture();

        QPoint m_lastPickPos{-9999, -9999};
        QPoint m_lastZoomCursorPos{-9999, -9999};
        QVector3D m_zoomAnchorWorldPt{0.0f, 0.0f, 0.0f};
        bool m_hasZoomAnchorWorldPt = false;
        std::vector<MxGeo::SmartPickHit> m_depthLayersCache;
        AssemblyDragPreview m_assemblyDragPreview;
        MxGeo::AssemblyPositionSnapshot m_dragStartPositions;
        int m_depthLayerCursor = 0;
        QTimer m_wheelHoverDebounceTimer;
        bool m_wheelZoomCooling = false;

        // 可打断平滑推镜动画状态（任意鼠标拖拽/滚轮/标准视图切换立即中止，绝不抢占用户交互）
        void stepCameraAnimation();
        bool m_camAnimActive = false;
        int  m_camAnimDurationMs = 420;
        CameraPoseSnapshot m_camAnimStart;
        CameraPoseSnapshot m_camAnimEnd;
        QElapsedTimer m_camAnimClock;
        QTimer m_camAnimTimer;
    };
} // namespace MxRender
