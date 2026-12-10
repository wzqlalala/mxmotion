#include "RenderBgfx/MxBgfxViewport.h"
#include "RenderBgfx/MxTransformGizmo.h"
#include "Sketch/MxSketchDocument.h"

#include <QCursor>
#include <QEvent>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace MxRender
{
    MxBgfxViewport::MxBgfxViewport(const QString& viewportTitle, QWidget* parent)
        : QWidget(parent)
        , m_title(viewportTitle)
        , m_selection(&m_localFallbackSelection)
    {
        setAttribute(Qt::WA_NativeWindow, true);
        setAttribute(Qt::WA_PaintOnScreen, true);
        setAttribute(Qt::WA_NoSystemBackground, true);
        setAttribute(Qt::WA_OpaquePaintEvent, true);
        setMouseTracking(true);
        setFocusPolicy(Qt::StrongFocus);
        setMinimumSize(220, 180);

        MxBgfxContext::instance().registerViewport(this);
    }

    MxBgfxViewport::~MxBgfxViewport()
    {
        MxBgfxContext::instance().unregisterViewport(this);
        releaseGpuResources();
    }

    void MxBgfxViewport::setDocument(MxGeo::MxAssemblyDocument* doc)
    {
        m_doc = doc;
        m_depthLayersCache.clear();
        m_depthLayerCursor = 0;
        if (m_doc)
            fitAll();
        MxBgfxContext::instance().requestFrame();
    }

    void MxBgfxViewport::setSharedSelection(SceneSelectionState* sharedSel)
    {
        m_selection = sharedSel ? sharedSel : &m_localFallbackSelection;
    }

    void MxBgfxViewport::fitAll()
    {
        if (!m_doc)
            return;
        m_camera.fitBounds(m_doc->computeSceneWorldBounds(m_settings.explosionFactor));
        MxBgfxContext::instance().requestFrame();
    }

    void MxBgfxViewport::setStandardView(StandardView view)
    {
        if (m_doc)
        {
            const MxGeo::BBox3D box = m_doc->computeSceneWorldBounds(m_settings.explosionFactor);
            m_camera.setStandardView(view, &box);
        }
        else
        {
            m_camera.setStandardView(view, nullptr);
        }
        MxBgfxContext::instance().requestFrame();
    }

    void MxBgfxViewport::alignCameraToPlane(const QVector3D& origin,
                                            const QVector3D& xAxis,
                                            const QVector3D& yAxis,
                                            const QVector3D& normal)
    {
        const QVector3D u = xAxis.normalized();
        const QVector3D v = yAxis.normalized();
        const QVector3D n = normal.normalized();
        m_camera.setTarget(origin);
        m_camera.setOrientation(QQuaternion::fromAxes(u, v, n));
        MxBgfxContext::instance().requestFrame();
    }

    void MxBgfxViewport::destroyOitTargets()
    {
        if (bgfx::isValid(m_oitFb))        { bgfx::destroy(m_oitFb);        m_oitFb        = BGFX_INVALID_HANDLE; }
        if (bgfx::isValid(m_oitAccumTex))  { bgfx::destroy(m_oitAccumTex);  m_oitAccumTex  = BGFX_INVALID_HANDLE; }
        if (bgfx::isValid(m_oitRevealTex)) { bgfx::destroy(m_oitRevealTex); m_oitRevealTex = BGFX_INVALID_HANDLE; }
        if (bgfx::isValid(m_depthTex))     { bgfx::destroy(m_depthTex);     m_depthTex     = BGFX_INVALID_HANDLE; }
    }

    void MxBgfxViewport::releaseGpuResources()
    {
        if (!MxBgfxContext::instance().isInitialized())
        {
            m_swapChainFb  = BGFX_INVALID_HANDLE;
            m_oitFb        = BGFX_INVALID_HANDLE;
            m_oitAccumTex  = BGFX_INVALID_HANDLE;
            m_oitRevealTex = BGFX_INVALID_HANDLE;
            m_depthTex     = BGFX_INVALID_HANDLE;
            m_boundHwnd    = nullptr;
            m_fbWidth      = 0;
            m_fbHeight     = 0;
            return;
        }

        if (bgfx::isValid(m_swapChainFb))
        {
            bgfx::destroy(m_swapChainFb);
            m_swapChainFb = BGFX_INVALID_HANDLE;
        }
        destroyOitTargets();
        m_boundHwnd = nullptr;
        m_fbWidth   = 0;
        m_fbHeight  = 0;
    }

    void MxBgfxViewport::ensureSwapChainAndOitTargets()
    {
        if (!MxBgfxContext::instance().isInitialized())
            return;

        const qreal dpr = std::max(devicePixelRatioF(), 1.0);
        const int physW = std::max(static_cast<int>(std::lround(width()  * dpr)), 16);
        const int physH = std::max(static_cast<int>(std::lround(height() * dpr)), 16);
        void* curHwnd = reinterpret_cast<void*>(winId());
        if (!curHwnd)
            return;

        const bool hwndChanged = m_hwndDirty || (curHwnd != m_boundHwnd) || !bgfx::isValid(m_swapChainFb);
        const bool sizeChanged = (physW != m_fbWidth) || (physH != m_fbHeight) || !bgfx::isValid(m_oitFb);
        if (!hwndChanged && !sizeChanged)
            return;

        // 先按新像素分辨率重建共享 D24S8 深度缓冲与 OIT 双目标帧缓冲
        if (hwndChanged || sizeChanged)
        {
            destroyOitTargets();
            const uint16_t w16 = static_cast<uint16_t>(physW);
            const uint16_t h16 = static_cast<uint16_t>(physH);
            const uint64_t clampRt = BGFX_TEXTURE_RT | BGFX_SAMPLER_U_CLAMP | BGFX_SAMPLER_V_CLAMP;

            m_depthTex     = bgfx::createTexture2D(w16, h16, false, 1, bgfx::TextureFormat::D24S8,   BGFX_TEXTURE_RT);
            m_oitAccumTex  = bgfx::createTexture2D(w16, h16, false, 1, bgfx::TextureFormat::RGBA16F, clampRt);
            m_oitRevealTex = bgfx::createTexture2D(w16, h16, false, 1, bgfx::TextureFormat::R8,      clampRt);

            bgfx::Attachment oitAtts[3];
            oitAtts[0].init(m_oitAccumTex,  bgfx::Access::Write, 0, 1, 0, BGFX_ATTACHMENT_NONE);
            oitAtts[1].init(m_oitRevealTex, bgfx::Access::Write, 0, 1, 0, BGFX_ATTACHMENT_NONE);
            oitAtts[2].init(m_depthTex,     bgfx::Access::Write, 0, 1, 0, BGFX_ATTACHMENT_NONE);
            m_oitFb = bgfx::createFrameBuffer(3, oitAtts, false);
        }

        bgfx::SwapChain sc;
        sc.nwh               = curHwnd;
        sc.width             = static_cast<uint32_t>(physW);
        sc.height            = static_cast<uint32_t>(physH);
        sc.formatColor       = bgfx::TextureFormat::BGRA8;
        sc.formatDepthStencil = bgfx::TextureFormat::D24S8;
        sc.depth             = m_depthTex;

        if (hwndChanged)
        {
            if (bgfx::isValid(m_swapChainFb))
            {
                bgfx::destroy(m_swapChainFb);
                m_swapChainFb = BGFX_INVALID_HANDLE;
                // 必须立即冲刷 cmdPost 让 DXGI 先解绑旧 IDXGISwapChain，再在同一/新 HWND 上创建新 SwapChain
                bgfx::frame(BGFX_FRAME_FLUSH);
            }
            m_swapChainFb = bgfx::createFrameBuffer(sc);
            ++m_swapChainRebuildCount;
        }
        else if (sizeChanged)
        {
            bgfx::updateSwapChain(m_swapChainFb, sc);
        }

        m_boundHwnd = curHwnd;
        m_fbWidth   = physW;
        m_fbHeight  = physH;
        m_hwndDirty = false;
    }

    bool MxBgfxViewport::prepareAndSubmit(bgfx::ViewId baseViewId)
    {
        if (!m_doc || !MxBgfxContext::instance().isInitialized())
            return false;

        ensureSwapChainAndOitTargets();
        if (!bgfx::isValid(m_swapChainFb) || m_fbWidth < 4 || m_fbHeight < 4)
            return false;

        ViewportTargets targets;
        targets.targetFb     = m_swapChainFb;
        targets.oitFb        = m_oitFb;
        targets.oitAccumTex  = m_oitAccumTex;
        targets.oitRevealTex = m_oitRevealTex;
        targets.depthTex     = m_depthTex;
        targets.width        = m_fbWidth;
        targets.height       = m_fbHeight;

        MxBgfxContext::instance().submitViewportPasses(
            baseViewId, targets, *m_doc, m_camera, m_settings, *m_selection);
        return true;
    }

    QImage MxBgfxViewport::grabFramebufferImage() const
    {
        if (!m_doc || !MxBgfxContext::instance().isInitialized())
            return QImage();
        const qreal dpr = std::max(devicePixelRatioF(), 1.0);
        const int physW = std::max(static_cast<int>(std::lround(width()  * dpr)), 32);
        const int physH = std::max(static_cast<int>(std::lround(height() * dpr)), 32);
        QImage img = MxBgfxContext::instance().renderOffscreenImage(
            *m_doc, m_camera, m_settings, *m_selection, physW, physH);
        img.setDevicePixelRatio(dpr);
        return img;
    }

    MxGeo::SmartPickHit MxBgfxViewport::performSmartPickAt(const QPoint& logicalPos, bool cycleNextDepthLayer)
    {
        MxGeo::SmartPickHit result;
        if (!m_doc || !MxBgfxContext::instance().isInitialized())
            return result;

        const qreal dpr = std::max(devicePixelRatioF(), 1.0);
        const int physW = std::max(static_cast<int>(std::lround(width()  * dpr)), 16);
        const int physH = std::max(static_cast<int>(std::lround(height() * dpr)), 16);
        const int px    = static_cast<int>(std::lround(logicalPos.x() * dpr));
        const int py    = static_cast<int>(std::lround(logicalPos.y() * dpr));

        if (cycleNextDepthLayer)
        {
            const bool sameSpot = (logicalPos - m_lastPickPos).manhattanLength() <= 4;
            if (!sameSpot || m_depthLayersCache.empty())
            {
                QVector3D rayO, rayD;
                m_camera.screenRay(static_cast<float>(px), static_cast<float>(py),
                                   physW, physH, rayO, rayD, MxBgfxContext::instance().homogeneousDepth());
                m_depthLayersCache = m_doc->raycastDepthLayers(rayO, rayD, m_settings.explosionFactor);
                m_depthLayerCursor = 0;
                m_lastPickPos = logicalPos;
            }
            if (!m_depthLayersCache.empty())
            {
                m_depthLayerCursor = (m_depthLayerCursor + 1) % static_cast<int>(m_depthLayersCache.size());
                result = m_depthLayersCache[static_cast<std::size_t>(m_depthLayerCursor)];
            }
        }
        else
        {
            result = MxBgfxContext::instance().pickAtPixel(
                *m_doc, m_camera, m_settings, m_pickFilter, px, py, physW, physH);
            m_lastPickPos = logicalPos;

            // 同步计算当前光标处可穿透层数，供状态栏实时提示 "[深度层 1/N，按 Tab 穿透]"
            QVector3D rayO, rayD;
            m_camera.screenRay(static_cast<float>(px), static_cast<float>(py),
                               physW, physH, rayO, rayD, MxBgfxContext::instance().homogeneousDepth());
            m_depthLayersCache = m_doc->raycastDepthLayers(rayO, rayD, m_settings.explosionFactor);
            m_depthLayerCursor = 0;
        }

        if (!(m_selection->hoveredHit == result))
        {
            m_selection->hoveredHit = result;
            emit hoverHitChanged(result,
                                 m_depthLayersCache.empty() ? 0 : (m_depthLayerCursor + 1),
                                 static_cast<int>(m_depthLayersCache.size()));
            MxBgfxContext::instance().requestFrame();
        }
        else if (cycleNextDepthLayer)
        {
            emit hoverHitChanged(result,
                                 m_depthLayersCache.empty() ? 0 : (m_depthLayerCursor + 1),
                                 static_cast<int>(m_depthLayersCache.size()));
        }
        return result;
    }

    bool MxBgfxViewport::event(QEvent* ev)
    {
        if (ev->type() == QEvent::WinIdChange)
        {
            // QtADS 停靠区拖出浮动 / 重新吸回停靠导致原生 HWND 重建：立刻解绑并冲刷释放旧 SwapChain，再标记新句柄重建
            if (MxBgfxContext::instance().isInitialized() && bgfx::isValid(m_swapChainFb))
            {
                bgfx::destroy(m_swapChainFb);
                m_swapChainFb = BGFX_INVALID_HANDLE;
                m_boundHwnd   = nullptr;
                bgfx::frame(BGFX_FRAME_FLUSH);
            }
            m_hwndDirty = true;
            MxBgfxContext::instance().requestFrame();
        }
        else if (ev->type() == QEvent::KeyPress)
        {
            auto* ke = static_cast<QKeyEvent*>(ev);
            if (ke->key() == Qt::Key_Tab)
            {
                // 拦截 Tab 键用于多层外壳穿透拾取（禁止焦点跳出视口）
                const QPoint pos = mapFromGlobal(QCursor::pos());
                const QPoint targetPos = rect().contains(pos) ? pos : QPoint(width() / 2, height() / 2);
                performSmartPickAt(targetPos, true);
                return true;
            }
        }
        return QWidget::event(ev);
    }

    void MxBgfxViewport::paintEvent(QPaintEvent*)
    {
        MxBgfxContext::instance().requestFrame();
    }

    void MxBgfxViewport::resizeEvent(QResizeEvent* ev)
    {
        QWidget::resizeEvent(ev);
        MxBgfxContext::instance().requestFrame();
    }

    void MxBgfxViewport::showEvent(QShowEvent* ev)
    {
        QWidget::showEvent(ev);
        MxBgfxContext::instance().requestFrame();
    }

    void MxBgfxViewport::mousePressEvent(QMouseEvent* ev)
    {
        setFocus();
        emit viewportActivated(this);

        m_pressPos = ev->pos();
        m_lastMousePos = ev->pos();
        m_dragMoved = false;

        if (ev->button() == Qt::RightButton || (ev->button() == Qt::MiddleButton && !(ev->modifiers() & Qt::ShiftModifier)))
        {
            m_dragMode = DragMode::Orbit;
        }
        else if ((ev->button() == Qt::MiddleButton && (ev->modifiers() & Qt::ShiftModifier))
              || (ev->button() == Qt::LeftButton && (ev->modifiers() & Qt::AltModifier)))
        {
            m_dragMode = DragMode::Pan;
        }
        else if (ev->button() == Qt::LeftButton)
        {
            const qreal dpr = std::max(devicePixelRatioF(), 1.0);
            const int physW = std::max(static_cast<int>(std::lround(width()  * dpr)), 16);
            const int physH = std::max(static_cast<int>(std::lround(height() * dpr)), 16);
            const int px    = static_cast<int>(std::lround(ev->pos().x() * dpr));
            const int py    = static_cast<int>(std::lround(ev->pos().y() * dpr));

            // 1. 先检测左下角三维交互式坐标系 (X/Y/Z 轴箭头、负向圆点、青色等轴测球) 点击切视角
            StandardView hitStdView = StandardView::Isometric;
            TriadHitZone hitZone = TriadHitZone::None;
            if (m_settings.showCoordTriad && MxBgfxContext::instance().hitTestCoordTriad(
                    m_camera, px, py, physW, physH, hitStdView, &hitZone))
            {
                m_settings.hoveredTriadZone = hitZone;
                setStandardView(hitStdView);
                m_dragMode = DragMode::None;
                return;
            }

            QVector3D rayO, rayD;
            m_camera.screenRay(static_cast<float>(px), static_cast<float>(py),
                               physW, physH, rayO, rayD, MxBgfxContext::instance().homogeneousDepth());

            // 2. 检测 3D Transform Gizmo 三轴箭头 / 平面滑块 / 旋转圆环操纵手柄
            if (m_doc && m_selection && m_selection->transformGizmo
                && m_selection->transformGizmo->isEnabled()
                && m_selection->transformGizmo->targetNodeId() != 0)
            {
                MxTransformGizmo* gizmo = m_selection->transformGizmo;
                const float worldScale = gizmo->computeWorldScale(m_camera, physH);
                const GizmoHandle handle = gizmo->hitTest(rayO, rayD, worldScale);
                if (handle != GizmoHandle::None)
                {
                    const QMatrix4x4 startWorld = m_doc->effectiveWorldMatrix(gizmo->targetNodeId(), 0.0f);
                    if (gizmo->beginDrag(handle, startWorld, rayO, rayD))
                    {
                        m_dragMode = DragMode::GizmoDrag;
                        m_dragMoved = true;
                        setCursor(Qt::ClosedHandCursor);
                        MxBgfxContext::instance().requestFrame();
                        return;
                    }
                }
            }

            // 3. 检测激活的 2D/3D 草图控制点零空间流形拖拽
            if (m_selection && m_selection->activeSketch && m_selection->activeSketch->isActiveInViewport())
            {
                const float tolMm = std::max(m_camera.distance() * 0.025f, 4.0f);
                const MxGcs::EntityId hitPt = m_selection->activeSketch->pickNearestSketchPoint(rayO, rayD, tolMm);
                if (hitPt != 0)
                {
                    m_draggedSketchPt = hitPt;
                    m_dragMode = DragMode::SketchPointDrag;
                    m_dragMoved = true;
                    setCursor(Qt::CrossCursor);
                    return;
                }
            }

            m_dragMode = DragMode::Orbit;
        }
    }

    void MxBgfxViewport::mouseMoveEvent(QMouseEvent* ev)
    {
        const QPoint delta = ev->pos() - m_lastMousePos;
        m_lastMousePos = ev->pos();

        const qreal dpr = std::max(devicePixelRatioF(), 1.0);
        const int physW = std::max(static_cast<int>(std::lround(width()  * dpr)), 16);
        const int physH = std::max(static_cast<int>(std::lround(height() * dpr)), 16);
        const int px    = static_cast<int>(std::lround(ev->pos().x() * dpr));
        const int py    = static_cast<int>(std::lround(ev->pos().y() * dpr));

        if (m_dragMode != DragMode::None && (ev->buttons() != Qt::NoButton))
        {
            if ((ev->pos() - m_pressPos).manhattanLength() > 3)
                m_dragMoved = true;

            if (m_dragMode == DragMode::GizmoDrag)
            {
                if (m_doc && m_selection && m_selection->transformGizmo)
                {
                    QVector3D rayO, rayD;
                    m_camera.screenRay(static_cast<float>(px), static_cast<float>(py),
                                       physW, physH, rayO, rayD, MxBgfxContext::instance().homogeneousDepth());
                    QMatrix4x4 newWorldMtx;
                    QString statusText;
                    const bool snap = (ev->modifiers() & Qt::ShiftModifier) != 0;
                    if (m_selection->transformGizmo->updateDrag(rayO, rayD, snap, newWorldMtx, &statusText))
                    {
                        m_doc->setNodeWorldTransform(m_selection->transformGizmo->targetNodeId(), newWorldMtx);
                        emit gizmoDragging(statusText);
                    }
                }
                MxBgfxContext::instance().requestFrame();
                return;
            }

            if (m_dragMode == DragMode::SketchPointDrag)
            {
                if (m_selection && m_selection->activeSketch && m_draggedSketchPt != 0)
                {
                    MxSketch::MxSketchDocument* sk = m_selection->activeSketch;
                    QVector3D rayO, rayD;
                    m_camera.screenRay(static_cast<float>(px), static_cast<float>(py),
                                       physW, physH, rayO, rayD, MxBgfxContext::instance().homogeneousDepth());
                    if (!sk->is3DSketch())
                    {
                        QVector2D targetUv;
                        if (sk->sketchPlane().intersectRay(rayO, rayD, targetUv))
                        {
                            sk->solver().solveWithDrag2D(m_draggedSketchPt, targetUv);
                            sk->solveAndDiagnose();
                            emit sketchModified();
                        }
                    }
                    else
                    {
                        const QVector3D curPt = sk->solver().getPoint3D(m_draggedSketchPt);
                        const QVector3D camFwd = m_camera.forwardDir();
                        const float denom = QVector3D::dotProduct(rayD, camFwd);
                        if (std::abs(denom) > 1e-5f)
                        {
                            const float t = QVector3D::dotProduct(curPt - rayO, camFwd) / denom;
                            if (t > 0.0f)
                            {
                                sk->solver().solveWithDrag3D(m_draggedSketchPt, rayO + rayD * t);
                                sk->solveAndDiagnose();
                                emit sketchModified();
                            }
                        }
                    }
                }
                MxBgfxContext::instance().requestFrame();
                return;
            }

            if (m_dragMode == DragMode::Orbit)
                m_camera.orbit(static_cast<float>(delta.x()), static_cast<float>(delta.y()));
            else if (m_dragMode == DragMode::Pan)
                m_camera.pan(static_cast<float>(delta.x()), static_cast<float>(delta.y()), width(), height());

            MxBgfxContext::instance().requestFrame();
            return;
        }

        // 无按键时：先检测左下角交互式三维坐标系悬停高亮与手型光标
        if (m_settings.showCoordTriad)
        {
            StandardView dummyView = StandardView::Isometric;
            TriadHitZone zone = TriadHitZone::None;
            MxBgfxContext::instance().hitTestCoordTriad(m_camera, px, py, physW, physH, dummyView, &zone);
            if (zone != m_settings.hoveredTriadZone)
            {
                m_settings.hoveredTriadZone = zone;
                MxBgfxContext::instance().requestFrame();
            }
            if (zone != TriadHitZone::None)
            {
                setCursor(Qt::PointingHandCursor);
                return;
            }
        }

        // 其次检测 3D Transform Gizmo 手柄悬停高亮
        if (m_selection && m_selection->transformGizmo
            && m_selection->transformGizmo->isEnabled()
            && m_selection->transformGizmo->targetNodeId() != 0)
        {
            QVector3D rayO, rayD;
            m_camera.screenRay(static_cast<float>(px), static_cast<float>(py),
                               physW, physH, rayO, rayD, MxBgfxContext::instance().homogeneousDepth());
            const float worldScale = m_selection->transformGizmo->computeWorldScale(m_camera, physH);
            const GizmoHandle hov = m_selection->transformGizmo->hitTest(rayO, rayD, worldScale);
            if (hov != m_selection->transformGizmo->hoveredHandle())
            {
                m_selection->transformGizmo->setHoveredHandle(hov);
                MxBgfxContext::instance().requestFrame();
            }
            if (hov != GizmoHandle::None)
            {
                setCursor(Qt::OpenHandCursor);
                return;
            }
        }
        unsetCursor();

        // 无拖拽时执行实时 GPU 子拓扑智能悬停预高亮与解析孔轴推理
        performSmartPickAt(ev->pos(), false);
    }

    void MxBgfxViewport::mouseReleaseEvent(QMouseEvent* ev)
    {
        if (m_dragMode == DragMode::GizmoDrag && ev->button() == Qt::LeftButton)
        {
            unsetCursor();
            if (m_selection && m_selection->transformGizmo)
            {
                const uint32_t targetId = m_selection->transformGizmo->targetNodeId();
                QMatrix4x4 startWorldMtx, finalWorldMtx;
                m_selection->transformGizmo->endDrag(startWorldMtx, finalWorldMtx);
                m_dragMode = DragMode::None;
                emit gizmoTransformCommitted(targetId, startWorldMtx, finalWorldMtx);
                MxBgfxContext::instance().requestFrame();
                return;
            }
        }
        if (m_dragMode == DragMode::SketchPointDrag && ev->button() == Qt::LeftButton)
        {
            unsetCursor();
            m_draggedSketchPt = 0;
            m_dragMode = DragMode::None;
            emit sketchModified();
            MxBgfxContext::instance().requestFrame();
            return;
        }

        if (ev->button() == Qt::LeftButton && !m_dragMoved)
        {
            // 若刚刚已通过 Tab 穿透到内部层，直接采纳当前悬停命中，否则执行实时拾取
            MxGeo::SmartPickHit hit = m_selection->hoveredHit;
            if (!hit.isValid() || (ev->pos() - m_lastPickPos).manhattanLength() > 4)
                hit = performSmartPickAt(ev->pos(), false);

            const bool ctrlMulti = (ev->modifiers() & Qt::ControlModifier) != 0;
            if (!ctrlMulti)
                m_selection->selectedHits.clear();

            if (hit.isValid())
            {
                auto it = std::find(m_selection->selectedHits.begin(), m_selection->selectedHits.end(), hit);
                if (ctrlMulti && it != m_selection->selectedHits.end())
                    m_selection->selectedHits.erase(it);
                else if (it == m_selection->selectedHits.end())
                    m_selection->selectedHits.push_back(hit);
            }

            emit selectionChanged();
            MxBgfxContext::instance().requestFrame();
        }
        m_dragMode = DragMode::None;
    }

    void MxBgfxViewport::wheelEvent(QWheelEvent* ev)
    {
        const float steps = static_cast<float>(ev->angleDelta().y()) / 120.0f;
        if (std::abs(steps) < 1e-3f)
            return;

        // Alt + 滚轮：原位穿透拾取内部遮挡层（等同于 Tab 循环穿透）
        if (ev->modifiers() & Qt::AltModifier)
        {
#if QT_VERSION >= QT_VERSION_CHECK(5, 14, 0)
            const QPoint pt = ev->position().toPoint();
#else
            const QPoint pt = ev->pos();
#endif
            performSmartPickAt(pt, true);
            ev->accept();
            return;
        }

#if QT_VERSION >= QT_VERSION_CHECK(5, 14, 0)
        const QPointF pos = ev->position();
#else
        const QPointF pos = ev->posF();
#endif
        m_camera.zoomAtPixel(steps, static_cast<float>(pos.x()), static_cast<float>(pos.y()), width(), height());
        MxBgfxContext::instance().requestFrame();
        ev->accept();
    }

    void MxBgfxViewport::keyPressEvent(QKeyEvent* ev)
    {
        if (ev->key() == Qt::Key_F)
        {
            fitAll();
            return;
        }
        if (ev->key() == Qt::Key_Escape)
        {
            m_selection->selectedHits.clear();
            emit selectionChanged();
            MxBgfxContext::instance().requestFrame();
            return;
        }
        QWidget::keyPressEvent(ev);
    }

    void MxBgfxViewport::leaveEvent(QEvent* ev)
    {
        QWidget::leaveEvent(ev);
        bool dirty = false;
        if (m_settings.hoveredTriadZone != TriadHitZone::None)
        {
            m_settings.hoveredTriadZone = TriadHitZone::None;
            dirty = true;
        }
        if (m_selection->hoveredHit.isValid())
        {
            m_selection->hoveredHit = MxGeo::SmartPickHit{};
            emit hoverHitChanged(m_selection->hoveredHit, 0, 0);
            dirty = true;
        }
        if (dirty)
            MxBgfxContext::instance().requestFrame();
    }
} // namespace MxRender
