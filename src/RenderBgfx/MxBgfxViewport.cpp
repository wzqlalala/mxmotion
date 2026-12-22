#include "RenderBgfx/MxBgfxViewport.h"
#include "../Foundation/MxInteractionBindings.h"
#include "RenderBgfx/MxTransformGizmo.h"
#include "Sketch/MxSketchDocument.h"
#include "UiShell/MxAsyncTaskRunner.h"
#include "UiPalette.h"

#include <QApplication>
#include <QCoreApplication>
#include <QCursor>
#include <QEvent>
#include <QFocusEvent>
#include <QFrame>
#include <QHideEvent>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QStringList>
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

        m_middleClickTimer.setSingleShot(true);
        m_middleClickTimer.setTimerType(Qt::PreciseTimer);
        connect(&m_middleClickTimer, &QTimer::timeout, this, [this] {
            if (!isVisible() || MxUi::MxAsyncTaskRunner::isBusy() ||
                m_settings.navigationPreset != m_pressedPreset || (m_doc && m_doc->revision() != m_pressedRevision))
                return;
            if (m_settings.navigationPreset == ViewportNavigationPreset::MiddleChordStyle)
            {
                if (m_selection && m_selection->activeSketch && m_selection->activeSketch->isActiveInViewport())
                    return;
                m_camera.setTarget(m_pendingPivot);
                setCustomRotationCenter(m_pendingPivot);
                emit cameraChanged();
            }
            else if (m_pressedPanel && m_confirmTarget && m_confirmTarget() == m_pressedPanel.data())
            {
                emit middleClickConfirmRequested();
            }
        });
        connect(this, &MxBgfxViewport::cameraChanged, &m_middleClickTimer, &QTimer::stop);
        connect(this, &MxBgfxViewport::rotationCenterChanged, &m_middleClickTimer, &QTimer::stop);

        m_wheelHoverDebounceTimer.setSingleShot(true);
        m_wheelHoverDebounceTimer.setInterval(75);
        connect(&m_wheelHoverDebounceTimer, &QTimer::timeout, this, [this] {
            m_wheelZoomCooling = false;
            if (isVisible() && m_dragMode == DragMode::None)
            {
                const QPoint localCur = mapFromGlobal(QCursor::pos());
                if (rect().contains(localCur))
                    performSmartPickAt(localCur, false);
            }
        });

        m_camAnimTimer.setInterval(16);
        connect(&m_camAnimTimer, &QTimer::timeout, this, [this] {
            stepCameraAnimation();
        });

        MxBgfxContext::instance().registerViewport(this);
    }

    MxBgfxViewport::~MxBgfxViewport()
    {
        cancelCameraAnimation();
        hideDynamicInputHud();
        MxBgfxContext::instance().unregisterViewport(this);
        releaseGpuResources();
    }

    void MxBgfxViewport::setDocument(MxGeo::MxAssemblyDocument* doc)
    {
        resetMiddleGesture();
        m_doc = doc;
        m_depthLayersCache.clear();
        m_depthLayerCursor = 0;
        if (m_doc)
            fitAll();
        MxBgfxContext::instance().requestFrame();
    }

    void MxBgfxViewport::setSharedSelection(SceneSelectionState* sharedSel)
    {
        resetMiddleGesture();
        m_selection = sharedSel ? sharedSel : &m_localFallbackSelection;
    }

    QString MxBgfxViewport::navigationPresetDisplayName(ViewportNavigationPreset preset)
    {
        switch (preset)
        {
        case ViewportNavigationPreset::MiddleChordStyle: return QStringLiteral("中键组合操作");
        case ViewportNavigationPreset::MxSimStyle:         return QStringLiteral("迈曦风格");
        case ViewportNavigationPreset::MidOrbitCadStyle:   return QStringLiteral("中键旋转");
        case ViewportNavigationPreset::RightOrbitCaeStyle: return QStringLiteral("右键旋转");
        case ViewportNavigationPreset::CtrlModCaeStyle:    return QStringLiteral("组合键操作");
        }
        return QStringLiteral("迈曦风格");
    }

    QString MxBgfxViewport::rotationCenterModeDisplayName(RotationCenterMode mode)
    {
        switch (mode)
        {
        case RotationCenterMode::ModelCenter:  return QStringLiteral("模型旋转中心");
        case RotationCenterMode::CustomCenter: return QStringLiteral("自定义旋转中心");
        case RotationCenterMode::ViewCenter:   return QStringLiteral("视图旋转中心");
        }
        return QStringLiteral("模型旋转中心");
    }

    void MxBgfxViewport::resetMiddleGesture()
    {
        m_middleClickTimer.stop();
        m_pressedPanel.clear();
        if(m_middleGesture || m_chordButton!=Qt::NoButton || m_pressedButton == Qt::MiddleButton) {
            m_pressedButton = Qt::NoButton;
            m_middleGesture=false;
            m_chordButton=Qt::NoButton;
            m_dragMode=DragMode::None;
            m_settings.orbitPivotIndicatorActive=false;
            invalidateZoomAnchor();
        }
    }

    void MxBgfxViewport::setNavigationPreset(ViewportNavigationPreset preset)
    {
        resetMiddleGesture();
        cancelActiveBoxSelect();
        m_settings.navigationPreset = preset;
        MxBgfxContext::instance().requestFrame();
    }

    QVector3D MxBgfxViewport::resolveOrbitPivotWorld() const
    {
        const MxGeo::BBox3D effBox = computeEffectiveSceneBounds();
        if (m_settings.rotationCenterMode == RotationCenterMode::CustomCenter && m_settings.hasCustomRotationCenter)
        {
            if (!effBox.isValid() ||
                (m_settings.customRotationCenterWorld - effBox.center()).length() <= std::max(effBox.diagonal() * 3.0f, 1000.0f))
            {
                return m_settings.customRotationCenterWorld;
            }
        }
        if (m_settings.rotationCenterMode == RotationCenterMode::ViewCenter)
            return m_camera.target();

        if (effBox.isValid())
        {
            const QVector3D modelCtr = effBox.center();
            const int vpW = width();
            const int vpH = height();
            if (vpW >= 32 && vpH >= 32)
            {
                QPointF scrPt;
                const bool inFront = m_camera.worldToScreen(
                    modelCtr, vpW, vpH, scrPt, nullptr, MxBgfxContext::instance().homogeneousDepth());
                const QRectF padRect(-0.15 * vpW, -0.15 * vpH, 1.30 * vpW, 1.30 * vpH);
                // 当用户大幅局部放大并平移使全局模型中心已移出当前视口画面外时，自动围绕当前观察目标旋转，防止局部特征一转飞出屏幕
                if (!inFront || !padRect.contains(scrPt))
                    return m_camera.target();
            }
            return modelCtr;
        }
        return m_camera.target();
    }

    void MxBgfxViewport::setRotationCenterMode(RotationCenterMode mode)
    {
        m_pickingCustomRotationCenter = false;
        unsetCursor();
        if (mode == RotationCenterMode::CustomCenter && !m_settings.hasCustomRotationCenter)
        {
            m_settings.customRotationCenterWorld = resolveOrbitPivotWorld();
            m_settings.hasCustomRotationCenter = true;
        }
        m_settings.rotationCenterMode = mode;
        const QVector3D piv = resolveOrbitPivotWorld();
        m_settings.activeOrbitPivotWorld = piv;
        emit rotationCenterChanged(mode, piv);
        MxBgfxContext::instance().requestFrame();
    }

    void MxBgfxViewport::setCustomRotationCenter(const QVector3D& worldPt)
    {
        m_pickingCustomRotationCenter = false;
        unsetCursor();
        m_settings.customRotationCenterWorld = worldPt;
        m_settings.hasCustomRotationCenter    = true;
        m_settings.rotationCenterMode        = RotationCenterMode::CustomCenter;
        m_settings.activeOrbitPivotWorld     = worldPt;
        emit rotationCenterChanged(RotationCenterMode::CustomCenter, worldPt);
        emit statusHintRequested(QStringLiteral("自定义旋转中心已设为 %1, %2, %3 mm")
            .arg(worldPt.x(), 0, 'f', 2)
            .arg(worldPt.y(), 0, 'f', 2)
            .arg(worldPt.z(), 0, 'f', 2));
        MxBgfxContext::instance().requestFrame();
    }

    void MxBgfxViewport::beginPickCustomRotationCenter()
    {
        resetMiddleGesture();
        cancelActiveBoxSelect();
        m_pickingCustomRotationCenter = true;
        setCursor(Qt::CrossCursor);
        emit statusHintRequested(QStringLiteral("请点击三维模型表面、边或顶点指定自定义旋转中心，按 Esc 取消"));
        MxBgfxContext::instance().requestFrame();
    }

    bool MxBgfxViewport::pickSurfaceWorldPointAt(const QPoint& logicalPos, QVector3D& outWorldPt)
    {
        if (!m_doc || !MxBgfxContext::instance().isInitialized() || !rect().contains(logicalPos))
            return false;
        const qreal dpr = std::max(devicePixelRatioF(), 1.0);
        const int physW = std::max(static_cast<int>(std::lround(width()  * dpr)), 16);
        const int physH = std::max(static_cast<int>(std::lround(height() * dpr)), 16);
        const int px    = static_cast<int>(std::lround(logicalPos.x() * dpr));
        const int py    = static_cast<int>(std::lround(logicalPos.y() * dpr));
        const MxGeo::SmartPickHit hit = MxBgfxContext::instance().pickAtPixel(
            *m_doc, m_camera, m_settings, PickFilterMode::SmartAll, px, py, physW, physH);
        if (hit.isValid())
        {
            outWorldPt = hit.worldHitPoint;
            return true;
        }
        return false;
    }

    void MxBgfxViewport::beginOrbitDrag()
    {
        m_dragMode = DragMode::Orbit;
        m_activeOrbitPivot = resolveOrbitPivotWorld();
        m_settings.activeOrbitPivotWorld = m_activeOrbitPivot;
        m_settings.orbitPivotIndicatorActive = true;
    }

    void MxBgfxViewport::beginBoxSelectDrag(const QPoint& startPos, bool removeMode, bool appendMode)
    {
        m_dragMode = DragMode::BoxSelect;
        m_boxSelectRemoveMode = removeMode;
        m_boxSelectAppendMode = appendMode;
        if (m_selection)
        {
            m_selection->boxSelectActive = false;
            m_selection->boxSelectRemoveMode = removeMode;
            m_selection->boxSelectCrossingMode = false;
            m_selection->boxSelectRectPhysical = QRect();
        }
        Q_UNUSED(startPos);
    }

    void MxBgfxViewport::updateBoxSelectOverlay(const QPoint& currentPos)
    {
        if (!m_selection)
            return;
        const qreal dpr = std::max(devicePixelRatioF(), 1.0);
        const int x0 = static_cast<int>(std::lround(m_pressPos.x() * dpr));
        const int y0 = static_cast<int>(std::lround(m_pressPos.y() * dpr));
        const int x1 = static_cast<int>(std::lround(currentPos.x() * dpr));
        const int y1 = static_cast<int>(std::lround(currentPos.y() * dpr));
        m_selection->boxSelectActive = (std::abs(x1 - x0) >= 3 || std::abs(y1 - y0) >= 3);
        m_selection->boxSelectRemoveMode = m_boxSelectRemoveMode;
        m_selection->boxSelectCrossingMode = (x1 < x0);
        m_selection->boxSelectRectPhysical = QRect(QPoint(x0, y0), QPoint(x1, y1)).normalized();
    }

    void MxBgfxViewport::cancelActiveBoxSelect()
    {
        if (m_selection && m_selection->boxSelectActive)
        {
            m_selection->boxSelectActive = false;
            m_selection->boxSelectRectPhysical = QRect();
            MxBgfxContext::instance().requestFrame();
        }
        if (m_dragMode == DragMode::BoxSelect)
            m_dragMode = DragMode::None;
        m_pendingPointPickOnRelease = false;
    }

    void MxBgfxViewport::commitBoxSelection(const QPoint& releasePos)
    {
        if (!m_selection)
            return;
        const qreal dpr = std::max(devicePixelRatioF(), 1.0);
        const int physW = std::max(static_cast<int>(std::lround(width()  * dpr)), 16);
        const int physH = std::max(static_cast<int>(std::lround(height() * dpr)), 16);
        const QRect physRect = QRect(
            QPoint(static_cast<int>(std::lround(m_pressPos.x() * dpr)),
                   static_cast<int>(std::lround(m_pressPos.y() * dpr))),
            QPoint(static_cast<int>(std::lround(releasePos.x() * dpr)),
                   static_cast<int>(std::lround(releasePos.y() * dpr)))).normalized();

        m_selection->boxSelectActive = false;
        m_selection->boxSelectRectPhysical = QRect();

        if (!m_doc || physRect.width() < 3 || physRect.height() < 3)
        {
            MxBgfxContext::instance().requestFrame();
            return;
        }

        // 二维活动草图处于选择模式时支持框选草图图元
        if (m_selection->activeSketch && m_selection->activeSketch->isActiveInViewport()
            && !m_selection->activeSketch->is3DSketch()
            && m_selection->sketchPreview.activeTool == SketchDrawTool::SelectAndDrag)
        {
            auto* sk = m_selection->activeSketch;
            auto& selVec = m_selection->sketchPreview.selectedSketchEntities;
            if (!m_boxSelectRemoveMode && !m_boxSelectAppendMode)
                selVec.clear();
            for (const auto& ent : sk->solver().entities())
            {
                if (ent.kind == MxGcs::SketchEntityKind::Point2D)
                {
                    const QVector3D wp = sk->sketchPlane().toWorld(sk->solver().getPoint2D(ent.id));
                    QPointF sp;
                    if (m_camera.worldToScreen(wp, physW, physH, sp, nullptr, MxBgfxContext::instance().homogeneousDepth())
                        && physRect.contains(sp.toPoint()))
                    {
                        auto it = std::find(selVec.begin(), selVec.end(), ent.id);
                        if (m_boxSelectRemoveMode)
                        {
                            if (it != selVec.end()) selVec.erase(it);
                        }
                        else if (it == selVec.end())
                        {
                            selVec.push_back(ent.id);
                        }
                    }
                }
            }
            MxBgfxContext::instance().requestFrame();
            return;
        }

        const std::vector<MxGeo::SmartPickHit> boxHits = MxBgfxContext::instance().pickInRect(
            *m_doc, m_camera, m_settings, m_pickFilter, physRect, physW, physH);

        const bool picking3DForPanel = (m_selection->hasActive3DPickReceiver && m_selection->hasActive3DPickReceiver());
        if (picking3DForPanel && !m_boxSelectRemoveMode)
        {
            for (const auto& h : boxHits)
            {
                if (h.isValid())
                    emit panelPickHitTriggered(h);
            }
            MxBgfxContext::instance().requestFrame();
            return;
        }

        if (m_boxSelectRemoveMode)
        {
            for (const auto& h : boxHits)
            {
                auto it = std::find(m_selection->selectedHits.begin(), m_selection->selectedHits.end(), h);
                if (it != m_selection->selectedHits.end())
                    m_selection->selectedHits.erase(it);
            }
        }
        else
        {
            if (!m_boxSelectAppendMode)
                m_selection->selectedHits.clear();
            for (const auto& h : boxHits)
            {
                if (std::find(m_selection->selectedHits.begin(), m_selection->selectedHits.end(), h)
                    == m_selection->selectedHits.end())
                {
                    m_selection->selectedHits.push_back(h);
                }
            }
        }
        emit selectionChanged();
        MxBgfxContext::instance().requestFrame();
    }

    MxGeo::BBox3D MxBgfxViewport::computeEffectiveSceneBounds() const
    {
        MxGeo::BBox3D box = m_doc ? m_doc->computeSceneWorldBounds(m_settings.explosionFactor) : MxGeo::BBox3D{};
        if (m_selection && m_selection->allSketches)
        {
            for (const auto& skPtr : *m_selection->allSketches)
            {
                if (skPtr && (skPtr->isVisible() || skPtr->isActiveInViewport()))
                {
                    const MxGeo::BBox3D skBox = skPtr->computeWorldBounds();
                    if (skBox.isValid())
                        box.expandBox(skBox, QMatrix4x4());
                }
            }
        }
        // 后处理动画位姿、弹性变形网格、三维多体符号与质心轨迹一并纳入适应窗口包围盒，防止运动大位移构件出画
        if (m_selection && m_selection->postState)
        {
            const auto& ps = *m_selection->postState;
            if (ps.postAnimationActive && m_doc)
            {
                if (ps.playbackBounds.isValid()) box.expandBox(ps.playbackBounds,QMatrix4x4());
                for (const auto& kv : ps.postNodeWorldMatrices)
                {
                    const auto* nd = m_doc->node(kv.first);
                    const auto* pr = (nd && !nd->isSubAssembly) ? m_doc->prototype(nd->protoId) : nullptr;
                    if (pr && pr->localBounds.isValid())
                        box.expandBox(pr->localBounds, kv.second);
                }
            }
            for (const auto& db : ps.deformedFlexBatches)
            {
                const std::size_t stride = std::max<std::size_t>(1, db.solidTris.size() / 240);
                for (std::size_t i = 0; i < db.solidTris.size(); i += stride)
                    box.expand(QVector3D(db.solidTris[i].px, db.solidTris[i].py, db.solidTris[i].pz));
            }
            const MxGeo::BBox3D geomAnchorBox = box;
            auto expandAuxPt = [&](const QVector3D& pt) {
                if (!geomAnchorBox.isValid() ||
                    (pt - geomAnchorBox.center()).length() <= std::max(500.0f, geomAnchorBox.diagonal() * 2.5f))
                {
                    box.expand(pt);
                }
            };
            if (ps.showMultibodySymbols)
            {
                for (const auto& jg : ps.jointGlyphs)
                {
                    const QVector3D r(jg.scaleMm, jg.scaleMm, jg.scaleMm);
                    expandAuxPt(jg.originWorld - r);
                    expandAuxPt(jg.originWorld + r);
                }
                for (const auto& sp : ps.springs)
                {
                    expandAuxPt(sp.endAWorld);
                    expandAuxPt(sp.endBWorld);
                }
                for (const auto& sg : ps.spanGlyphs)
                {
                    expandAuxPt(sg.pointAWorld);
                    expandAuxPt(sg.pointBWorld);
                }
                for (const auto& fv : ps.forceVectors)
                {
                    expandAuxPt(fv.originWorld);
                    expandAuxPt(fv.originWorld + fv.directionWorld * fv.lengthMm);
                }
            }
            for (const auto& tr : ps.trajectories)
            {
                for (const QVector3D& pt : tr.points)
                    expandAuxPt(pt);
            }
        }
        if (m_doc)
        {
            for (const auto& d : m_doc->datums())
            {
                if (!d.visible)
                    continue;
                const float r = std::max({d.halfWidthMm, d.halfHeightMm, 24.0f});
                const QVector3D rv(r, r, r);
                box.expand(d.originWorld - rv);
                box.expand(d.originWorld + rv);
            }
        }
        if (m_selection)
        {
            for (const auto& s : m_selection->modelSymbols)
                if (!m_selection->symbolPreviewed(s)) box.expandBox(s.bounds, s.pose);
            if (m_selection->featurePreview.active && !m_selection->featurePreview.solidTris.empty())
            {
                const std::size_t step = std::max<std::size_t>(1, m_selection->featurePreview.solidTris.size() / 64);
                for (std::size_t vi = 0; vi < m_selection->featurePreview.solidTris.size(); vi += step)
                {
                    const auto& v = m_selection->featurePreview.solidTris[vi];
                    box.expand(QVector3D(v.px, v.py, v.pz));
                }
            }
            for (const auto& pm : m_selection->transientPointMarkers)
                box.expand(pm.worldPos);
            if (m_selection->hasActivePickerPoint)
                box.expand(m_selection->activePickerPointWorld);
            for (const auto& dm : m_selection->transientDirectionMarkers)
            {
                box.expand(dm.worldStart);
                box.expand(dm.worldEnd);
            }
        }
        return box;
    }

    int MxBgfxViewport::pickFinishedSketchAtRay(const QVector3D& rayO, const QVector3D& rayD, float tolMm) const
    {
        if (!m_selection || !m_selection->allSketches)
            return -1;
        if (m_selection->activeSketch && m_selection->activeSketch->isActiveInViewport())
            return -1;

        int bestIdx = -1;
        float bestTol = tolMm;
        for (int si = 0; si < static_cast<int>(m_selection->allSketches->size()); ++si)
        {
            const auto* sk = (*m_selection->allSketches)[static_cast<std::size_t>(si)].get();
            if (!sk || sk->isActiveInViewport() || !sk->isVisible() || sk->solver().entities().empty())
                continue;
            if (sk->pickNearestSketchEntity(rayO, rayD, bestTol) != 0)
            {
                bestIdx = si;
                // 若存在多个草图，继续用收紧容差优选更贴近光标的草图曲线
                bestTol = std::max(0.8f, bestTol * 0.85f);
            }
        }
        return bestIdx;
    }

    void MxBgfxViewport::invalidateZoomAnchor()
    {
        m_hasZoomAnchorWorldPt = false;
        m_lastZoomCursorPos    = QPoint(-9999, -9999);
    }

    bool MxBgfxViewport::resolveZoomWorldAnchor(const QPoint& logicalPos, QVector3D& outWorldPt)
    {
        if ((logicalPos - m_lastZoomCursorPos).manhattanLength() <= 6 && m_hasZoomAnchorWorldPt)
        {
            outWorldPt = m_zoomAnchorWorldPt;
            return true;
        }
        m_lastZoomCursorPos = logicalPos;

        if (m_selection && m_selection->hoveredHit.isValid()
            && (logicalPos - m_lastPickPos).manhattanLength() <= 16)
        {
            m_zoomAnchorWorldPt    = m_selection->hoveredHit.worldHitPoint;
            m_hasZoomAnchorWorldPt = true;
            outWorldPt             = m_zoomAnchorWorldPt;
            return true;
        }

        if (m_doc && MxBgfxContext::instance().isInitialized() && rect().contains(logicalPos))
        {
            const qreal dpr = std::max(devicePixelRatioF(), 1.0);
            const int physW = std::max(static_cast<int>(std::lround(width()  * dpr)), 16);
            const int physH = std::max(static_cast<int>(std::lround(height() * dpr)), 16);
            const int px    = static_cast<int>(std::lround(logicalPos.x() * dpr));
            const int py    = static_cast<int>(std::lround(logicalPos.y() * dpr));
            const MxGeo::SmartPickHit hit = MxBgfxContext::instance().pickAtPixel(
                *m_doc, m_camera, m_settings, PickFilterMode::SmartAll, px, py, physW, physH);
            if (hit.isValid())
            {
                m_zoomAnchorWorldPt    = hit.worldHitPoint;
                m_hasZoomAnchorWorldPt = true;
                outWorldPt             = m_zoomAnchorWorldPt;
                return true;
            }
        }

        m_hasZoomAnchorWorldPt = false;
        return false;
    }

    void MxBgfxViewport::fitAll()
    {
        cancelCameraAnimation();
        invalidateZoomAnchor();
        const MxGeo::BBox3D box = computeEffectiveSceneBounds();
        if (box.isValid())
        {
            m_camera.setSceneBounds(box);
            m_camera.fitBounds(box);
        }
        else
        {
            const MxGeo::BBox3D docBox = m_doc ? m_doc->computeSceneWorldBounds(m_settings.explosionFactor) : MxGeo::BBox3D{};
            if (docBox.isValid())
            {
                m_camera.setSceneBounds(docBox);
                m_camera.fitBounds(docBox);
            }
            else
            {
                MxGeo::BBox3D emptyWorkspaceBox;
                emptyWorkspaceBox.expand(QVector3D(-90.0f, -90.0f, -70.0f));
                emptyWorkspaceBox.expand(QVector3D( 90.0f,  90.0f,  70.0f));
                m_camera.setSceneBounds(emptyWorkspaceBox);
                m_camera.fitBounds(emptyWorkspaceBox);
            }
        }
        emit cameraChanged();
        MxBgfxContext::instance().requestFrame();
    }

    void MxBgfxViewport::setStandardView(StandardView view)
    {
        cancelCameraAnimation();
        invalidateZoomAnchor();
        const MxGeo::BBox3D box = computeEffectiveSceneBounds();
        if (box.isValid())
        {
            m_camera.setSceneBounds(box);
            m_camera.setStandardView(view, &box);
        }
        else if (m_doc)
        {
            const MxGeo::BBox3D docBox = m_doc->computeSceneWorldBounds(m_settings.explosionFactor);
            m_camera.setSceneBounds(docBox);
            m_camera.setStandardView(view, &docBox);
        }
        else
        {
            m_camera.setStandardView(view, nullptr);
        }
        emit cameraChanged();
        MxBgfxContext::instance().requestFrame();
    }

    void MxBgfxViewport::alignCameraToPlane(const QVector3D& origin,
                                            const QVector3D& xAxis,
                                            const QVector3D& yAxis,
                                            const QVector3D& normal)
    {
        cancelCameraAnimation();
        invalidateZoomAnchor();
        const QVector3D u = xAxis.normalized();
        const QVector3D v = yAxis.normalized();
        const QVector3D n = normal.normalized();
        m_camera.setTarget(origin);
        m_camera.setOrientation(QQuaternion::fromAxes(u, v, n));
        emit cameraChanged();
        MxBgfxContext::instance().requestFrame();
    }

    MxBgfxViewport::CameraPoseSnapshot MxBgfxViewport::captureCameraPose() const
    {
        CameraPoseSnapshot snap;
        snap.target          = m_camera.target();
        snap.orientation     = m_camera.orientation().normalized();
        snap.distance        = m_camera.distance();
        snap.orthoHalfHeight = m_camera.orthoHalfHeight();
        snap.orthographic    = m_camera.isOrthographic();
        snap.valid           = true;
        return snap;
    }

    void MxBgfxViewport::cancelCameraAnimation()
    {
        if (m_camAnimTimer.isActive())
            m_camAnimTimer.stop();
        m_camAnimActive = false;
    }

    void MxBgfxViewport::animateCameraToPose(const CameraPoseSnapshot& dstPose, int durationMs)
    {
        if (!dstPose.valid)
            return;
        cancelCameraAnimation();
        invalidateZoomAnchor();

        m_camAnimStart = captureCameraPose();
        m_camAnimEnd   = dstPose;
        m_camAnimEnd.orientation.normalize();
        // 保证四元数球面插值走最短圆弧路径，防止 360° 翻转
        if (QQuaternion::dotProduct(m_camAnimStart.orientation, m_camAnimEnd.orientation) < 0.0f)
            m_camAnimEnd.orientation = -m_camAnimEnd.orientation;

        if (durationMs <= 0)
        {
            m_camera.setOrthographic(m_camAnimEnd.orthographic);
            m_camera.setTarget(m_camAnimEnd.target);
            m_camera.setOrientation(m_camAnimEnd.orientation);
            if (m_camAnimEnd.orthographic)
                m_camera.setOrthoHalfHeight(m_camAnimEnd.orthoHalfHeight);
            else
                m_camera.setDistance(m_camAnimEnd.distance);
            emit cameraChanged();
            MxBgfxContext::instance().requestFrame();
            return;
        }

        m_camAnimDurationMs = std::clamp(durationMs, 80, 3000);
        m_camAnimActive = true;
        m_camAnimClock.restart();
        m_camAnimTimer.start();
        MxBgfxContext::instance().requestFrame();
    }

    void MxBgfxViewport::animateCameraToFocusBox(const MxGeo::BBox3D& focusBox,
                                                 const QVector3D& preferredViewDir,
                                                 float marginScale,
                                                 int durationMs)
    {
        if (!focusBox.isValid())
            return;

        // 从目标指向相机的观察方向（局部 +Z 轴）；若未指定或退化则沿用当前视线方向
        QVector3D backDir = preferredViewDir;
        if (backDir.lengthSquared() < 1.0e-6f)
            backDir = -m_camera.forwardDir();
        backDir.normalize();

        QVector3D worldUp(0.0f, 0.0f, 1.0f);
        if (std::abs(QVector3D::dotProduct(backDir, worldUp)) > 0.96f)
            worldUp = QVector3D(0.0f, 1.0f, 0.0f);
        QVector3D xAxis = QVector3D::crossProduct(worldUp, backDir);
        if (xAxis.lengthSquared() < 1.0e-8f)
            xAxis = QVector3D(1.0f, 0.0f, 0.0f);
        xAxis.normalize();
        const QVector3D yAxis = QVector3D::crossProduct(backDir, xAxis).normalized();

        const float boxRadius = std::max(focusBox.diagonal() * 0.5f, 4.0f);
        const float halfH = std::max(boxRadius * std::clamp(marginScale, 1.05f, 4.0f), 6.0f);
        constexpr float kTanHalfFov = 0.3249197f; // tan(36deg / 2)

        CameraPoseSnapshot dst;
        dst.target          = focusBox.center();
        dst.orientation     = QQuaternion::fromAxes(xAxis, yAxis, backDir).normalized();
        dst.orthoHalfHeight = halfH;
        dst.distance        = std::clamp(halfH / kTanHalfFov, 12.0f, 1.0e7f);
        dst.orthographic    = m_camera.isOrthographic();
        dst.valid           = true;

        animateCameraToPose(dst, durationMs);
    }

    void MxBgfxViewport::stepCameraAnimation()
    {
        if (!m_camAnimActive)
            return;
        const float rawT = static_cast<float>(m_camAnimClock.elapsed()) / static_cast<float>(std::max(1, m_camAnimDurationMs));
        const float t = std::clamp(rawT, 0.0f, 1.0f);
        const float s = t * t * (3.0f - 2.0f * t);

        const QVector3D curTarget = m_camAnimStart.target * (1.0f - s) + m_camAnimEnd.target * s;
        const QQuaternion curOri  = QQuaternion::slerp(m_camAnimStart.orientation, m_camAnimEnd.orientation, s).normalized();
        const float startH = std::max(m_camAnimStart.orthoHalfHeight, 0.01f);
        const float endH   = std::max(m_camAnimEnd.orthoHalfHeight,   0.01f);
        const float curH   = startH * std::pow(endH / startH, s);
        const float startD = std::max(m_camAnimStart.distance, 0.03f);
        const float endD   = std::max(m_camAnimEnd.distance,   0.03f);
        const float curD   = startD * std::pow(endD / startD, s);

        m_camera.setTarget(curTarget);
        m_camera.setOrientation(curOri);
        if (m_camera.isOrthographic())
            m_camera.setOrthoHalfHeight(curH);
        else
            m_camera.setDistance(curD);

        if (t >= 1.0f)
        {
            m_camAnimActive = false;
            m_camAnimTimer.stop();
        }
        emit cameraChanged();
        MxBgfxContext::instance().requestFrame();
    }

    void MxBgfxViewport::setSketchDrawTool(SketchDrawTool tool)
    {
        if (!m_selection)
            return;
        hideDynamicInputHud();
        if (m_selection->sketchPreview.activeTool != tool)
            m_selection->sketchPreview.resetToolLocks();
        m_selection->sketchPreview.activeTool = tool;
        m_selection->sketchPreview.resetStroke();
        if (tool != SketchDrawTool::SelectAndDrag)
            setCursor(Qt::CrossCursor);
        else
            unsetCursor();
        emit sketchToolChanged(tool);
        MxBgfxContext::instance().requestFrame();
    }

    SketchDrawTool MxBgfxViewport::sketchDrawTool() const
    {
        return m_selection ? m_selection->sketchPreview.activeTool : SketchDrawTool::SelectAndDrag;
    }

    void MxBgfxViewport::cancelActiveSketchStroke()
    {
        if (!m_selection)
            return;
        auto& pv = m_selection->sketchPreview;
        if (pv.stepIndex > 0 || !pv.waypointsUv.empty() || !pv.waypoints3D.empty())
        {
            pv.resetStroke();
            emit sketchStatusMessage(QStringLiteral("已取消当前绘制笔画，可继续点击起点绘制，再次右键或按 Esc 退出绘图工具"));
        }
        else if (pv.activeTool != SketchDrawTool::SelectAndDrag)
        {
            pv.activeTool = SketchDrawTool::SelectAndDrag;
            unsetCursor();
            emit sketchToolChanged(pv.activeTool);
            emit sketchStatusMessage(QStringLiteral("已返回草图选择与控制点拖拽模式"));
        }
        MxBgfxContext::instance().requestFrame();
    }

    bool MxBgfxViewport::computeSketchCursorTarget(const QPoint& logicalPos,
                                                   QVector2D& outUv,
                                                   QVector3D& outWorld3D,
                                                   bool& outSnapped,
                                                   int& outOrthoAxis) const
    {
        outSnapped = false;
        outOrthoAxis = -1;
        if (!m_selection || !m_selection->activeSketch || !m_selection->activeSketch->isActiveInViewport())
            return false;

        const auto* sk = m_selection->activeSketch;
        const auto& pv = m_selection->sketchPreview;

        const qreal dpr = std::max(devicePixelRatioF(), 1.0);
        const int physW = std::max(static_cast<int>(std::lround(width()  * dpr)), 16);
        const int physH = std::max(static_cast<int>(std::lround(height() * dpr)), 16);
        const float px  = static_cast<float>(logicalPos.x() * dpr);
        const float py  = static_cast<float>(logicalPos.y() * dpr);

        QVector3D rayO, rayD;
        m_camera.screenRay(px, py, physW, physH, rayO, rayD, MxBgfxContext::instance().homogeneousDepth());
        const float snapTolMm = std::clamp(m_camera.worldUnitsPerPixel(physH) * 11.0f, 1.2f, 12.0f);

        if (!sk->is3DSketch())
        {
            if (!sk->sketchPlane().intersectRay(rayO, rayD, outUv, &outWorld3D))
                return false;

            // 1. 智能捕捉（原点 / 端点 / 圆心 / 中点 / 象限点 / 曲线交点）
            const MxSketch::SketchSnapResult snap = sk->snapCursor2D(outUv, snapTolMm);
            if (snap.snapped)
            {
                outUv = snap.uv;
                outSnapped = true;
                m_selection->sketchPreview.snapLabel = snap.snapLabel;
            }
            else
            {
                m_selection->sketchPreview.snapLabel.clear();
            }

            // 2. 绘制直线或连续轮廓直线段时，若未磁吸特征点，在 4° 倾角内自动吸附水平/竖直正交方向
            const bool isLineStroke = (pv.activeTool == SketchDrawTool::DrawLine)
                || (pv.activeTool == SketchDrawTool::DrawProfile && !pv.profileArcMode)
                || (pv.activeTool == SketchDrawTool::DrawSlot && pv.stepIndex == 1);
            if (!outSnapped && isLineStroke && pv.stepIndex >= 1)
            {
                const QVector2D delta = outUv - pv.anchor0Uv;
                const float len = delta.length();
                if (len > snapTolMm * 0.6f)
                {
                    if (std::abs(delta.y()) < std::min(snapTolMm * 0.75f, std::abs(delta.x()) * 0.08f))
                    {
                        outUv.setY(pv.anchor0Uv.y());
                        outOrthoAxis = 0; // 水平吸附
                    }
                    else if (std::abs(delta.x()) < std::min(snapTolMm * 0.75f, std::abs(delta.y()) * 0.08f))
                    {
                        outUv.setX(pv.anchor0Uv.x());
                        outOrthoAxis = 1; // 竖直吸附
                    }
                }
            }
            outWorld3D = sk->sketchPlane().toWorld(outUv);
            return true;
        }
        else
        {
            // 三维空间草图：投射到过上一控制点（或世界原点）的当前正交构造引导平面 (XY / XZ / YZ)
            const QVector3D refOrigin = pv.waypoints3D.empty() ? QVector3D(0.0f, 0.0f, 0.0f) : pv.waypoints3D.back();
            QVector3D planeN(0.0f, 0.0f, 1.0f);
            if (sk->active3DGuidePlane() == 1)      planeN = QVector3D(0.0f, 1.0f, 0.0f);
            else if (sk->active3DGuidePlane() == 2) planeN = QVector3D(1.0f, 0.0f, 0.0f);
            if (std::abs(QVector3D::dotProduct(rayD, planeN)) < 0.08f)
                planeN = m_camera.forwardDir();

            const float denom = QVector3D::dotProduct(rayD, planeN);
            if (std::abs(denom) < 1.0e-5f)
                return false;
            const float t = QVector3D::dotProduct(refOrigin - rayO, planeN) / denom;
            if (t < 0.0f)
                return false;
            outWorld3D = rayO + rayD * t;

            const MxGcs::EntityId hitPt3 = sk->pickNearestSketchPoint(rayO, rayD, snapTolMm);
            if (hitPt3 != 0)
            {
                outWorld3D = sk->solver().getPoint3D(hitPt3);
                outSnapped = true;
            }
            outUv = QVector2D(outWorld3D.x(), outWorld3D.y());
            return true;
        }
    }

    bool MxBgfxViewport::commitActiveSketchSecondPoint(const QVector2D& targetUv,
                                                       const QVector3D& targetWorld3D,
                                                       int orthoAxis)
    {
        if (!m_selection || !m_selection->activeSketch || !m_selection->activeSketch->isActiveInViewport())
            return false;

        auto* sk = m_selection->activeSketch;
        auto& pv = m_selection->sketchPreview;
        (void)targetWorld3D;

        if (!sk->is3DSketch())
        {
            const bool asConstr = pv.drawAsConstruction;

            if (pv.activeTool == SketchDrawTool::DrawProfile && pv.stepIndex >= 1)
            {
                if ((targetUv - pv.anchor0Uv).length() < 0.15f)
                    return false;
                if (pv.waypointsUv.empty())
                    pv.waypointsUv.push_back(pv.anchor0Uv);

                if (!pv.profileArcMode)
                {
                    const MxGcs::EntityId lid = sk->addLineSegment2D(
                        pv.anchor0Uv.x(), pv.anchor0Uv.y(), targetUv.x(), targetUv.y(), asConstr);
                    if (orthoAxis == 0)      sk->solver().addHorizontal2D(lid);
                    else if (orthoAxis == 1) sk->solver().addVertical2D(lid);
                    pv.prevTangentDir = (targetUv - pv.anchor0Uv).normalized();
                    pv.hasPrevTangent = true;
                }
                else
                {
                    const QVector2D t0 = pv.hasPrevTangent ? pv.prevTangentDir : QVector2D(1.0f, 0.0f);
                    const MxGcs::EntityId aid = sk->addTangentArcFromEndpoint2D(pv.anchor0Uv, t0, targetUv, asConstr);
                    if (aid != 0)
                    {
                        if (const auto* ae = sk->solver().entity(aid); ae && !ae->subEntities.empty())
                        {
                            const QVector2D ctr = sk->solver().getPoint2D(ae->subEntities[0]);
                            const QVector2D rEnd = (targetUv - ctr).normalized();
                            const QVector2D r0 = (pv.anchor0Uv - ctr);
                            const bool ccw = (r0.x() * t0.y() - r0.y() * t0.x()) >= 0.0f;
                            pv.prevTangentDir = ccw ? QVector2D(-rEnd.y(), rEnd.x()) : QVector2D(rEnd.y(), -rEnd.x());
                            pv.hasPrevTangent = true;
                        }
                    }
                    pv.profileArcMode = false;
                }
                sk->solveAndDiagnose();
                pv.waypointsUv.push_back(targetUv);
                // 若闭合回到轮廓首点，自动结束本条闭合轮廓链，方便立即绘制下一轮廓
                if (pv.waypointsUv.size() >= 3 && (targetUv - pv.waypointsUv.front()).length() < 0.8f)
                {
                    pv.resetStroke();
                    emit sketchStatusMessage(QStringLiteral("连续轮廓线已自动闭合且封闭区域已着色，可继续点击绘制新轮廓"));
                }
                else
                {
                    pv.anchor0Uv = targetUv;
                    pv.stepIndex = 1;
                }
                emit sketchModified();
                return true;
            }
            if (pv.activeTool == SketchDrawTool::DrawLine && pv.stepIndex >= 1)
            {
                if ((targetUv - pv.anchor0Uv).length() < 0.15f)
                    return false;
                const MxGcs::EntityId lid = sk->addLineSegment2D(
                    pv.anchor0Uv.x(), pv.anchor0Uv.y(), targetUv.x(), targetUv.y(), asConstr);
                if (orthoAxis == 0)
                    sk->solver().addHorizontal2D(lid);
                else if (orthoAxis == 1)
                    sk->solver().addVertical2D(lid);
                if (!asConstr && sk->autoDimensionOnCreate())
                    sk->attachLineLengthDimension2D(lid, orthoAxis, true);
                sk->solveAndDiagnose();
                pv.anchor0Uv = targetUv;
                pv.stepIndex = 1;
                emit sketchModified();
                return true;
            }
            if (pv.activeTool == SketchDrawTool::DrawRectangle && pv.stepIndex >= 1)
            {
                const float w = std::abs(targetUv.x() - pv.anchor0Uv.x());
                const float h = std::abs(targetUv.y() - pv.anchor0Uv.y());
                if (w < 0.15f || h < 0.15f)
                    return false;
                const double uMin = std::min(pv.anchor0Uv.x(), targetUv.x());
                const double vMin = std::min(pv.anchor0Uv.y(), targetUv.y());
                const double uMax = std::max(pv.anchor0Uv.x(), targetUv.x());
                const double vMax = std::max(pv.anchor0Uv.y(), targetUv.y());
                const auto rect = sk->addRectangle2D(uMin, vMin, uMax, vMax, false, asConstr);
                if (!asConstr && sk->autoDimensionOnCreate())
                    sk->attachRectangleDimensions2D(rect, uMax - uMin, vMax - vMin, true);
                sk->solveAndDiagnose();
                pv.resetStroke();
                emit sketchModified();
                return true;
            }
            if (pv.activeTool == SketchDrawTool::DrawCenterRect && pv.stepIndex >= 1)
            {
                const double w = 2.0 * std::abs(targetUv.x() - pv.anchor0Uv.x());
                const double h = 2.0 * std::abs(targetUv.y() - pv.anchor0Uv.y());
                if (w < 0.2 || h < 0.2)
                    return false;
                const auto rect = sk->addCenterRectangle2D(pv.anchor0Uv.x(), pv.anchor0Uv.y(), w, h, asConstr);
                if (!asConstr && sk->autoDimensionOnCreate())
                    sk->attachRectangleDimensions2D(rect, w, h, true);
                sk->solveAndDiagnose();
                pv.resetStroke();
                emit sketchModified();
                return true;
            }
            if (pv.activeTool == SketchDrawTool::DrawCircle && pv.stepIndex >= 1)
            {
                const double radius = static_cast<double>((targetUv - pv.anchor0Uv).length());
                if (radius < 0.15)
                    return false;
                const MxGcs::EntityId cid = sk->addCircle2D(pv.anchor0Uv.x(), pv.anchor0Uv.y(), radius, asConstr);
                if (!asConstr && sk->autoDimensionOnCreate())
                    sk->attachCircleDimension2D(cid, pv.circleInputAsDiameter, true);
                sk->solveAndDiagnose();
                pv.resetStroke();
                emit sketchModified();
                return true;
            }
            if (pv.activeTool == SketchDrawTool::DrawPolygon && pv.stepIndex >= 1)
            {
                const QVector2D d = targetUv - pv.anchor0Uv;
                const double radius = static_cast<double>(d.length());
                if (radius < 0.3)
                    return false;
                sk->addRegularPolygon2D(pv.anchor0Uv, radius, pv.polygonSides, std::atan2(d.y(), d.x()), true, asConstr);
                sk->solveAndDiagnose();
                pv.resetStroke();
                emit sketchModified();
                return true;
            }
            if (pv.activeTool == SketchDrawTool::Draw3PtCircle || pv.activeTool == SketchDrawTool::Draw3PtArc)
            {
                if (pv.stepIndex == 1)
                {
                    if ((targetUv - pv.anchor0Uv).length() < 0.2f)
                        return false;
                    pv.anchor1Uv = targetUv;
                    pv.stepIndex = 2;
                    MxBgfxContext::instance().requestFrame();
                    return true;
                }
                if (pv.stepIndex == 2)
                {
                    const MxGcs::EntityId cid = (pv.activeTool == SketchDrawTool::Draw3PtCircle)
                        ? sk->addCircleBy3Points2D(pv.anchor0Uv, pv.anchor1Uv, targetUv, asConstr)
                        : sk->addArcBy3Points2D(pv.anchor0Uv, pv.anchor1Uv, targetUv, asConstr);
                    if (cid == 0)
                        return false;
                    if (!asConstr && sk->autoDimensionOnCreate())
                        sk->attachCircleDimension2D(cid, pv.activeTool == SketchDrawTool::Draw3PtCircle, true);
                    sk->solveAndDiagnose();
                    pv.resetStroke();
                    emit sketchModified();
                    return true;
                }
            }
            if (pv.activeTool == SketchDrawTool::DrawSlot)
            {
                if (pv.stepIndex == 1)
                {
                    if ((targetUv - pv.anchor0Uv).length() < 0.4f)
                        return false;
                    pv.anchor1Uv = targetUv;
                    pv.stepIndex = 2;
                    MxBgfxContext::instance().requestFrame();
                    return true;
                }
                if (pv.stepIndex == 2)
                {
                    const QVector2D ax = pv.anchor1Uv - pv.anchor0Uv;
                    if (ax.length() < 0.4f)
                        return false;
                    const QVector2D dir = ax.normalized();
                    const QVector2D nrm(-dir.y(), dir.x());
                    const double width = std::max(2.0, 2.0 * std::abs(double(QVector2D::dotProduct(targetUv - pv.anchor1Uv, nrm))));
                    const auto slot = sk->addStraightSlot2D(pv.anchor0Uv, pv.anchor1Uv, width, asConstr);
                    if (!asConstr && sk->autoDimensionOnCreate())
                        sk->attachSlotDimensions2D(slot, double(ax.length()), width, true);
                    sk->solveAndDiagnose();
                    pv.resetStroke();
                    emit sketchModified();
                    return true;
                }
            }
            if (pv.activeTool == SketchDrawTool::DrawEllipse)
            {
                if (pv.stepIndex == 1)
                {
                    if ((targetUv - pv.anchor0Uv).length() < 0.4f)
                        return false;
                    pv.anchor1Uv = targetUv;
                    pv.stepIndex = 2;
                    MxBgfxContext::instance().requestFrame();
                    return true;
                }
                if (pv.stepIndex == 2)
                {
                    const QVector2D majVec = pv.anchor1Uv - pv.anchor0Uv;
                    const double a = majVec.length();
                    if (a < 0.4)
                        return false;
                    const QVector2D uMaj = majVec.normalized();
                    const QVector2D uMin(-uMaj.y(), uMaj.x());
                    const double b = std::clamp(std::abs(double(QVector2D::dotProduct(targetUv - pv.anchor0Uv, uMin))), 0.3, a);
                    sk->addEllipse2D(pv.anchor0Uv, a, b, std::atan2(uMaj.y(), uMaj.x()), asConstr);
                    sk->solveAndDiagnose();
                    pv.resetStroke();
                    emit sketchModified();
                    return true;
                }
            }
            if (pv.activeTool == SketchDrawTool::DrawCenterArc)
            {
                if (pv.stepIndex == 1)
                {
                    if ((targetUv - pv.anchor0Uv).length() < 0.15f)
                        return false;
                    pv.anchor1Uv = targetUv;
                    pv.stepIndex = 2;
                    MxBgfxContext::instance().requestFrame();
                    return true;
                }
                if (pv.stepIndex == 2)
                {
                    const QVector2D v0 = pv.anchor1Uv - pv.anchor0Uv;
                    const QVector2D v1 = targetUv - pv.anchor0Uv;
                    const double radius = static_cast<double>(v0.length());
                    if (radius < 0.15 || v1.lengthSquared() < 0.02f)
                        return false;
                    const double startDeg = std::atan2(v0.y(), v0.x()) * 180.0 / 3.14159265358979323846;
                    double endDeg = std::atan2(v1.y(), v1.x()) * 180.0 / 3.14159265358979323846;
                    while (endDeg <= startDeg + 1.0)
                        endDeg += 360.0;
                    const MxGcs::EntityId aid = sk->addArc2D(pv.anchor0Uv.x(), pv.anchor0Uv.y(), radius, startDeg, endDeg, asConstr);
                    if (!asConstr && sk->autoDimensionOnCreate())
                        sk->attachCircleDimension2D(aid, false, true);
                    sk->solveAndDiagnose();
                    pv.resetStroke();
                    emit sketchModified();
                    return true;
                }
            }
        }
        return false;
    }

    bool MxBgfxViewport::hitTestFeatureDirectionArrow(const QVector3D& rayO,
                                                      const QVector3D& rayD,
                                                      int physH) const
    {
        if (!m_selection)
            return false;
        const auto& fp = m_selection->featurePreview;
        if (!fp.active || !fp.showDirectionArrow || (!fp.onArrowDragged && !fp.onArrowClicked) || fp.arrowDirection.lengthSquared() < 1.0e-6f)
            return false;

        const float wpp = std::max(m_camera.worldUnitsPerPixel(physH), 1.0e-4f);
        const float len = std::max(fp.arrowLengthMm, wpp * 46.0f);
        const QVector3D a = fp.arrowOrigin;
        const QVector3D b = a + fp.arrowDirection.normalized() * len;

        const QVector3D u = rayD.normalized();
        const QVector3D v = b - a;
        const QVector3D w = rayO - a;
        const float aDot = QVector3D::dotProduct(u, u);
        const float bDot = QVector3D::dotProduct(u, v);
        const float cDot = QVector3D::dotProduct(v, v);
        const float dDot = QVector3D::dotProduct(u, w);
        const float eDot = QVector3D::dotProduct(v, w);
        const float denom = aDot * cDot - bDot * bDot;
        float sc = 0.0f, tc = 0.0f;
        if (cDot > 1.0e-8f && denom > 1.0e-7f)
        {
            tc = std::clamp((aDot * eDot - bDot * dDot) / denom, 0.0f, 1.0f);
            sc = std::max(0.0f, (bDot * tc - dDot) / std::max(aDot, 1.0e-9f));
        }
        const float dist = (w + u * sc - v * tc).length();
        return dist <= std::max(wpp * 15.0f, len * 0.14f);
    }

    float MxBgfxViewport::projectRayOntoAxisParam(const QVector3D& rayO,
                                                  const QVector3D& rayD,
                                                  const QVector3D& axisOrigin,
                                                  const QVector3D& axisDir) const
    {
        const QVector3D u = axisDir.normalized();
        const QVector3D v = rayD.normalized();
        const QVector3D w0 = axisOrigin - rayO;
        const float b = QVector3D::dotProduct(u, v);
        const float d = QVector3D::dotProduct(u, w0);
        const float e = QVector3D::dotProduct(v, w0);
        const float denom = 1.0f - b * b;
        if (std::abs(denom) < 1.0e-5f)
            return 0.0f;
        return (b * e - d) / denom;
    }

    void MxBgfxViewport::ensureDynamicInputHud()
    {
        if (m_dynHudFrame)
            return;
        m_dynHudFrame = new QFrame(this, Qt::Tool | Qt::FramelessWindowHint);
        m_dynHudFrame->setAttribute(Qt::WA_ShowWithoutActivating, false);
        auto* lay = new QHBoxLayout(m_dynHudFrame);
        lay->setContentsMargins(8, 4, 8, 4);
        lay->setSpacing(6);
        m_dynHudLabel = new QLabel(m_dynHudFrame);
        m_dynHudEdit  = new QLineEdit(m_dynHudFrame);
        m_dynHudEdit->setFixedWidth(108);
        m_dynHudEdit->setFixedHeight(24);
        lay->addWidget(m_dynHudLabel);
        lay->addWidget(m_dynHudEdit);

        connect(m_dynHudEdit, &QLineEdit::returnPressed, this, [this] {
            commitDynamicInputHud();
        });
        m_dynHudEdit->installEventFilter(this);
    }

    void MxBgfxViewport::openDynamicSketchInputHud(const QString& promptPrefix,
                                                   const QString& initialText,
                                                   MxGcs::ConstraintId editCid,
                                                   bool editingFeatureHandle)
    {
        ensureDynamicInputHud();
        m_editingDimensionCid = editCid;
        m_editingFeatureHandle = editingFeatureHandle;
        if (m_selection)
            m_selection->sketchPreview.dynamicPopupActive = true;
        const bool isDark = (MxFunctions::UiPalette::theme() == MxFunctions::UiPalette::Theme::Dark);
        m_dynHudFrame->setStyleSheet(isDark
            ? QStringLiteral("QFrame{background:#1E293B;border:1.5px solid #38BDF8;border-radius:5px;}"
                             "QLabel{color:#7DD3FC;font-weight:600;font-size:12px;border:none;}"
                             "QLineEdit{background:#0F172A;color:#F8FAFC;border:1px solid #475569;border-radius:3px;padding:1px 6px;font-size:12px;font-weight:600;}")
            : QStringLiteral("QFrame{background:#FFFFFF;border:1.5px solid #0284C7;border-radius:5px;}"
                             "QLabel{color:#0369A1;font-weight:600;font-size:12px;border:none;}"
                             "QLineEdit{background:#F8FAFC;color:#0F172A;border:1px solid #94A3B8;border-radius:3px;padding:1px 6px;font-size:12px;font-weight:600;}"));
        m_dynHudLabel->setText(promptPrefix);
        m_dynHudEdit->setText(initialText);

        const QPoint basePos = rect().contains(m_lastMousePos) ? m_lastMousePos : QPoint(width() / 2, height() / 2);
        const QPoint globalPos = mapToGlobal(basePos + QPoint(18, 16));
        m_dynHudFrame->adjustSize();
        m_dynHudFrame->move(globalPos);
        m_dynHudFrame->show();
        m_dynHudFrame->raise();
        m_dynHudFrame->activateWindow();
        m_dynHudEdit->setFocus(Qt::PopupFocusReason);
        const bool selectAllOnOpen = (editCid != 0 || editingFeatureHandle);
        if (selectAllOnOpen)
            m_dynHudEdit->selectAll();
        else
            m_dynHudEdit->setCursorPosition(initialText.size());

        QTimer::singleShot(0, m_dynHudEdit, [this, selectAllOnOpen] {
            if (m_dynHudFrame && m_dynHudFrame->isVisible() && m_dynHudEdit)
            {
                m_dynHudFrame->activateWindow();
                m_dynHudEdit->setFocus(Qt::PopupFocusReason);
                if (selectAllOnOpen)
                    m_dynHudEdit->selectAll();
            }
        });
        MxBgfxContext::instance().requestFrame();
    }

    bool MxBgfxViewport::isDynamicInputHudVisible() const
    {
        return m_dynHudFrame != nullptr && m_dynHudFrame->isVisible() && m_dynHudEdit != nullptr;
    }

    bool MxBgfxViewport::routeKeyToDynamicInputHud(QKeyEvent* ev)
    {
        if (!ev || !isDynamicInputHudVisible())
            return false;

        if (ev->key() == Qt::Key_Escape)
        {
            hideDynamicInputHud();
            return true;
        }
        if (ev->key() == Qt::Key_Return || ev->key() == Qt::Key_Enter)
        {
            commitDynamicInputHud();
            return true;
        }
        if (ev->key() == Qt::Key_Tab)
        {
            if (!m_dynHudEdit->text().contains(QLatin1Char(',')))
            {
                m_dynHudEdit->setText(m_dynHudEdit->text() + QStringLiteral(", "));
                m_dynHudEdit->setCursorPosition(m_dynHudEdit->text().size());
            }
            m_dynHudFrame->activateWindow();
            m_dynHudEdit->setFocus(Qt::PopupFocusReason);
            return true;
        }

        const int k = ev->key();
        const QString txt = ev->text();
        const bool isEditNavKey = (k == Qt::Key_Backspace || k == Qt::Key_Delete ||
                                   k == Qt::Key_Left || k == Qt::Key_Right ||
                                   k == Qt::Key_Home || k == Qt::Key_End);
        const bool isCtrlEditShortcut = ((ev->modifiers() & Qt::ControlModifier) != 0) &&
                                        (k == Qt::Key_A || k == Qt::Key_C || k == Qt::Key_V || k == Qt::Key_X);
        const bool isPrintableInput = !(ev->modifiers() & (Qt::ControlModifier | Qt::AltModifier)) &&
                                      !txt.isEmpty() && txt[0].isPrint();
        if (isEditNavKey || isCtrlEditShortcut || isPrintableInput)
        {
            m_dynHudFrame->activateWindow();
            m_dynHudEdit->setFocus(Qt::PopupFocusReason);
            QCoreApplication::sendEvent(m_dynHudEdit, ev);
            return true;
        }
        return false;
    }

    void MxBgfxViewport::hideDynamicInputHud()
    {
        m_editingDimensionCid = 0;
        m_editingFeatureHandle = false;
        if (m_selection)
            m_selection->sketchPreview.dynamicPopupActive = false;
        if (m_dynHudFrame && m_dynHudFrame->isVisible())
        {
            m_dynHudFrame->hide();
            setFocus();
            MxBgfxContext::instance().requestFrame();
        }
    }

    void MxBgfxViewport::commitDynamicInputHud()
    {
        if (!m_dynHudFrame || !m_dynHudFrame->isVisible() || !m_selection)
        {
            hideDynamicInputHud();
            return;
        }
        const QString raw = m_dynHudEdit->text().trimmed();
        const MxGcs::ConstraintId editCid = m_editingDimensionCid;
        const bool edit3DHandle = m_editingFeatureHandle;
        hideDynamicInputHud();
        if (raw.isEmpty())
            return;

        // 0. 三维特征手柄胶丸原位精确改参
        if (edit3DHandle)
        {
            if(m_selection->featurePreview.active && m_selection->featurePreview.onDimensionEntered) {
                auto updateValue=m_selection->featurePreview.onDimensionEntered;
                updateValue(raw);
                return;
            }
            bool ok = false;
            const double val = raw.toDouble(&ok);
            if (ok && m_selection->featurePreview.active && m_selection->featurePreview.onArrowDragged)
            {
                m_selection->featurePreview.onArrowDragged(val, true);
                MxBgfxContext::instance().requestFrame();
            }
            return;
        }

        if (!m_selection->activeSketch)
            return;
        auto* sk = m_selection->activeSketch;
        auto& pv = m_selection->sketchPreview;

        // 1. 原位编辑已有画布尺寸约束（若原为自动预览尺寸则自动锁定转正为硬驱动尺寸！）
        if (editCid != 0)
        {
            bool ok = false;
            const double newVal = raw.toDouble(&ok);
            if (ok && newVal > 1.0e-4)
            {
                sk->solver().updateConstraintValue(editCid, newVal);
                sk->solveAndDiagnose();
                emit sketchModified();
                emit sketchStatusMessage(QStringLiteral("已锁定驱动尺寸 #%1 = %2").arg(editCid).arg(newVal, 0, 'f', 2));
                MxBgfxContext::instance().requestFrame();
            }
            return;
        }

        // 2. 绘图过程动态输入（支持未定圆心前直接输入直径/半径锁定印章，或已定首点后回车落点）
        const QStringList parts = raw.split(QLatin1Char(','), Qt::SkipEmptyParts);
        bool ok0 = false, ok1 = false;
        const double v0 = !parts.isEmpty() ? parts[0].trimmed().toDouble(&ok0) : 0.0;
        const double v1 = (parts.size() >= 2) ? parts[1].trimmed().toDouble(&ok1) : 0.0;
        if (!ok0 || sk->is3DSketch())
            return;

        if (pv.stepIndex == 0 && pv.activeTool == SketchDrawTool::DrawCircle && v0 > 0.1)
        {
            pv.hasLockedPrimary = true;
            pv.lockedPrimaryMm = v0;
            emit sketchStatusMessage(pv.circleInputAsDiameter
                ? QString::fromUtf8("已锁定圆直径 \xC3\x98 = %1 mm — 在画布左键点击圆心即可单点放置").arg(v0, 0, 'f', 2)
                : QStringLiteral("已锁定圆半径 R = %1 mm — 在画布左键点击圆心即可单点放置").arg(v0, 0, 'f', 2));
            MxBgfxContext::instance().requestFrame();
            return;
        }
        if (pv.stepIndex < 1)
            return;

        const bool asConstr = pv.drawAsConstruction;
        if ((pv.activeTool == SketchDrawTool::DrawLine || (pv.activeTool == SketchDrawTool::DrawProfile && !pv.profileArcMode)) && v0 > 0.1)
        {
            QVector2D dir = pv.hoverUv - pv.anchor0Uv;
            if (ok1)
            {
                const double rad = v1 * (3.14159265358979323846 / 180.0);
                dir = QVector2D(float(std::cos(rad)), float(std::sin(rad)));
            }
            else if (dir.lengthSquared() < 1.0e-5f)
            {
                dir = QVector2D(1.0f, 0.0f);
            }
            else
            {
                dir.normalize();
            }
            const QVector2D endUv = pv.anchor0Uv + dir * float(v0);
            const MxGcs::EntityId lid = sk->addLineSegment2D(pv.anchor0Uv.x(), pv.anchor0Uv.y(), endUv.x(), endUv.y(), asConstr);
            if (const auto* le = sk->solver().entity(lid); le && le->subEntities.size() >= 2)
            {
                if (!ok1 && pv.orthoLockAxis == 0)      sk->solver().addHorizontal2D(lid);
                else if (!ok1 && pv.orthoLockAxis == 1) sk->solver().addVertical2D(lid);
                sk->solver().addDistance(le->subEntities[0], le->subEntities[1], v0);
            }
            sk->solveAndDiagnose();
            pv.prevTangentDir = dir;
            pv.hasPrevTangent = true;
            pv.anchor0Uv = endUv;
            pv.stepIndex = 1;
            emit sketchModified();
        }
        else if ((pv.activeTool == SketchDrawTool::DrawCircle || pv.activeTool == SketchDrawTool::DrawPolygon) && v0 > 0.1)
        {
            if (pv.activeTool == SketchDrawTool::DrawCircle)
            {
                const double r = pv.circleInputAsDiameter ? (0.5 * v0) : v0;
                const MxGcs::EntityId cid = sk->addCircle2D(pv.anchor0Uv.x(), pv.anchor0Uv.y(), r, asConstr);
                sk->solver().addRadius(cid, v0, pv.circleInputAsDiameter, false);
            }
            else
            {
                const QVector2D d = pv.hoverUv - pv.anchor0Uv;
                sk->addRegularPolygon2D(pv.anchor0Uv, v0, pv.polygonSides, std::atan2(d.y(), d.x()), true, asConstr);
            }
            sk->solveAndDiagnose();
            pv.resetStroke();
            emit sketchModified();
        }
        else if ((pv.activeTool == SketchDrawTool::DrawRectangle || pv.activeTool == SketchDrawTool::DrawCenterRect) && v0 > 0.1)
        {
            const double w = v0;
            const double h = (ok1 && v1 > 0.1) ? v1 : std::max(0.5, double(std::abs(pv.hoverUv.y() - pv.anchor0Uv.y())) * ((pv.activeTool == SketchDrawTool::DrawCenterRect) ? 2.0 : 1.0));
            MxSketch::RectangleEntities rect;
            if (pv.activeTool == SketchDrawTool::DrawCenterRect)
            {
                rect = sk->addCenterRectangle2D(pv.anchor0Uv.x(), pv.anchor0Uv.y(), w, h, asConstr);
            }
            else
            {
                const double sx = (pv.hoverUv.x() >= pv.anchor0Uv.x()) ? 1.0 : -1.0;
                const double sy = (pv.hoverUv.y() >= pv.anchor0Uv.y()) ? 1.0 : -1.0;
                const double uMin = std::min(double(pv.anchor0Uv.x()), double(pv.anchor0Uv.x()) + sx * w);
                const double uMax = std::max(double(pv.anchor0Uv.x()), double(pv.anchor0Uv.x()) + sx * w);
                const double vMin = std::min(double(pv.anchor0Uv.y()), double(pv.anchor0Uv.y()) + sy * h);
                const double vMax = std::max(double(pv.anchor0Uv.y()), double(pv.anchor0Uv.y()) + sy * h);
                rect = sk->addRectangle2D(uMin, vMin, uMax, vMax, false, asConstr);
            }
            sk->solver().addDistance(rect.p0, rect.p1, w, 1);
            sk->solver().addDistance(rect.p1, rect.p2, h, 2);
            sk->solveAndDiagnose();
            pv.resetStroke();
            emit sketchModified();
        }
        else if (pv.activeTool == SketchDrawTool::DrawSlot && v0 > 0.1)
        {
            if (pv.stepIndex == 1)
            {
                QVector2D dir = pv.hoverUv - pv.anchor0Uv;
                dir = (dir.lengthSquared() > 1e-5f) ? dir.normalized() : QVector2D(1.0f, 0.0f);
                pv.anchor1Uv = pv.anchor0Uv + dir * float(v0);
                pv.stepIndex = 2;
            }
            else if (pv.stepIndex == 2)
            {
                sk->addStraightSlot2D(pv.anchor0Uv, pv.anchor1Uv, v0, asConstr);
                sk->solveAndDiagnose();
                pv.resetStroke();
                emit sketchModified();
            }
        }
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

    bool MxBgfxViewport::ensureSwapChainAndOitTargets()
    {
        if (!MxBgfxContext::instance().isInitialized())
            return false;

        const qreal dpr = std::max(devicePixelRatioF(), 1.0);
        const int physW = std::max(static_cast<int>(std::lround(width()  * dpr)), 16);
        const int physH = std::max(static_cast<int>(std::lround(height() * dpr)), 16);
        void* curHwnd = reinterpret_cast<void*>(winId());
        if (!curHwnd)
            return false;

        const bool hwndChanged = m_hwndDirty || (curHwnd != m_boundHwnd) || !bgfx::isValid(m_swapChainFb);
        const bool sizeChanged = (physW != m_fbWidth) || (physH != m_fbHeight) || !bgfx::isValid(m_oitFb);
        if (!hwndChanged && !sizeChanged)
            return false;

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
        return true;
    }

    bool MxBgfxViewport::syncSwapChainBeforeSubmit()
    {
        if (!m_doc || !MxBgfxContext::instance().isInitialized())
            return false;
        return ensureSwapChainAndOitTargets();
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

        const MxGeo::BBox3D effBounds = computeEffectiveSceneBounds();
        if (effBounds.isValid())
            m_camera.updateSceneBounds(effBounds);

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
        MxCamera snapCam = m_camera;
        const MxGeo::BBox3D effBounds = computeEffectiveSceneBounds();
        if (effBounds.isValid())
            snapCam.updateSceneBounds(effBounds);
        QImage img = MxBgfxContext::instance().renderOffscreenImage(
            *m_doc, snapCam, m_settings, *m_selection, physW, physH);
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
            // 仅在按下 Tab 穿透拾取时才惰性求交多层深度射线，消除常规鼠标移动每像素 CPU 全装配三角求交开销！
            m_depthLayersCache.clear();
            m_depthLayerCursor = 0;
        }

        const bool sameHover = (m_selection->hoveredHit == result)
            && ((m_selection->hoveredHit.snappedWorldCenter - result.snappedWorldCenter).lengthSquared() < 1.0e-4f);
        if (!sameHover)
        {
            m_selection->hoveredHit = result;
            emit hoverHitChanged(result,
                                 result.isValid() ? m_depthLayerCursor + 1 : 0,
                                 m_depthLayersCache.empty() ? (result.isValid() ? 1 : 0) : static_cast<int>(m_depthLayersCache.size()));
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
            if (m_dynHudFrame && m_dynHudFrame->isVisible())
            {
                if (ke->key() == Qt::Key_Escape)
                {
                    hideDynamicInputHud();
                    return true;
                }
                if (ke->key() == Qt::Key_Tab)
                {
                    if (!m_dynHudEdit->text().contains(QLatin1Char(',')))
                    {
                        m_dynHudEdit->setText(m_dynHudEdit->text() + QStringLiteral(", "));
                        m_dynHudEdit->setCursorPosition(m_dynHudEdit->text().size());
                    }
                    return true;
                }
            }
            if (ke->key() == Qt::Key_Tab)
            {
                if (m_selection && m_selection->activeSketch && m_selection->activeSketch->isActiveInViewport())
                {
                    if (!m_selection->activeSketch->is3DSketch()
                        && m_selection->sketchPreview.activeTool == SketchDrawTool::DrawCircle)
                    {
                        m_selection->sketchPreview.circleInputAsDiameter = !m_selection->sketchPreview.circleInputAsDiameter;
                        emit sketchStatusMessage(m_selection->sketchPreview.circleInputAsDiameter
                            ? QString::fromUtf8("画圆标尺模式已切换为：直径 \xC3\x98")
                            : QStringLiteral("画圆标尺模式已切换为：半径 R"));
                        MxBgfxContext::instance().requestFrame();
                        return true;
                    }
                    if (m_selection->activeSketch->is3DSketch())
                    {
                        m_selection->activeSketch->cycle3DGuidePlane();
                        static const char* kPlanes[3] = {"XY 平面", "XZ 平面", "YZ 平面"};
                        emit sketchStatusMessage(QStringLiteral("三维草图正交引导面已切换至：%1")
                            .arg(QString::fromUtf8(kPlanes[m_selection->activeSketch->active3DGuidePlane() % 3])));
                        MxBgfxContext::instance().requestFrame();
                        return true;
                    }
                }
                // 拦截 Tab 键用于多层外壳穿透拾取（禁止焦点跳出视口）
                const QPoint pos = mapFromGlobal(QCursor::pos());
                const QPoint targetPos = m_selection && m_selection->pickingAssemblyMate && rect().contains(m_lastPickPos)
                    ?m_lastPickPos:(rect().contains(pos) ? pos : QPoint(width() / 2, height() / 2));
                performSmartPickAt(targetPos, true);
                return true;
            }
        }
        return QWidget::event(ev);
    }

    bool MxBgfxViewport::eventFilter(QObject* watched, QEvent* ev)
    {
        if (watched == m_dynHudEdit && ev && ev->type() == QEvent::KeyPress)
        {
            auto* ke = static_cast<QKeyEvent*>(ev);
            if (ke->key() == Qt::Key_Escape)
            {
                hideDynamicInputHud();
                return true;
            }
            if (ke->key() == Qt::Key_Tab)
            {
                if (!m_dynHudEdit->text().contains(QLatin1Char(',')))
                {
                    m_dynHudEdit->setText(m_dynHudEdit->text() + QStringLiteral(", "));
                    m_dynHudEdit->setCursorPosition(m_dynHudEdit->text().size());
                }
                return true;
            }
        }
        return QWidget::eventFilter(watched, ev);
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
        m_middleClickTimer.stop();
        cancelCameraAnimation();
        setFocus();
        emit viewportActivated(this);

        if(m_settings.navigationPreset==ViewportNavigationPreset::MiddleChordStyle) {
            if(m_middleGesture && (ev->buttons()&Qt::MiddleButton) &&
               (ev->button()==Qt::RightButton || ev->button()==Qt::LeftButton)) {
                if(m_chordButton!=Qt::NoButton) return;
                m_chordButton=ev->button();
                m_middleUsedChord=true;
                m_dragMoved=false;
                m_lastMousePos=m_pressPos=ev->pos();
                invalidateZoomAnchor();
                if(!(m_selection && m_selection->activeSketch && m_selection->activeSketch->isActiveInViewport()
                     && !m_selection->activeSketch->is3DSketch())) beginOrbitDrag();
                return;
            }
            if(!m_middleGesture && !(ev->buttons()&m_chordButton)) m_chordButton=Qt::NoButton;
        }

        // 已有活跃鼠标手势期间按下第二个鼠标键不得覆盖破坏当前手势（CAE-RND-07）
        if (m_dragMode != DragMode::None ||
            (ev->button() != m_pressedButton && (ev->buttons() & m_pressedButton)))
        {
            m_dragMoved = true;
            return;
        }

        m_pressedButton = ev->button();
        m_pressPos = ev->pos();
        m_lastMousePos = ev->pos();
        m_dragMoved = false;
        m_suppressReleaseAfterHudOpen = false;
        m_pendingPointPickOnRelease = false;
        m_pendingPointPickAppend    = false;
        m_pendingPointPickSubtract  = false;

        const bool in2DSketch = (m_selection && m_selection->activeSketch
            && m_selection->activeSketch->isActiveInViewport()
            && !m_selection->activeSketch->is3DSketch());
        const bool ctrl  = (ev->modifiers() & Qt::ControlModifier) != 0;
        const bool shift = (ev->modifiers() & Qt::ShiftModifier) != 0;
        const bool alt   = (ev->modifiers() & Qt::AltModifier) != 0;
        const ViewportNavigationPreset preset = m_settings.navigationPreset;

        // ==================== 中键按下（按交互模板路由） ====================
        if (ev->button() == Qt::MiddleButton)
        {
            m_pressedPreset = preset;
            m_pressedRevision = m_doc && !MxUi::MxAsyncTaskRunner::isBusy() ? m_doc->revision() : 0;
            m_pressedPanel = m_confirmTarget ? m_confirmTarget() : nullptr;
            if (preset == ViewportNavigationPreset::MiddleChordStyle)
            {
                m_middleGesture=true;
                m_middleUsedChord=false;
                m_chordButton=Qt::NoButton;
                m_dragMode=DragMode::Pan;
            }
            else if (preset == ViewportNavigationPreset::CtrlModCaeStyle)
            {
                if (ctrl && !in2DSketch)
                    beginOrbitDrag();
                else
                    m_dragMode = DragMode::Pan;
            }
            else if (ctrl)
            {
                m_dragMode = DragMode::ZoomDrag;
                invalidateZoomAnchor();
                QVector3D anchor;
                resolveZoomWorldAnchor(m_pressPos, anchor);
            }
            else if (in2DSketch
                  || preset == ViewportNavigationPreset::MxSimStyle
                  || preset == ViewportNavigationPreset::RightOrbitCaeStyle
                  || shift)
            {
                m_dragMode = DragMode::Pan;
            }
            else
            {
                beginOrbitDrag();
            }
            return;
        }

        // ==================== 右键按下（按交互模板路由，支持 Shift+右键框选减选、Ctrl+右键点选减选与快捷菜单） ====================
        if (ev->button() == Qt::RightButton)
        {
            m_lastContextMenuLocalPos = ev->pos();
            if (!in2DSketch && shift)
            {
                beginBoxSelectDrag(ev->pos(), true, true);
                return;
            }
            if (!in2DSketch && ctrl)
            {
                if (preset == ViewportNavigationPreset::CtrlModCaeStyle)
                {
                    m_dragMode = DragMode::Pan;
                }
                else
                {
                    m_pendingPointPickOnRelease = true;
                    m_pendingPointPickSubtract  = true;
                    m_dragMode = DragMode::None;
                }
                return;
            }
            if (in2DSketch
                || preset == ViewportNavigationPreset::MidOrbitCadStyle
                || preset == ViewportNavigationPreset::RightOrbitCaeStyle)
            {
                beginOrbitDrag();
            }
            else
            {
                m_dragMode = DragMode::None;
            }
            return;
        }

        if (ev->button() == Qt::LeftButton)
        {
            hideDynamicInputHud();
            if (alt && m_selection && m_selection->pickingAssemblyMate) {
                // 只切换预选，普通左键确认，不让本次释放带入下一个拾取框。
                performSmartPickAt(ev->pos(),true);
                m_suppressReleaseAfterHudOpen=true;
                m_dragMode=DragMode::None;
                return;
            }
            const qreal dpr = std::max(devicePixelRatioF(), 1.0);
            const int physW = std::max(static_cast<int>(std::lround(width()  * dpr)), 16);
            const int physH = std::max(static_cast<int>(std::lround(height() * dpr)), 16);
            const int px    = static_cast<int>(std::lround(ev->pos().x() * dpr));
            const int py    = static_cast<int>(std::lround(ev->pos().y() * dpr));

            // 1. 先检测左下角三维交互式坐标系 (X/Y/Z 轴箭头、青色等轴测球) 点击切视角
            StandardView hitStdView = StandardView::Isometric;
            TriadHitZone hitZone = TriadHitZone::None;
            if (m_settings.showCoordTriad && MxBgfxContext::instance().hitTestCoordTriad(
                    m_camera, px, py, physW, physH, hitStdView, &hitZone))
            {
                m_settings.hoveredTriadZone = hitZone;
                if(ctrl) {
                    if(hitZone==TriadHitZone::PosX) hitStdView=StandardView::Left;
                    if(hitZone==TriadHitZone::PosY) hitStdView=StandardView::Front;
                    if(hitZone==TriadHitZone::PosZ) hitStdView=StandardView::Bottom;
                    if(hitZone==TriadHitZone::Isometric) hitStdView=StandardView::IsometricZUp;
                }
                setStandardView(hitStdView);
                m_dragMode = DragMode::None;
                return;
            }

            // 1.2 若处于一次性“拾取自定义旋转中心”交互态，左键直接命中三维表面/边/顶点原位设定旋转中心
            if (m_pickingCustomRotationCenter)
            {
                QVector3D surfPt;
                if (pickSurfaceWorldPointAt(ev->pos(), surfPt))
                {
                    setCustomRotationCenter(surfPt);
                }
                else
                {
                    QVector3D rayO, rayD;
                    m_camera.screenRay(static_cast<float>(px), static_cast<float>(py),
                                       physW, physH, rayO, rayD, MxBgfxContext::instance().homogeneousDepth());
                    const QVector3D fallbackRef = resolveOrbitPivotWorld();
                    const QVector3D camFwd = m_camera.forwardDir();
                    const float denom = QVector3D::dotProduct(rayD, camFwd);
                    const QVector3D projPt = (std::abs(denom) > 1.0e-5f)
                        ? (rayO + rayD * (QVector3D::dotProduct(fallbackRef - rayO, camFwd) / denom))
                        : fallbackRef;
                    setCustomRotationCenter(projPt);
                }
                m_dragMode = DragMode::None;
                return;
            }

            QVector3D rayO, rayD;
            m_camera.screenRay(static_cast<float>(px), static_cast<float>(py),
                               physW, physH, rayO, rayD, MxBgfxContext::instance().homogeneousDepth());

            if (m_selection && m_selection->featurePreview.onArrowClicked) {
                auto& fp=m_selection->featurePreview;
                QRect label;
                const bool onLabel=MxBgfxContext::instance().computeFeatureHandleLabelScreenRect(m_camera,fp,physW,physH,label)
                        && label.contains(px,py);
                if (hitTestFeatureDirectionArrow(rayO,rayD,physH) || onLabel) {
                    auto flip=fp.onArrowClicked; // 翻向时面板会重建原回调
                    m_suppressReleaseAfterHudOpen=true;
                    m_dragMode=DragMode::None;
                    if(!onLabel || !fp.onDimensionEntered)flip();
                    else emit statusHintRequested("双击尺寸修改数值，单击蓝色箭头翻向。");
                    return;
                }
            }
            // 1.4 检测三维特征圆锥手柄旁实时数值胶丸点击（单击胶丸直接在三维视口手柄处弹出精确数值输入框！）
            if (m_selection && m_selection->featurePreview.active && m_selection->featurePreview.showDirectionArrow
                && m_selection->featurePreview.onArrowDragged && !m_selection->featurePreview.handleLabel.isEmpty())
            {
                QRect pillRect;
                if (MxBgfxContext::instance().computeFeatureHandleLabelScreenRect(
                        m_camera, m_selection->featurePreview, physW, physH, pillRect)
                    && pillRect.adjusted(-6, -6, 6, 6).contains(px, py))
                {
                    m_lastMousePos = ev->pos();
                    m_suppressReleaseAfterHudOpen = true;
                    openDynamicSketchInputHud(
                        QStringLiteral("特征参数 ="),
                        QString::number(m_selection->featurePreview.arrowBaseValueMm, 'f', 2),
                        0,
                        true);
                    m_dragMode = DragMode::None;
                    return;
                }
            }

            // 1.5 检测特征预览的三维方向圆锥箭头手柄直接拖拽（如拉伸深度 / 同步拉出面距离 / 孔深 / 体素高度）
            if (hitTestFeatureDirectionArrow(rayO, rayD, physH))
            {
                const auto& fp = m_selection->featurePreview;
                m_featureArrowStartValue = fp.arrowBaseValueMm;
                m_featureArrowLastValue  = fp.arrowBaseValueMm;
                m_featureArrowOrigin     = fp.arrowOrigin;
                m_featureArrowAxis       = (fp.arrowPositiveAxis.lengthSquared() > 1.0e-6f)
                    ? fp.arrowPositiveAxis.normalized()
                    : fp.arrowDirection.normalized();
                m_featureArrowStartParam = projectRayOntoAxisParam(rayO, rayD, m_featureArrowOrigin, m_featureArrowAxis);
                m_dragMode = DragMode::FeatureArrowDrag;
                m_dragMoved = true;
                setCursor(Qt::ClosedHandCursor);
                return;
            }

            // 2. 检测 3D Transform Gizmo 三轴箭头 / 平面滑块 / 旋转圆环操纵手柄
            if (m_doc && m_selection && m_selection->transformGizmo
                && m_selection->transformGizmo->isEnabled()
                && m_selection->transformGizmo->targetNodeId() != 0)
            {
                MxTransformGizmo* gizmo = m_selection->transformGizmo;
                const float worldScale = gizmo->computeWorldScale(m_camera, physH);
                QPointF center;
                if(m_camera.worldToScreen(gizmo->pivotWorld(),physW,physH,center,nullptr,
                   MxBgfxContext::instance().homogeneousDepth()) && QLineF(center,QPointF(px,py)).length()<=8.*dpr) {
                    m_dragMode=DragMode::GizmoAttach;
                    setCursor(Qt::CrossCursor);
                    emit statusHintRequested("将中心拖到点、边或面。轴线和面法向作为新的 Z 轴。");
                    return;
                }
                const GizmoHandle handle = gizmo->hitTest(rayO, rayD, worldScale);
                if (handle != GizmoHandle::None)
                {
                    const QMatrix4x4 startWorld = m_doc->effectiveWorldMatrix(gizmo->targetNodeId(), 0.0f);
                    if (gizmo->beginDrag(handle, startWorld, rayO, rayD))
                    {
                        if(m_assemblyDragPreview)m_dragStartPositions=m_doc->capturePositions();
                        m_dragMode = DragMode::GizmoDrag;
                        m_dragMoved = true;
                        setCursor(Qt::ClosedHandCursor);
                        MxBgfxContext::instance().requestFrame();
                        return;
                    }
                }
            }

            // 3. 激活的 2D/3D 草图：优先处理交互式绘图工具（画圆/直线/矩形/圆弧/样条/点），其次零空间流形拖拽
            if (m_selection && m_selection->activeSketch && m_selection->activeSketch->isActiveInViewport()
                && !(ev->modifiers() & Qt::AltModifier))
            {
                auto* sk = m_selection->activeSketch;
                auto& pv = m_selection->sketchPreview;
                const float wpp = std::max(m_camera.worldUnitsPerPixel(physH), 0.05f);

                // 未处于笔划中途时，允许随时直接点击画布上的尺寸胶丸原位改参（无需先退出画圆/画矩形工具！）
                if (!sk->is3DSketch() && pv.stepIndex == 0 && pv.pendingEntityA == 0)
                {
                    const MxGcs::ConstraintId hitDimCid = sk->pickDimensionCallout(rayO, rayD, wpp);
                    if (hitDimCid != 0)
                    {
                        if (const auto* c = sk->solver().constraint(hitDimCid))
                        {
                            m_lastMousePos = ev->pos();
                            m_suppressReleaseAfterHudOpen = true;
                            const QString pfx = (c->kind == MxGcs::ConstraintKind::DiameterOrRadius)
                                ? (c->isDiameter ? QString::fromUtf8("直径 \xC3\x98 / mm =") : QStringLiteral("半径 R / mm ="))
                                : ((c->kind == MxGcs::ConstraintKind::Angle) ? QStringLiteral("角度 / ° =") : QStringLiteral("尺寸 / mm ="));
                            openDynamicSketchInputHud(pfx, QString::number(c->value, 'g', 6), hitDimCid, false);
                            m_dragMode = DragMode::None;
                            return;
                        }
                    }
                }

                if (pv.activeTool != SketchDrawTool::SelectAndDrag)
                {
                    QVector2D uv;
                    QVector3D wp3;
                    bool snapped = false;
                    int orthoAxis = -1;
                    if (computeSketchCursorTarget(ev->pos(), uv, wp3, snapped, orthoAxis))
                    {
                        pv.hoverUv = uv;
                        pv.hoverWorld3D = wp3;
                        pv.cursorPixel = QPoint(px, py);
                        pv.hasHover = true;
                        pv.snappedToPoint = snapped;
                        pv.orthoLockAxis = orthoAxis;

                        if (!sk->is3DSketch())
                        {
                            if (pv.activeTool == SketchDrawTool::QuickTrim)
                            {
                                QVector2D rawUv;
                                if (sk->sketchPlane().intersectRay(rayO, rayD, rawUv))
                                {
                                    if (sk->quickTrimAt2D(rawUv, std::max(3.5f, wpp * 14.0f)))
                                    {
                                        emit sketchModified();
                                        emit sketchStatusMessage(QStringLiteral("快速修剪：已按最近曲线交点裁剪悬伸段"));
                                    }
                                    else
                                    {
                                        emit sketchStatusMessage(QStringLiteral("快速修剪：请直接点击要剪除的曲线段"));
                                    }
                                }
                            }
                            else if (pv.activeTool == SketchDrawTool::QuickExtend)
                            {
                                QVector2D rawUv;
                                if (sk->sketchPlane().intersectRay(rayO, rayD, rawUv))
                                {
                                    if (sk->quickExtendAt2D(rawUv, std::max(4.5f, wpp * 16.0f)))
                                    {
                                        emit sketchModified();
                                        emit sketchStatusMessage(QStringLiteral("快速延伸：已将线段延伸至最近边界曲线"));
                                    }
                                    else
                                    {
                                        emit sketchStatusMessage(QStringLiteral("快速延伸：请点击待延伸线段靠近悬空端的位置"));
                                    }
                                }
                            }
                            else if (pv.activeTool == SketchDrawTool::MakeCorner)
                            {
                                QVector2D rawUv;
                                if (sk->sketchPlane().intersectRay(rayO, rayD, rawUv))
                                {
                                    const MxGcs::EntityId hitEnt = sk->pickNearestSketchEntity(rayO, rayD, std::max(5.0f, wpp * 16.0f));
                                    const auto* eHit = (hitEnt != 0) ? sk->solver().entity(hitEnt) : nullptr;
                                    if (eHit && eHit->kind == MxGcs::SketchEntityKind::Line2D)
                                    {
                                        if (pv.pendingEntityA == 0 || pv.pendingEntityA == hitEnt)
                                        {
                                            pv.pendingEntityA = hitEnt;
                                            pv.pendingClickAUv = rawUv;
                                            pv.selectedSketchEntities = {hitEnt};
                                            emit sketchStatusMessage(QStringLiteral("制作拐角：已选第 1 条直线保留侧，请点击第 2 条直线的保留侧"));
                                        }
                                        else
                                        {
                                            QString err;
                                            if (sk->makeCorner2D(pv.pendingEntityA, pv.pendingClickAUv, hitEnt, rawUv, &err))
                                            {
                                                pv.selectedSketchEntities.clear();
                                                pv.resetStroke();
                                                emit sketchModified();
                                                emit sketchStatusMessage(QStringLiteral("制作拐角：已自动求交修剪/延伸两条直线生成精确尖角"));
                                            }
                                            else
                                            {
                                                emit sketchStatusMessage(err);
                                            }
                                        }
                                    }
                                    else
                                    {
                                        QString err;
                                        if (sk->makeCornerAtPoint2D(rawUv, std::max(6.0f, wpp * 20.0f), &err))
                                        {
                                            pv.resetStroke();
                                            emit sketchModified();
                                            emit sketchStatusMessage(QStringLiteral("制作拐角：已生成拐角"));
                                        }
                                        else
                                        {
                                            emit sketchStatusMessage(err);
                                        }
                                    }
                                }
                            }
                            else if (pv.activeTool == SketchDrawTool::RapidDimension)
                            {
                                QVector2D rawUv = uv;
                                sk->sketchPlane().intersectRay(rayO, rayD, rawUv);
                                const MxGcs::EntityId hitEnt = sk->pickNearestSketchEntity(rayO, rayD, std::max(4.5f, wpp * 14.0f));
                                if (pv.pendingEntityA == 0)
                                {
                                    if (hitEnt != 0)
                                    {
                                        pv.pendingEntityA = hitEnt;
                                        pv.pendingEntityB = 0;
                                        pv.selectedSketchEntities = {hitEnt};
                                        pv.stepIndex = 1;
                                        emit sketchStatusMessage(QStringLiteral("快速尺寸：已选图元 #%1 — 移动光标点击空白处直接放置标尺，或点击第 2 个图元测量间距/夹角").arg(hitEnt));
                                    }
                                }
                                else if (pv.pendingEntityB == 0 && hitEnt != 0 && hitEnt != pv.pendingEntityA)
                                {
                                    pv.pendingEntityB = hitEnt;
                                    pv.selectedSketchEntities = {pv.pendingEntityA, pv.pendingEntityB};
                                    pv.stepIndex = 2;
                                    emit sketchStatusMessage(QStringLiteral("快速尺寸：已选双图元 #%1, #%2 — 移动光标至水平/竖直/对齐象限后点击放置尺寸").arg(pv.pendingEntityA).arg(pv.pendingEntityB));
                                }
                                else
                                {
                                    const MxGcs::ConstraintId newCid = sk->createRapidDimension2D(
                                        pv.pendingEntityA, pv.pendingEntityB, rawUv, pv.rapidDimMode, false);
                                    pv.selectedSketchEntities.clear();
                                    pv.resetStroke();
                                    if (newCid != 0)
                                    {
                                        emit sketchModified();
                                        if (const auto* c = sk->solver().constraint(newCid))
                                        {
                                            m_lastMousePos = ev->pos();
                                            m_suppressReleaseAfterHudOpen = true;
                                            const QString pfx = (c->kind == MxGcs::ConstraintKind::DiameterOrRadius)
                                                ? (c->isDiameter ? QString::fromUtf8("直径 \xC3\x98 / mm =") : QStringLiteral("半径 R / mm ="))
                                                : ((c->kind == MxGcs::ConstraintKind::Angle) ? QStringLiteral("夹角 / ° =") : QStringLiteral("尺寸 / mm ="));
                                            openDynamicSketchInputHud(pfx, QString::number(c->value, 'g', 6), newCid, false);
                                        }
                                    }
                                }
                            }
                            else if (pv.activeTool == SketchDrawTool::Fillet2D)
                            {
                                QString err;
                                if (sk->filletAtPoint2D(uv, pv.filletRadiusMm, std::max(6.0f, wpp * 22.0f), &err) != 0)
                                {
                                    emit sketchModified();
                                    emit sketchStatusMessage(QStringLiteral("二维草图倒圆：已生成 R%1 mm 相切圆角").arg(pv.filletRadiusMm, 0, 'f', 1));
                                }
                                else
                                {
                                    emit sketchStatusMessage(err.isEmpty() ? QStringLiteral("二维倒圆：请点击两条相交直线的拐角顶点附近") : err);
                                }
                            }
                            else if (pv.activeTool == SketchDrawTool::Chamfer2D)
                            {
                                QString err;
                                if (sk->chamferAtPoint2D(uv, pv.chamferDistMm, pv.chamferDistMm, std::max(6.0f, wpp * 22.0f), &err) != 0)
                                {
                                    emit sketchModified();
                                    emit sketchStatusMessage(QStringLiteral("二维草图倒角：已生成 C%1 mm 拐角斜角").arg(pv.chamferDistMm, 0, 'f', 1));
                                }
                                else
                                {
                                    emit sketchStatusMessage(err.isEmpty() ? QStringLiteral("二维倒角：请点击两条相交直线的拐角顶点附近") : err);
                                }
                            }
                            else if (pv.activeTool == SketchDrawTool::Project3DEdge)
                            {
                                if (m_doc)
                                {
                                    const MxGeo::SmartPickHit hit = MxBgfxContext::instance().pickAtPixel(
                                        *m_doc, m_camera, m_settings, PickFilterMode::SmartAll, px, py, physW, physH);
                                    if (hit.isValid())
                                    {
                                        const auto projIds = sk->projectExternalBRepTo2D(*m_doc, hit, pv.drawAsConstruction, m_settings.explosionFactor);
                                        if (!projIds.empty())
                                        {
                                            emit sketchModified();
                                            emit sketchStatusMessage(QStringLiteral("投影三维几何：已将 %1 条曲线/参考点精确投影至当前草图平面").arg(projIds.size()));
                                        }
                                    }
                                    else
                                    {
                                        emit sketchStatusMessage(QStringLiteral("投影三维边：请点击三维零件上的拓扑边、圆孔边或平面"));
                                    }
                                }
                            }
                            else if (pv.activeTool == SketchDrawTool::DrawPoint)
                            {
                                sk->findOrAddPoint2D(uv.x(), uv.y(), 0.5, false);
                                sk->solveAndDiagnose();
                                emit sketchModified();
                            }
                            else if (pv.activeTool == SketchDrawTool::DrawSpline)
                            {
                                pv.waypointsUv.push_back(uv);
                                emit sketchStatusMessage(QStringLiteral("样条曲线：已放置 %1 个控制点，右键或按 Enter 完成生成")
                                    .arg(pv.waypointsUv.size()));
                            }
                            else if (pv.stepIndex == 0)
                            {
                                // 若左侧命令面板或键盘已锁定尺寸参数，单次点击圆心/起点直接盖章落图并附加锁定驱动尺寸！
                                if (pv.activeTool == SketchDrawTool::DrawCircle && pv.hasLockedPrimary && pv.lockedPrimaryMm > 0.1)
                                {
                                    const double r = pv.circleInputAsDiameter ? (0.5 * pv.lockedPrimaryMm) : pv.lockedPrimaryMm;
                                    const MxGcs::EntityId cid = sk->addCircle2D(uv.x(), uv.y(), r, pv.drawAsConstruction);
                                    if (!pv.drawAsConstruction)
                                        sk->solver().addRadius(cid, pv.lockedPrimaryMm, pv.circleInputAsDiameter, false);
                                    sk->solveAndDiagnose();
                                    emit sketchModified();
                                    emit sketchStatusMessage(pv.circleInputAsDiameter
                                        ? QString::fromUtf8("已在 %1, %2 放置直径 \xC3\x98%3 mm 圆，可继续点击连续放置")
                                            .arg(uv.x(), 0, 'f', 1).arg(uv.y(), 0, 'f', 1).arg(pv.lockedPrimaryMm, 0, 'f', 2)
                                        : QStringLiteral("已在 %1, %2 放置半径 R%3 mm 圆，可继续点击连续放置")
                                            .arg(uv.x(), 0, 'f', 1).arg(uv.y(), 0, 'f', 1).arg(pv.lockedPrimaryMm, 0, 'f', 2));
                                }
                                else if ((pv.activeTool == SketchDrawTool::DrawRectangle || pv.activeTool == SketchDrawTool::DrawCenterRect)
                                         && pv.hasLockedPrimary && pv.lockedPrimaryMm > 0.1
                                         && pv.hasLockedSecondary && pv.lockedSecondaryMm > 0.1)
                                {
                                    const double w = pv.lockedPrimaryMm;
                                    const double h = pv.lockedSecondaryMm;
                                    const auto rect = (pv.activeTool == SketchDrawTool::DrawCenterRect)
                                        ? sk->addCenterRectangle2D(uv.x(), uv.y(), w, h, pv.drawAsConstruction)
                                        : sk->addRectangle2D(uv.x(), uv.y(), uv.x() + w, uv.y() + h, false, pv.drawAsConstruction);
                                    if (!pv.drawAsConstruction)
                                        sk->attachRectangleDimensions2D(rect, w, h, false);
                                    sk->solveAndDiagnose();
                                    emit sketchModified();
                                }
                                else
                                {
                                    pv.anchor0Uv = uv;
                                    pv.stepIndex = 1;
                                    m_dragMode = DragMode::SketchDrawDrag;
                                }
                            }
                            else
                            {
                                commitActiveSketchSecondPoint(uv, wp3, orthoAxis);
                                m_dragMode = DragMode::None;
                            }
                        }
                        else
                        {
                            if (pv.activeTool == SketchDrawTool::DrawPoint)
                            {
                                sk->addPoint3D(wp3, false);
                                sk->solveAndDiagnose();
                                emit sketchModified();
                            }
                            else
                            {
                                pv.waypoints3D.push_back(wp3);
                                if (pv.activeTool == SketchDrawTool::DrawLine && pv.waypoints3D.size() >= 2)
                                {
                                    const std::size_t n = pv.waypoints3D.size();
                                    sk->addSpatialPolyline3D({pv.waypoints3D[n - 2], pv.waypoints3D[n - 1]}, true, false);
                                    sk->solveAndDiagnose();
                                    pv.waypoints3D = {wp3};
                                    emit sketchModified();
                                }
                                else
                                {
                                    emit sketchStatusMessage(QStringLiteral("三维空间曲线：已放置 %1 个空间点，按 Tab 切换引导面，右键或 Enter 生成")
                                        .arg(pv.waypoints3D.size()));
                                }
                            }
                        }
                        MxBgfxContext::instance().requestFrame();
                        return;
                    }
                }

                const float tolMm = std::clamp(m_camera.worldUnitsPerPixel(physH) * 10.0f, 1.8f, 14.0f);
                const MxGcs::EntityId hitPt = sk->pickNearestSketchPoint(rayO, rayD, tolMm);
                if (hitPt != 0)
                {
                    m_draggedSketchPt = hitPt;
                    m_dragMode = DragMode::SketchPointDrag;
                    m_dragMoved = false;
                    setCursor(Qt::CrossCursor);
                    return;
                }
                if (!sk->is3DSketch())
                {
                    const MxGcs::EntityId hitRim = sk->pickNearestCircleRim2D(rayO, rayD, tolMm);
                    if (hitRim != 0)
                    {
                        m_draggedSketchCircle = hitRim;
                        m_dragMode = DragMode::SketchCircleRimDrag;
                        m_dragMoved = false;
                        setCursor(Qt::SizeAllCursor);
                        return;
                    }
                }

                // 二维草图平面内左键点空白处禁止误触发三维旋转把草图平面转歪（Shift+左键支持框选，右键旋转、中键平移）！
                if (!sk->is3DSketch())
                {
                    if (shift)
                    {
                        beginBoxSelectDrag(ev->pos(), false, ctrl);
                    }
                    else
                    {
                        m_pendingPointPickOnRelease = true;
                        m_pendingPointPickAppend    = ctrl;
                        m_dragMode = DragMode::None;
                    }
                    return;
                }
            }

            // 4. 三维视口常规左键导航与点选/框选（按当前激活的交互模板分发）
            if (alt)
            {
                if (preset == ViewportNavigationPreset::MidOrbitCadStyle && !in2DSketch)
                    m_dragMode = DragMode::Pan;
                else
                    beginOrbitDrag();
                return;
            }

            if (preset == ViewportNavigationPreset::MxSimStyle)
            {
                // 迈曦风格：Shift+左键框选（Ctrl+Shift+左键累加点选/框选），Ctrl+左键单选拾取，无修饰左键纯粹旋转视图！
                if (shift)
                {
                    beginBoxSelectDrag(ev->pos(), false, ctrl || m_settings.ctrlClickAdditiveInMxStyle);
                    m_pendingPointPickOnRelease = ctrl;
                    m_pendingPointPickAppend    = true;
                }
                else if (ctrl)
                {
                    m_pendingPointPickOnRelease = true;
                    m_pendingPointPickAppend    = m_settings.ctrlClickAdditiveInMxStyle;
                    m_dragMode = DragMode::None;
                }
                else
                {
                    beginOrbitDrag();
                    // 有面板正在等候几何选择时，单击直接拾取。拖动仍然旋转，释放后不选件。
                    if (m_selection && m_selection->hasActive3DPickReceiver && m_selection->hasActive3DPickReceiver())
                        m_pendingPointPickOnRelease = true;
                }
            }
            else if (preset == ViewportNavigationPreset::CtrlModCaeStyle && ctrl && !shift)
            {
                m_dragMode = DragMode::ZoomDrag;
                invalidateZoomAnchor();
                QVector3D anchor;
                resolveZoomWorldAnchor(m_pressPos, anchor);
            }
            else
            {
                // 三维造型中键旋转 / 仿真前处理右键旋转 / 组合键操作：左键单击点选，左键拖拽或 Shift+左键拖拽框选
                const bool multiMod = (preset == ViewportNavigationPreset::CtrlModCaeStyle) ? shift : (ctrl || shift);
                beginBoxSelectDrag(ev->pos(), false, multiMod);
                m_pendingPointPickOnRelease = true;
                m_pendingPointPickAppend    = multiMod;
            }
        }
    }

    void MxBgfxViewport::mouseDoubleClickEvent(QMouseEvent* ev)
    {
        if(ev->button()==Qt::LeftButton && m_selection && m_selection->featurePreview.onDimensionEntered) {
            const auto& fp=m_selection->featurePreview;
            const auto dpr=devicePixelRatioF();
            QRect label;
            if(MxBgfxContext::instance().computeFeatureHandleLabelScreenRect(m_camera,fp,qRound(width()*dpr),
               qRound(height()*dpr),label) && label.contains(qRound(ev->pos().x()*dpr),qRound(ev->pos().y()*dpr))) {
                m_suppressReleaseAfterHudOpen=true;
                m_lastMousePos=ev->pos();
                openDynamicSketchInputHud(fp.handleLabel.endsWith("°")?"夹角":"偏置",fp.handleLabel,0,true);
                return;
            }
        }
        if(m_middleGesture && ev->button()!=Qt::MiddleButton) {mousePressEvent(ev);return;}
        if (ev->button() == Qt::MiddleButton)
        {
            // 双击事件代替第二次按下。清除第一次的单击，并让随后的释放因没有对应按下而失效。
            resetMiddleGesture();
            fitAll();
            return;
        }
        if (ev->button() == Qt::LeftButton && m_selection)
        {
            const qreal dpr = std::max(devicePixelRatioF(), 1.0);
            const int physW = std::max(static_cast<int>(std::lround(width()  * dpr)), 16);
            const int physH = std::max(static_cast<int>(std::lround(height() * dpr)), 16);
            QVector3D rayO, rayD;
            m_camera.screenRay(static_cast<float>(ev->pos().x() * dpr),
                               static_cast<float>(ev->pos().y() * dpr),
                               physW, physH, rayO, rayD, MxBgfxContext::instance().homogeneousDepth());
            const float wpp = std::max(m_camera.worldUnitsPerPixel(physH), 0.05f);

            if (m_selection->activeSketch && m_selection->activeSketch->isActiveInViewport())
            {
                if (!m_selection->activeSketch->is3DSketch())
                {
                    const MxGcs::ConstraintId dimCid = m_selection->activeSketch->pickDimensionCallout(rayO, rayD, wpp);
                    if (dimCid != 0)
                    {
                        if (const auto* c = m_selection->activeSketch->solver().constraint(dimCid))
                        {
                            m_lastMousePos = ev->pos();
                            m_suppressReleaseAfterHudOpen = true;
                            openDynamicSketchInputHud(
                                QStringLiteral("修改尺寸 #%1 =").arg(dimCid),
                                QString::number(c->value, 'g', 6),
                                dimCid);
                            return;
                        }
                    }
                }
            }
            else
            {
                // 三维视口直接双击已完成草图曲线：像工业主流 CAD 一样一键重返该草图编辑环境！
                const int hitFinSk = pickFinishedSketchAtRay(rayO, rayD, std::clamp(wpp * 11.0f, 2.0f, 16.0f));
                if (hitFinSk >= 0)
                {
                    m_selection->selectedFinishedSketchIndex = hitFinSk;
                    emit finishedSketchDoubleClicked(hitFinSk);
                    return;
                }
                // 双击三维几何表面：原位设为自定义旋转中心且保持当前相机画面零跳变（迈曦风格下左键为旋转，需按住 Ctrl 双击才设自定义旋转中心，防止连续点击误锁枢轴）
                const bool allowDblPivot = m_settings.doubleClickSetsCustomPivot &&
                    (m_settings.navigationPreset != ViewportNavigationPreset::MxSimStyle ||
                     (ev->modifiers() & Qt::ControlModifier));
                if (allowDblPivot)
                {
                    QVector3D surfPt;
                    if (pickSurfaceWorldPointAt(ev->pos(), surfPt))
                    {
                        setCustomRotationCenter(surfPt);
                        return;
                    }
                }
            }
        }
        QWidget::mouseDoubleClickEvent(ev);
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

        // Ctrl 点选和普通右键没有拖动模式，离开单击范围再返回也不执行点选或菜单。
        if ((ev->buttons() & m_pressedButton) && (ev->pos() - m_pressPos).manhattanLength() > 3)
            m_dragMoved = true;

        if (m_dragMode != DragMode::None && (ev->buttons() & m_pressedButton))
        {
            if (m_dragMode == DragMode::FeatureArrowDrag)
            {
                if (m_selection && m_selection->featurePreview.onArrowDragged)
                {
                    QVector3D rayO, rayD;
                    m_camera.screenRay(static_cast<float>(px), static_cast<float>(py),
                                       physW, physH, rayO, rayD, MxBgfxContext::instance().homogeneousDepth());
                    const float curParam = projectRayOntoAxisParam(rayO, rayD, m_featureArrowOrigin, m_featureArrowAxis);
                    double newVal = m_featureArrowStartValue + double(curParam - m_featureArrowStartParam);
                    if (ev->modifiers() & Qt::ShiftModifier)
                        newVal = std::round(newVal);
                    if (std::abs(newVal) < 0.25)
                        newVal = (newVal >= 0.0) ? 0.25 : -0.25;
                    m_featureArrowLastValue = newVal;
                    m_selection->featurePreview.onArrowDragged(newVal, false);
                }
                MxBgfxContext::instance().requestFrame();
                return;
            }

            if(m_dragMode==DragMode::GizmoAttach) {
                performSmartPickAt(ev->pos(),false);
                return;
            }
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
                        const auto target=m_selection->transformGizmo->targetNodeId();
                        if(m_assemblyDragPreview) {
                            // 每一帧均由按下时的构型计算，避免从动件累积漂移。
                            m_doc->restorePositions(m_dragStartPositions);
                            const auto result=m_assemblyDragPreview(target,newWorldMtx);
                            if(!result.isEmpty())statusText=result;
                        } else m_doc->setNodeWorldTransform(target,newWorldMtx);
                        emit gizmoDragging(statusText);
                    }
                }
                MxBgfxContext::instance().requestFrame();
                return;
            }

            if (m_dragMode == DragMode::SketchDrawDrag)
            {
                QVector2D uv;
                QVector3D wp3;
                bool snapped = false;
                int orthoAxis = -1;
                if (computeSketchCursorTarget(ev->pos(), uv, wp3, snapped, orthoAxis))
                {
                    auto& pv = m_selection->sketchPreview;
                    pv.hoverUv = uv;
                    pv.hoverWorld3D = wp3;
                    pv.cursorPixel = QPoint(px, py);
                    pv.hasHover = true;
                    pv.snappedToPoint = snapped;
                    pv.orthoLockAxis = orthoAxis;
                    if (pv.activeTool == SketchDrawTool::DrawCircle)
                    {
                        const float r = (uv - pv.anchor0Uv).length();
                        emit sketchCursorMoved(uv, pv.circleInputAsDiameter ? (r * 2.0) : r, r);
                        emit sketchStatusMessage(QStringLiteral("画圆：圆心 %1, %2 mm | 半径 R = %3 mm · Ø%4 mm")
                            .arg(pv.anchor0Uv.x(), 0, 'f', 2).arg(pv.anchor0Uv.y(), 0, 'f', 2)
                            .arg(r, 0, 'f', 2).arg(r * 2.0f, 0, 'f', 2));
                    }
                    else if (pv.activeTool == SketchDrawTool::DrawRectangle || pv.activeTool == SketchDrawTool::DrawCenterRect)
                    {
                        const double mul = (pv.activeTool == SketchDrawTool::DrawCenterRect) ? 2.0 : 1.0;
                        const double w = mul * std::abs(uv.x() - pv.anchor0Uv.x());
                        const double h = mul * std::abs(uv.y() - pv.anchor0Uv.y());
                        emit sketchCursorMoved(uv, w, h);
                        emit sketchStatusMessage(QStringLiteral("画矩形：宽 W = %1 mm × 高 H = %2 mm")
                            .arg(w, 0, 'f', 2).arg(h, 0, 'f', 2));
                    }
                    else if (pv.activeTool == SketchDrawTool::DrawLine || pv.activeTool == SketchDrawTool::DrawProfile)
                    {
                        const float len = (uv - pv.anchor0Uv).length();
                        const double deg = std::atan2(double(uv.y() - pv.anchor0Uv.y()), double(uv.x() - pv.anchor0Uv.x())) * 180.0 / 3.14159265358979323846;
                        emit sketchCursorMoved(uv, len, deg);
                        emit sketchStatusMessage(QStringLiteral("画直线：长度 L = %1 mm%2")
                            .arg(len, 0, 'f', 2)
                            .arg(orthoAxis == 0 ? QStringLiteral(" · 水平捕捉") : (orthoAxis == 1 ? QStringLiteral(" · 竖直捕捉") : QString())));
                    }
                }
                MxBgfxContext::instance().requestFrame();
                return;
            }

            if (m_dragMode == DragMode::SketchCircleRimDrag)
            {
                if (m_selection && m_selection->activeSketch && m_draggedSketchCircle != 0)
                {
                    MxSketch::MxSketchDocument* sk = m_selection->activeSketch;
                    QVector3D rayO, rayD;
                    m_camera.screenRay(static_cast<float>(px), static_cast<float>(py),
                                       physW, physH, rayO, rayD, MxBgfxContext::instance().homogeneousDepth());
                    QVector2D targetUv;
                    if (sk->sketchPlane().intersectRay(rayO, rayD, targetUv))
                    {
                        if (const auto* ce = sk->solver().entity(m_draggedSketchCircle); ce && !ce->subEntities.empty())
                        {
                            const QVector2D ctr = sk->solver().getPoint2D(ce->subEntities[0]);
                            const double newR = std::max(0.2, double((targetUv - ctr).length()));
                            sk->solver().solveWithCircleRadiusDrag2D(m_draggedSketchCircle, newR);
                            sk->solveAndDiagnose();
                            emit sketchModified();
                        }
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

            if (m_dragMode == DragMode::BoxSelect)
            {
                updateBoxSelectOverlay(ev->pos());
                MxBgfxContext::instance().requestFrame();
                return;
            }

            // 中键拖拽期间支持动态按下/松开 Ctrl 或 Shift 即时切换缩放/平移/旋转并原位重设锚点，零视角跳变（CAE-RND-07）
            if (!m_middleGesture && m_pressedButton == Qt::MiddleButton
                && (m_dragMode == DragMode::Orbit || m_dragMode == DragMode::Pan || m_dragMode == DragMode::ZoomDrag))
            {
                const bool in2DSketch = (m_selection && m_selection->activeSketch
                    && m_selection->activeSketch->isActiveInViewport()
                    && !m_selection->activeSketch->is3DSketch());
                const ViewportNavigationPreset preset = m_settings.navigationPreset;
                DragMode desiredMid = DragMode::Orbit;
                if (preset == ViewportNavigationPreset::CtrlModCaeStyle)
                {
                    desiredMid = ((ev->modifiers() & Qt::ControlModifier) && !in2DSketch)
                        ? DragMode::Orbit
                        : DragMode::Pan;
                }
                else if (ev->modifiers() & Qt::ControlModifier)
                {
                    desiredMid = DragMode::ZoomDrag;
                }
                else if (in2DSketch
                      || preset == ViewportNavigationPreset::MxSimStyle
                      || preset == ViewportNavigationPreset::RightOrbitCaeStyle
                      || (ev->modifiers() & Qt::ShiftModifier))
                {
                    desiredMid = DragMode::Pan;
                }
                if (desiredMid != m_dragMode)
                {
                    m_settings.orbitPivotIndicatorActive = (desiredMid == DragMode::Orbit);
                    m_dragMode = desiredMid;
                    m_pressPos = ev->pos();
                    invalidateZoomAnchor();
                    if (m_dragMode == DragMode::Orbit)
                    {
                        m_activeOrbitPivot = resolveOrbitPivotWorld();
                        m_settings.activeOrbitPivotWorld = m_activeOrbitPivot;
                    }
                    else if (m_dragMode == DragMode::ZoomDrag)
                    {
                        QVector3D anchor;
                        resolveZoomWorldAnchor(m_pressPos, anchor);
                    }
                    return;
                }
            }

            if (m_dragMode == DragMode::Orbit)
            {
                invalidateZoomAnchor();
                m_camera.orbitAroundPivot(static_cast<float>(delta.x()), static_cast<float>(delta.y()), m_activeOrbitPivot);
                emit cameraChanged();
            }
            else if (m_dragMode == DragMode::Pan)
            {
                invalidateZoomAnchor();
                m_camera.pan(static_cast<float>(delta.x()), static_cast<float>(delta.y()), width(), height());
                emit cameraChanged();
            }
            else if (m_dragMode == DragMode::ZoomDrag)
            {
                const float dragSteps = static_cast<float>(-delta.y()) * 0.035f;
                if (std::abs(dragSteps) > 1.0e-4f)
                {
                    m_camera.zoomAtPixel(dragSteps,
                                         static_cast<float>(m_pressPos.x()),
                                         static_cast<float>(m_pressPos.y()),
                                         width(),
                                         height(),
                                         m_hasZoomAnchorWorldPt ? &m_zoomAnchorWorldPt : nullptr);
                    emit cameraChanged();
                }
            }

            MxBgfxContext::instance().requestFrame();
            return;
        }

        // 后台异步重计算执行期间跳过无按键悬停射线拾取，保障几何/网格工作线程零跨线程读取竞争
        if (MxUi::MxAsyncTaskRunner::isBusy())
            return;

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

        // 其次检测特征预览三维方向圆锥手柄悬停高亮
        if (m_selection && m_selection->featurePreview.active && m_selection->featurePreview.showDirectionArrow
            && (m_selection->featurePreview.onArrowDragged || m_selection->featurePreview.onArrowClicked))
        {
            QVector3D rayO, rayD;
            m_camera.screenRay(static_cast<float>(px), static_cast<float>(py),
                               physW, physH, rayO, rayD, MxBgfxContext::instance().homogeneousDepth());
            const bool arrowHit = hitTestFeatureDirectionArrow(rayO, rayD, physH);
            if (arrowHit != m_selection->featurePreview.arrowHovered)
            {
                m_selection->featurePreview.arrowHovered = arrowHit;
                MxBgfxContext::instance().requestFrame();
            }
            if (arrowHit)
            {
                setCursor(Qt::OpenHandCursor);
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
        // 草图交互绘图工具激活时：实时更新草图平面橡皮筋光标、磁吸提示与尺寸读数
        if (m_selection && m_selection->activeSketch && m_selection->activeSketch->isActiveInViewport()
            && m_selection->sketchPreview.activeTool != SketchDrawTool::SelectAndDrag)
        {
            setCursor(Qt::CrossCursor);
            QVector2D uv;
            QVector3D wp3;
            bool snapped = false;
            int orthoAxis = -1;
            if (computeSketchCursorTarget(ev->pos(), uv, wp3, snapped, orthoAxis))
            {
                auto& pv = m_selection->sketchPreview;
                pv.hoverUv = uv;
                pv.hoverWorld3D = wp3;
                pv.cursorPixel = QPoint(px, py);
                pv.hasHover = true;
                pv.snappedToPoint = snapped;
                pv.orthoLockAxis = orthoAxis;

                if (pv.stepIndex == 0 && pv.waypointsUv.empty() && pv.waypoints3D.empty())
                {
                    emit sketchCursorMoved(uv, 0.0, 0.0);
                    emit sketchStatusMessage(QStringLiteral("草图坐标 %1, %2 mm%3 — 左键点击放置起点，右键退出工具")
                        .arg(uv.x(), 0, 'f', 2).arg(uv.y(), 0, 'f', 2)
                        .arg(snapped ? QStringLiteral(" · 已捕捉特征点") : QString()));
                }
                else if (pv.activeTool == SketchDrawTool::DrawCircle && pv.stepIndex >= 1)
                {
                    const float r = (uv - pv.anchor0Uv).length();
                    emit sketchCursorMoved(uv, pv.circleInputAsDiameter ? (r * 2.0) : r, r);
                    emit sketchStatusMessage(QStringLiteral("画圆：圆心 %1, %2 mm | 半径 R = %3 mm · Ø%4 mm — 左键点击确认或直接敲数字键输入")
                        .arg(pv.anchor0Uv.x(), 0, 'f', 2).arg(pv.anchor0Uv.y(), 0, 'f', 2)
                        .arg(r, 0, 'f', 2).arg(r * 2.0f, 0, 'f', 2));
                }
                else if ((pv.activeTool == SketchDrawTool::DrawRectangle || pv.activeTool == SketchDrawTool::DrawCenterRect) && pv.stepIndex >= 1)
                {
                    const double mul = (pv.activeTool == SketchDrawTool::DrawCenterRect) ? 2.0 : 1.0;
                    const double w = mul * std::abs(uv.x() - pv.anchor0Uv.x());
                    const double h = mul * std::abs(uv.y() - pv.anchor0Uv.y());
                    emit sketchCursorMoved(uv, w, h);
                    emit sketchStatusMessage(QStringLiteral("画矩形：宽 W = %1 mm × 高 H = %2 mm — 左键点击确认或直接敲数字键输入")
                        .arg(w, 0, 'f', 2).arg(h, 0, 'f', 2));
                }
                else if ((pv.activeTool == SketchDrawTool::DrawLine || pv.activeTool == SketchDrawTool::DrawProfile) && pv.stepIndex >= 1)
                {
                    const float len = (uv - pv.anchor0Uv).length();
                    const double deg = std::atan2(double(uv.y() - pv.anchor0Uv.y()), double(uv.x() - pv.anchor0Uv.x())) * 180.0 / 3.14159265358979323846;
                    emit sketchCursorMoved(uv, len, deg);
                    emit sketchStatusMessage(QStringLiteral("画直线：长度 L = %1 mm%2 — 左键连续绘制，直接敲数字键输入长度")
                        .arg(len, 0, 'f', 2)
                        .arg(orthoAxis == 0 ? QStringLiteral(" [水平捕捉]") : (orthoAxis == 1 ? QStringLiteral(" [竖直捕捉]") : QString())));
                }
                else if (pv.activeTool == SketchDrawTool::DrawCenterArc)
                {
                    emit sketchStatusMessage(pv.stepIndex == 1
                        ? QStringLiteral("圆心圆弧：点击圆弧起点确定半径 R = %1 mm").arg((uv - pv.anchor0Uv).length(), 0, 'f', 2)
                        : QStringLiteral("圆心圆弧：移动调整扫掠角并点击圆弧终点确认"));
                }
                MxBgfxContext::instance().requestFrame();
            }
            return;
        }

        if (m_pickingCustomRotationCenter)
            setCursor(Qt::CrossCursor);
        else
            unsetCursor();

        // 无拖拽且非滚轮连续缩放冷却期内，检测完成态三维草图悬停高亮并执行 O(1) 缓存命中子拓扑智能悬停预高亮
        if (m_selection && (!m_selection->activeSketch || !m_selection->activeSketch->isActiveInViewport()))
        {
            QVector3D rayO, rayD;
            m_camera.screenRay(static_cast<float>(px), static_cast<float>(py),
                               physW, physH, rayO, rayD, MxBgfxContext::instance().homogeneousDepth());
            const float wpp = std::max(m_camera.worldUnitsPerPixel(physH), 0.05f);
            const int hovSk = pickFinishedSketchAtRay(rayO, rayD, std::clamp(wpp * 9.5f, 1.8f, 14.0f));
            if (hovSk != m_selection->hoveredFinishedSketchIndex)
            {
                m_selection->hoveredFinishedSketchIndex = hovSk;
                MxBgfxContext::instance().requestFrame();
            }
        }
        if (!m_wheelZoomCooling && !(m_selection && m_selection->hoveredHit.isValid() &&
                                    m_selection->pickingAssemblyMate && !m_depthLayersCache.empty()
                                    && (ev->pos()-m_lastPickPos).manhattanLength()<=4))
            performSmartPickAt(ev->pos(), false);
    }

    void MxBgfxViewport::executeSinglePointPick(const QPoint& releasePos, bool appendOrToggle, bool subtractOnly)
    {
        if (!m_selection)
            return;

        // 若草图处于选择模式，先检测画布尺寸标注点击原位改参，其次拾取草图曲线用于施加约束！
        if (!subtractOnly && m_selection->activeSketch && m_selection->activeSketch->isActiveInViewport()
            && m_selection->sketchPreview.activeTool == SketchDrawTool::SelectAndDrag)
        {
            const qreal dpr = std::max(devicePixelRatioF(), 1.0);
            const int physW = std::max(static_cast<int>(std::lround(width()  * dpr)), 16);
            const int physH = std::max(static_cast<int>(std::lround(height() * dpr)), 16);
            QVector3D rayO, rayD;
            m_camera.screenRay(static_cast<float>(releasePos.x() * dpr),
                               static_cast<float>(releasePos.y() * dpr),
                               physW, physH, rayO, rayD, MxBgfxContext::instance().homogeneousDepth());
            const float wpp = m_camera.worldUnitsPerPixel(physH);
            if (!m_selection->activeSketch->is3DSketch())
            {
                const MxGcs::ConstraintId dimCid = m_selection->activeSketch->pickDimensionCallout(rayO, rayD, wpp);
                if (dimCid != 0)
                {
                    if (const auto* c = m_selection->activeSketch->solver().constraint(dimCid))
                    {
                        m_lastMousePos = releasePos;
                        openDynamicSketchInputHud(
                            QStringLiteral("尺寸 #%1 =").arg(dimCid),
                            QString::number(c->value, 'g', 6),
                            dimCid);
                        return;
                    }
                }
            }
            const float tolMm = std::clamp(wpp * 10.0f, 1.8f, 14.0f);
            const MxGcs::EntityId skHit = m_selection->activeSketch->pickNearestSketchEntity(rayO, rayD, tolMm);
            if (skHit != 0)
            {
                auto& selVec = m_selection->sketchPreview.selectedSketchEntities;
                if (!appendOrToggle)
                    selVec.clear();
                auto it = std::find(selVec.begin(), selVec.end(), skHit);
                if (appendOrToggle && it != selVec.end())
                    selVec.erase(it);
                else if (it == selVec.end())
                    selVec.push_back(skHit);
                emit sketchEntityPicked(skHit, appendOrToggle);
                MxBgfxContext::instance().requestFrame();
                return;
            }
            else if (!appendOrToggle)
            {
                m_selection->sketchPreview.selectedSketchEntities.clear();
            }
        }

        // 三维常规视图下：仅当未激活面板三维几何拾取器时，才优先拾取多体三维符号或可见的已完成草图曲线
        const bool picking3DForPanel = (m_selection->hasActive3DPickReceiver && m_selection->hasActive3DPickReceiver());
        if (!subtractOnly && !picking3DForPanel && (!m_selection->activeSketch || !m_selection->activeSketch->isActiveInViewport()))
        {
            const qreal dpr = std::max(devicePixelRatioF(), 1.0);
            const int physW = std::max(static_cast<int>(std::lround(width()  * dpr)), 16);
            const int physH = std::max(static_cast<int>(std::lround(height() * dpr)), 16);
            QVector3D rayO, rayD;
            m_camera.screenRay(static_cast<float>(releasePos.x() * dpr),
                               static_cast<float>(releasePos.y() * dpr),
                               physW, physH, rayO, rayD, MxBgfxContext::instance().homogeneousDepth());
            const float wpp = std::max(m_camera.worldUnitsPerPixel(physH), 0.05f);
            if (!appendOrToggle && m_selection->motionGlyphRayPicker)
            {
                if (m_selection->motionGlyphRayPicker(rayO, rayD, std::clamp(wpp * 13.0f, 3.5f, 22.0f)))
                {
                    MxBgfxContext::instance().requestFrame();
                    return;
                }
            }
            const int hitFinSk = pickFinishedSketchAtRay(rayO, rayD, std::clamp(wpp * 10.0f, 1.8f, 15.0f));
            if (hitFinSk >= 0)
            {
                if (!appendOrToggle)
                    m_selection->selectedHits.clear();
                m_selection->selectedFinishedSketchIndex = (appendOrToggle && m_selection->selectedFinishedSketchIndex == hitFinSk)
                    ? -1
                    : hitFinSk;
                emit finishedSketchClicked(m_selection->selectedFinishedSketchIndex);
                emit selectionChanged();
                MxBgfxContext::instance().requestFrame();
                return;
            }
            else if (!appendOrToggle)
            {
                m_selection->selectedFinishedSketchIndex = -1;
            }
        }

        // 若刚刚已通过 Tab 穿透到内部深度层，直接采纳当前深度穿透命中；否则按当前最新 m_pickFilter 执行实时拾取
        MxGeo::SmartPickHit hit;
        if (!m_depthLayersCache.empty() && m_selection->hoveredHit.isValid()
            && (releasePos - m_lastPickPos).manhattanLength() <= 4)
        {
            hit = m_selection->hoveredHit;
            if(m_selection->pickingAssemblyMate) {
                m_depthLayersCache.clear();
                m_depthLayerCursor=0;
            }
        }
        else
        {
            hit = performSmartPickAt(releasePos, false);
        }

        if (subtractOnly)
        {
            if (hit.isValid())
            {
                auto it = std::find(m_selection->selectedHits.begin(), m_selection->selectedHits.end(), hit);
                if (it != m_selection->selectedHits.end())
                {
                    m_selection->selectedHits.erase(it);
                    emit selectionChanged();
                    MxBgfxContext::instance().requestFrame();
                }
            }
            return;
        }

        // 参数面板拾取控件处于激活接收态时：直接向拾取中枢派发命中对象
        if (picking3DForPanel)
        {
            if (hit.isValid())
                emit panelPickHitTriggered(hit);
            MxBgfxContext::instance().requestFrame();
            return;
        }

        if (!appendOrToggle)
            m_selection->selectedHits.clear();

        if (hit.isValid())
        {
            auto it = std::find(m_selection->selectedHits.begin(), m_selection->selectedHits.end(), hit);
            if (appendOrToggle && it != m_selection->selectedHits.end())
                m_selection->selectedHits.erase(it);
            else if (it == m_selection->selectedHits.end())
                m_selection->selectedHits.push_back(hit);
        }

        emit selectionChanged();
        MxBgfxContext::instance().requestFrame();
    }

    void MxBgfxViewport::mouseReleaseEvent(QMouseEvent* ev)
    {
        // 组合键由下方单独收尾，其他手势只允许发起它的按键结束。
        if (ev->button() == m_pressedButton)
        {
            m_pressedButton = Qt::NoButton;
            if ((ev->pos() - m_pressPos).manhattanLength() > 3)
                m_dragMoved = true;
        }
        else if (ev->button() != m_chordButton &&
                 !(ev->button() == Qt::LeftButton && m_suppressReleaseAfterHudOpen))
            return;

        if(m_settings.navigationPreset==ViewportNavigationPreset::MiddleChordStyle) {
            if(ev->button()==Qt::MiddleButton && m_middleGesture) {
                // 只在单独轻点时重设旋转中心。组合键改变了 m_pressPos，不能只靠位移判断。
                if (!m_middleUsedChord && !m_dragMoved && !MxUi::MxAsyncTaskRunner::isBusy() &&
                    !(m_selection && m_selection->activeSketch && m_selection->activeSketch->isActiveInViewport()) &&
                    pickSurfaceWorldPointAt(ev->pos(), m_pendingPivot))
                    m_middleClickTimer.start(QApplication::doubleClickInterval());
                // 先放开中键时吞掉剩余组合键的释放，不误确认、不弹右键菜单。
                m_middleGesture=false;
                m_dragMode=DragMode::None;
                m_settings.orbitPivotIndicatorActive=false;
                invalidateZoomAnchor();
                MxBgfxContext::instance().requestFrame();
                return;
            }
            if(ev->button()==m_chordButton && m_chordButton!=Qt::NoButton) {
                m_chordButton=Qt::NoButton;
                if(m_middleGesture && (ev->buttons()&Qt::MiddleButton)) {
                    const bool tap=!m_dragMoved && (ev->pos()-m_pressPos).manhattanLength()<=3;
                    m_dragMode=tap?DragMode::ZoomDrag:DragMode::Pan;
                    m_settings.orbitPivotIndicatorActive=false;
                    m_lastMousePos=m_pressPos=ev->pos();
                    invalidateZoomAnchor();
                    if(tap) {QVector3D anchor;resolveZoomWorldAnchor(m_pressPos,anchor);}
                    MxBgfxContext::instance().requestFrame();
                }
                return;
            }
            if(m_middleGesture) return;
        }
        if (m_settings.orbitPivotIndicatorActive && m_dragMode == DragMode::Orbit)
        {
            m_settings.orbitPivotIndicatorActive = false;
            MxBgfxContext::instance().requestFrame();
        }

        if (m_dragMode == DragMode::BoxSelect &&
            (ev->button() == Qt::LeftButton || ev->button() == Qt::RightButton))
        {
            const bool draggedBox = ((ev->pos() - m_pressPos).manhattanLength() >= 5);
            m_dragMode = DragMode::None;
            if (draggedBox)
            {
                m_pendingPointPickOnRelease = false;
                commitBoxSelection(ev->pos());
                return;
            }
            if (m_selection)
            {
                m_selection->boxSelectActive = false;
                m_selection->boxSelectRectPhysical = QRect();
            }
            if (m_pendingPointPickOnRelease && !m_dragMoved)
            {
                const bool app = m_pendingPointPickAppend;
                const bool sub = m_pendingPointPickSubtract;
                m_pendingPointPickOnRelease = false;
                executeSinglePointPick(ev->pos(), app, sub);
                return;
            }
            m_pendingPointPickOnRelease = false;
            MxBgfxContext::instance().requestFrame();
            return;
        }
        if (m_dragMode == DragMode::FeatureArrowDrag && ev->button() == Qt::LeftButton)
        {
            unsetCursor();
            m_dragMode = DragMode::None;
            if (m_selection && m_selection->featurePreview.onArrowDragged)
                m_selection->featurePreview.onArrowDragged(m_featureArrowLastValue, true);
            MxBgfxContext::instance().requestFrame();
            return;
        }
        if(m_dragMode==DragMode::GizmoAttach && ev->button()==Qt::LeftButton) {
            m_dragMode=DragMode::None;
            unsetCursor();
            if(m_doc && m_selection && m_selection->transformGizmo && m_dragMoved) {
                const auto hit=performSmartPickAt(ev->pos(),false);
                const auto* n=m_doc->node(hit.instanceNodeId);
                if(n && hit.isValid() && !n->isSubAssembly) {
                    m_selection->selectedHits={hit};
                    emit selectionChanged();
                    m_selection->transformGizmo->attachToGeometry(hit,n->worldTransform);
                    emit statusHintRequested("操纵器已吸附到 "+n->name+"，沿局部轴、平面或圆环拖动。");
                } else emit statusHintRequested("未拾取到零件，保留原操纵器。");
                MxBgfxContext::instance().requestFrame();
            }
            return;
        }
        if (m_dragMode == DragMode::GizmoDrag && ev->button() == Qt::LeftButton)
        {
            unsetCursor();
            if (m_selection && m_selection->transformGizmo)
            {
                const uint32_t targetId = m_selection->transformGizmo->targetNodeId();
                QMatrix4x4 startWorldMtx, finalWorldMtx;
                m_selection->transformGizmo->endDrag(startWorldMtx, finalWorldMtx);
                if(m_doc && m_assemblyDragPreview) {
                    m_doc->restorePositions(m_dragStartPositions);
                    m_dragStartPositions={};
                }
                m_dragMode = DragMode::None;
                emit gizmoTransformCommitted(targetId, startWorldMtx, finalWorldMtx);
                MxBgfxContext::instance().requestFrame();
                return;
            }
        }
        if (m_dragMode == DragMode::SketchDrawDrag && ev->button() == Qt::LeftButton)
        {
            // 若用户按下圆心/起点后直接拖拽超过 6px 松开，立即提交圆/矩形/直线（同时兼容点击-移动-点击！）
            if ((ev->pos() - m_pressPos).manhattanLength() >= 6)
            {
                QVector2D uv;
                QVector3D wp3;
                bool snapped = false;
                int orthoAxis = -1;
                if (computeSketchCursorTarget(ev->pos(), uv, wp3, snapped, orthoAxis))
                    commitActiveSketchSecondPoint(uv, wp3, orthoAxis);
            }
            m_dragMode = DragMode::None;
            MxBgfxContext::instance().requestFrame();
            return;
        }
        if (m_dragMode == DragMode::SketchCircleRimDrag && ev->button() == Qt::LeftButton)
        {
            unsetCursor();
            const MxGcs::EntityId clickedCirc = m_draggedSketchCircle;
            m_draggedSketchCircle = 0;
            m_dragMode = DragMode::None;
            if (!m_dragMoved && clickedCirc != 0 && m_selection)
            {
                const bool ctrlMulti = (ev->modifiers() & Qt::ControlModifier) != 0;
                auto& selVec = m_selection->sketchPreview.selectedSketchEntities;
                if (!ctrlMulti) selVec.clear();
                auto it = std::find(selVec.begin(), selVec.end(), clickedCirc);
                if (ctrlMulti && it != selVec.end()) selVec.erase(it);
                else if (it == selVec.end()) selVec.push_back(clickedCirc);
                emit sketchEntityPicked(clickedCirc, ctrlMulti);
            }
            if (m_dragMoved && m_selection && m_selection->activeSketch)
                m_selection->activeSketch->bumpGeometryStamp();
            emit sketchModified();
            MxBgfxContext::instance().requestFrame();
            return;
        }
        if (m_dragMode == DragMode::SketchPointDrag && ev->button() == Qt::LeftButton)
        {
            unsetCursor();
            const MxGcs::EntityId clickedPt = m_draggedSketchPt;
            m_draggedSketchPt = 0;
            m_dragMode = DragMode::None;
            if (!m_dragMoved && clickedPt != 0 && m_selection)
            {
                const bool ctrlMulti = (ev->modifiers() & Qt::ControlModifier) != 0;
                auto& selVec = m_selection->sketchPreview.selectedSketchEntities;
                if (!ctrlMulti)
                    selVec.clear();
                auto it = std::find(selVec.begin(), selVec.end(), clickedPt);
                if (ctrlMulti && it != selVec.end())
                    selVec.erase(it);
                else if (it == selVec.end())
                    selVec.push_back(clickedPt);
                emit sketchEntityPicked(clickedPt, ctrlMulti);
            }
            if (m_dragMoved && m_selection && m_selection->activeSketch)
                m_selection->activeSketch->bumpGeometryStamp();
            emit sketchModified();
            MxBgfxContext::instance().requestFrame();
            return;
        }

        // 草图模式下右键轻点（未发生旋转拖拽）：完成样条曲线或结束当前折线/退出当前草图工具
        if (ev->button() == Qt::RightButton && !m_dragMoved
            && m_selection && m_selection->activeSketch && m_selection->activeSketch->isActiveInViewport())
        {
            auto* sk = m_selection->activeSketch;
            auto& pv = m_selection->sketchPreview;
            if (pv.activeTool == SketchDrawTool::DrawSpline)
            {
                if (!sk->is3DSketch() && pv.waypointsUv.size() >= 2)
                {
                    sk->addSmoothSpline2D(pv.waypointsUv);
                    sk->solveAndDiagnose();
                    pv.resetStroke();
                    emit sketchModified();
                    MxBgfxContext::instance().requestFrame();
                    m_dragMode = DragMode::None;
                    return;
                }
                if (sk->is3DSketch() && pv.waypoints3D.size() >= 2)
                {
                    sk->addSpatialSpline3D(pv.waypoints3D);
                    sk->solveAndDiagnose();
                    pv.resetStroke();
                    emit sketchModified();
                    MxBgfxContext::instance().requestFrame();
                    m_dragMode = DragMode::None;
                    return;
                }
            }
            if (pv.activeTool != SketchDrawTool::SelectAndDrag)
            {
                cancelActiveSketchStroke();
                m_dragMode = DragMode::None;
                return;
            }
        }

        // 中键单击只确认按下时的活动面板，双击适屏不得顺带提交。
        if (ev->button() == Qt::MiddleButton && !m_dragMoved)
        {
            m_dragMode = DragMode::None;
            if (m_pressedPanel)
                m_middleClickTimer.start(QApplication::doubleClickInterval());
            return;
        }

        // Ctrl + 右键单击减选：从当前选择集中移除命中项，不弹出右键菜单
        if (ev->button() == Qt::RightButton && !m_dragMoved && m_pendingPointPickOnRelease && m_pendingPointPickSubtract)
        {
            m_pendingPointPickOnRelease = false;
            m_pendingPointPickSubtract  = false;
            m_dragMode = DragMode::None;
            executeSinglePointPick(ev->pos(), false, true);
            return;
        }

        // 右键轻点（未发生旋转拖拽且无待取消绘制笔划）：弹出上下文快捷菜单
        if (ev->button() == Qt::RightButton && !m_dragMoved)
        {
            m_lastContextMenuLocalPos = ev->pos();
            m_dragMode = DragMode::None;
            emit viewportContextMenuRequested(ev->globalPos());
            return;
        }

        if (ev->button() == Qt::LeftButton && m_suppressReleaseAfterHudOpen)
        {
            m_suppressReleaseAfterHudOpen = false;
            m_pendingPointPickOnRelease   = false;
            m_dragMode = DragMode::None;
            if (isDynamicInputHudVisible())
            {
                m_dynHudFrame->activateWindow();
                m_dynHudEdit->setFocus(Qt::PopupFocusReason);
                if (m_editingDimensionCid != 0 || m_editingFeatureHandle)
                    m_dynHudEdit->selectAll();
            }
            return;
        }

        if (ev->button() == Qt::LeftButton && !m_dragMoved && m_pendingPointPickOnRelease)
        {
            const bool app = m_pendingPointPickAppend;
            const bool sub = m_pendingPointPickSubtract;
            m_pendingPointPickOnRelease = false;
            m_dragMode = DragMode::None;
            executeSinglePointPick(ev->pos(), app, sub);
            return;
        }
        m_pendingPointPickOnRelease = false;
        m_dragMode = DragMode::None;
    }

    void MxBgfxViewport::wheelEvent(QWheelEvent* ev)
    {
        m_middleClickTimer.stop();
        cancelCameraAnimation();
        // 默认迈曦与主流三维 CAD 滚轮方向：滚轮往前滚（angleDelta.y > 0）缩小模型，往后滚（angleDelta.y < 0）放大模型
        float steps = -static_cast<float>(ev->angleDelta().y()) / 120.0f;
        if (std::abs(steps) < 1e-3f && !ev->pixelDelta().isNull())
            steps = -static_cast<float>(ev->pixelDelta().y()) / 60.0f;
        if (std::abs(steps) < 1e-3f)
            return;
        steps = std::clamp(steps, -4.0f, 4.0f);
        if (m_settings.invertWheelZoom)
            steps = -steps;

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
        const MxGeo::BBox3D effBounds = computeEffectiveSceneBounds();
        if (effBounds.isValid())
            m_camera.updateSceneBounds(effBounds);

        QVector3D worldAnchor;
        const QVector3D* anchorPtr = nullptr;
        if (steps > 0.0f && resolveZoomWorldAnchor(pos.toPoint(), worldAnchor))
            anchorPtr = &worldAnchor;
        else if (steps < 0.0f)
            invalidateZoomAnchor();

        m_camera.zoomAtPixel(steps, static_cast<float>(pos.x()), static_cast<float>(pos.y()), width(), height(), anchorPtr);
        m_wheelZoomCooling = true;
        m_wheelHoverDebounceTimer.start();
        emit cameraChanged();
        MxBgfxContext::instance().requestFrame();
        ev->accept();
    }

    bool MxBgfxViewport::forwardSketchKeyPress(QKeyEvent* ev)
    {
        if (!ev)
            return false;
        if (isDynamicInputHudVisible() && routeKeyToDynamicInputHud(ev))
            return true;
        if (!m_selection || !m_selection->activeSketch || !m_selection->activeSketch->isActiveInViewport())
            return false;
        auto* sk = m_selection->activeSketch;
        auto& pv = m_selection->sketchPreview;
        if (sk->is3DSketch() || pv.activeTool == SketchDrawTool::SelectAndDrag)
            return false;
        if (ev->modifiers() & (Qt::ControlModifier | Qt::AltModifier))
            return false;
        const QString txt = ev->text();
        if (!txt.isEmpty() && ((txt[0] >= QLatin1Char('0') && txt[0] <= QLatin1Char('9')) || txt[0] == QLatin1Char('-') || txt[0] == QLatin1Char('.')))
        {
            keyPressEvent(ev);
            return true;
        }
        return false;
    }

    void MxBgfxViewport::keyPressEvent(QKeyEvent* ev)
    {
        if (isDynamicInputHudVisible() && routeKeyToDynamicInputHud(ev))
            return;

        // 草图活动期间快捷键：'A' 切换连续轮廓直线/切向圆弧，Delete 删除选中草图图元，数字键直接触发光标动态尺寸输入！
        if (m_selection && m_selection->activeSketch && m_selection->activeSketch->isActiveInViewport())
        {
            auto* sk = m_selection->activeSketch;
            auto& pv = m_selection->sketchPreview;

            if (ev->key() == Qt::Key_A && !ev->modifiers() && pv.activeTool == SketchDrawTool::DrawProfile && !sk->is3DSketch())
            {
                pv.profileArcMode = !pv.profileArcMode;
                emit sketchStatusMessage(pv.profileArcMode
                    ? QStringLiteral("连续轮廓线：已切换为切向圆弧段，再按 A 键切回直线段")
                    : QStringLiteral("连续轮廓线：已切换为直线段，按 A 键切换切向圆弧段"));
                MxBgfxContext::instance().requestFrame();
                return;
            }

            if ((ev->key() == Qt::Key_Delete || ev->key() == Qt::Key_Backspace)
                && !pv.selectedSketchEntities.empty())
            {
                const auto ids = pv.selectedSketchEntities;
                pv.selectedSketchEntities.clear();
                for (uint32_t eid : ids)
                    sk->solver().removeEntity(eid);
                sk->solveAndDiagnose();
                emit sketchModified();
                emit sketchStatusMessage(QStringLiteral("已删除选中的 %1 个草图图元").arg(ids.size()));
                MxBgfxContext::instance().requestFrame();
                return;
            }

            if (!sk->is3DSketch() && (pv.stepIndex >= 1 || pv.activeTool == SketchDrawTool::DrawCircle)
                && !(ev->modifiers() & (Qt::ControlModifier | Qt::AltModifier)))
            {
                const QString txt = ev->text();
                if (!txt.isEmpty() && ((txt[0] >= QLatin1Char('0') && txt[0] <= QLatin1Char('9')) || txt[0] == QLatin1Char('-') || txt[0] == QLatin1Char('.')))
                {
                    QString prompt = QStringLiteral("精确尺寸:");
                    if (pv.activeTool == SketchDrawTool::DrawLine || pv.activeTool == SketchDrawTool::DrawProfile)
                        prompt = QStringLiteral("长度 L, 角度 =");
                    else if (pv.activeTool == SketchDrawTool::DrawCircle)
                        prompt = pv.circleInputAsDiameter ? QString::fromUtf8("直径 \xC3\x98 / mm =") : QStringLiteral("半径 R / mm =");
                    else if (pv.activeTool == SketchDrawTool::DrawPolygon)
                        prompt = QStringLiteral("半径 R / mm =");
                    else if (pv.activeTool == SketchDrawTool::DrawRectangle || pv.activeTool == SketchDrawTool::DrawCenterRect)
                        prompt = QStringLiteral("宽 W, 高 H =");
                    else if (pv.activeTool == SketchDrawTool::DrawSlot)
                        prompt = (pv.stepIndex == 1) ? QStringLiteral("中心距 L =") : QStringLiteral("槽宽 W =");
                    openDynamicSketchInputHud(prompt, txt, 0, false);
                    return;
                }
            }
        }

        const auto command = MxInput::lookup(ev);
        if (command >= MxInput::Fit && command <= MxInput::Top &&
            !(m_selection && m_selection->activeSketch && m_selection->activeSketch->isActiveInViewport()
              && command != MxInput::Fit)) {
            ev->accept();
            if (ev->isAutoRepeat()) return;
            switch (command) {
            case MxInput::Fit: fitAll(); break;
            case MxInput::IsoY: setStandardView(StandardView::Isometric); break;
            case MxInput::IsoZ: setStandardView(StandardView::IsometricZUp); break;
            case MxInput::Front: setStandardView(StandardView::Front); break;
            case MxInput::Right: setStandardView(StandardView::Right); break;
            case MxInput::Top: setStandardView(StandardView::Top); break;
            default: break;
            }
            return;
        }
        if (ev->key() == Qt::Key_Delete &&
            !(m_selection && m_selection->activeSketch && m_selection->activeSketch->isActiveInViewport()))
        {
            emit deleteSelectionRequested();
            return;
        }
        if (ev->key() == Qt::Key_Return || ev->key() == Qt::Key_Enter)
        {
            if (m_selection && m_selection->activeSketch && m_selection->activeSketch->isActiveInViewport())
            {
                auto* sk = m_selection->activeSketch;
                auto& pv = m_selection->sketchPreview;
                if (!sk->is3DSketch() && pv.waypointsUv.size() >= 2)
                {
                    sk->addSmoothSpline2D(pv.waypointsUv);
                    sk->solveAndDiagnose();
                    pv.resetStroke();
                    emit sketchModified();
                    MxBgfxContext::instance().requestFrame();
                    return;
                }
                if (sk->is3DSketch() && pv.waypoints3D.size() >= 2)
                {
                    sk->addSpatialSpline3D(pv.waypoints3D);
                    sk->solveAndDiagnose();
                    pv.resetStroke();
                    emit sketchModified();
                    MxBgfxContext::instance().requestFrame();
                    return;
                }
            }
        }
        if (ev->key() == Qt::Key_Escape)
        {
            if(m_dragMode==DragMode::GizmoAttach) {
                m_dragMode=DragMode::None;unsetCursor();return;
            }
            if(m_dragMode==DragMode::GizmoDrag && m_selection && m_selection->transformGizmo) {
                auto* gizmo=m_selection->transformGizmo;
                QMatrix4x4 original,discarded;
                const auto node=gizmo->targetNodeId();
                gizmo->endDrag(original,discarded);
                if(m_doc && m_assemblyDragPreview) {
                    m_doc->restorePositions(m_dragStartPositions);
                    m_dragStartPositions={};
                } else if(m_doc && node)m_doc->setNodeWorldTransform(node,original);
                unsetCursor();m_dragMode=DragMode::None;
                emit gizmoTransformCommitted(node,original,original);
                emit statusHintRequested(QStringLiteral("已取消移动，零件已恢复原位。"));
                MxBgfxContext::instance().requestFrame();
                return;
            }
            if (m_pickingCustomRotationCenter)
            {
                m_pickingCustomRotationCenter = false;
                unsetCursor();
                emit rotationCenterChanged(m_settings.rotationCenterMode, resolveOrbitPivotWorld());
                emit statusHintRequested(QStringLiteral("已取消拾取自定义旋转中心"));
                MxBgfxContext::instance().requestFrame();
                return;
            }
            if (m_dragMode == DragMode::BoxSelect || (m_selection && m_selection->boxSelectActive))
            {
                cancelActiveBoxSelect();
                return;
            }
            if (m_selection && m_selection->activeSketch && m_selection->activeSketch->isActiveInViewport()
                && (m_selection->sketchPreview.activeTool != SketchDrawTool::SelectAndDrag
                    || !m_selection->sketchPreview.selectedSketchEntities.empty()))
            {
                if (m_selection->sketchPreview.activeTool != SketchDrawTool::SelectAndDrag)
                {
                    cancelActiveSketchStroke();
                }
                else
                {
                    m_selection->sketchPreview.selectedSketchEntities.clear();
                    MxBgfxContext::instance().requestFrame();
                }
                return;
            }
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

    void MxBgfxViewport::focusOutEvent(QFocusEvent* ev)
    {
        QWidget::focusOutEvent(ev);
        resetMiddleGesture();
        if (m_dragMode == DragMode::BoxSelect || (m_selection && m_selection->boxSelectActive))
            cancelActiveBoxSelect();
        if (m_settings.orbitPivotIndicatorActive)
        {
            m_settings.orbitPivotIndicatorActive = false;
            MxBgfxContext::instance().requestFrame();
        }
    }

    void MxBgfxViewport::hideEvent(QHideEvent* ev)
    {
        QWidget::hideEvent(ev);
        resetMiddleGesture();
        if (m_dragMode == DragMode::BoxSelect || (m_selection && m_selection->boxSelectActive))
            cancelActiveBoxSelect();
        m_settings.orbitPivotIndicatorActive = false;
    }
} // namespace MxRender
