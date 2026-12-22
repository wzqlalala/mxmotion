#include "UiShell/MxParamWidgets.h"
#include "MotionWorkbench/MotionFunctionTemplates.h"

#include "PluginBridge/MxHostProviders.h"
#include "UiMetrics.h"
#include "UiPalette.h"

#include <QCompleter>
#include <QDialog>
#include <QEvent>
#include <QPainter>
#include <QPainterPath>
#include <QLocale>
#include <QStylePainter>
#include <QRegularExpression>
#include <QStringListModel>
#include <QTextCursor>
#include <QtMath>

#include <algorithm>
#include <cmath>

using namespace MxFunctions;

namespace MxUi
{
    namespace
    {
        constexpr int kPartNodeIdRole = Qt::UserRole + 101;

        QString formatNum(double v, int prec = 3)
        {
            if (std::abs(v) < 1.0e-11)
                v = 0.0;
            return QString::number(v, 'g', std::max(4, prec + 2));
        }

        QString topoFilterPrompt(MxRender::PickFilterMode mode)
        {
            switch (mode)
            {
            case MxRender::PickFilterMode::FaceOnly:   return QStringLiteral("点击视口拾取曲面");
            case MxRender::PickFilterMode::EdgeOnly:   return QStringLiteral("点击视口拾取拓扑边");
            case MxRender::PickFilterMode::VertexOnly: return QStringLiteral("点击视口拾取顶点");
            case MxRender::PickFilterMode::PartOnly:   return QStringLiteral("点击视口拾取实体部件");
            default:                                   return QStringLiteral("点击视口拾取几何对象");
            }
        }
    } // namespace

    // =========================================================================
    // 1. MxPickTargetHub
    // =========================================================================
    MxPickTargetHub& MxPickTargetHub::instance()
    {
        static MxPickTargetHub s_hub;
        return s_hub;
    }

    void MxPickTargetHub::activateReceiver(QObject* owner,
                                           PickCallback onPick,
                                           DeactivateCallback onDeactivate,
                                           MxRender::PickFilterMode preferredFilter)
    {
        if (m_activeOwner && m_activeOwner.data() != owner)
        {
            auto prevDeact = std::move(m_onDeactivate);
            m_activeOwner = nullptr;
            m_onPick = nullptr;
            m_onDeactivate = nullptr;
            if (prevDeact)
                prevDeact();
        }
        m_activeOwner = owner;
        m_onPick = std::move(onPick);
        m_onDeactivate = std::move(onDeactivate);
        m_activeFilter = preferredFilter;
        if (m_filterSync)
            m_filterSync(preferredFilter);
        syncViewportPickerHighlights();
    }

    void MxPickTargetHub::deactivateReceiver(const QObject* owner)
    {
        if (m_activeOwner && m_activeOwner.data() == owner)
        {
            auto prevDeact = std::move(m_onDeactivate);
            m_activeOwner = nullptr;
            m_onPick = nullptr;
            m_onDeactivate = nullptr;
            m_activeFilter = MxRender::PickFilterMode::SmartAll;
            if (m_filterSync)
                m_filterSync(MxRender::PickFilterMode::SmartAll);
            if (prevDeact)
                prevDeact();
            syncViewportPickerHighlights();
        }
    }

    void MxPickTargetHub::clearActiveReceiver()
    {
        auto prevDeact = std::move(m_onDeactivate);
        m_activeOwner = nullptr;
        m_onPick = nullptr;
        m_onDeactivate = nullptr;
        m_activeFilter = MxRender::PickFilterMode::SmartAll;
        if (m_filterSync)
            m_filterSync(MxRender::PickFilterMode::SmartAll);
        if (prevDeact)
            prevDeact();
        syncViewportPickerHighlights();
    }

    void MxPickTargetHub::registerHighlightContributor(QObject* owner, HighlightProvider provider)
    {
        if (!owner || !provider)
            return;
        for (auto& c : m_contributors)
        {
            if (c.owner.data() == owner)
            {
                c.provider = std::move(provider);
                return;
            }
        }
        m_contributors.push_back({owner, std::move(provider)});
        connect(owner, &QObject::destroyed, this, [this](QObject* dead) {
            unregisterHighlightContributor(dead);
        });
    }

    void MxPickTargetHub::unregisterHighlightContributor(const QObject* owner)
    {
        if (!owner)
            return;
        const std::size_t prevN = m_contributors.size();
        m_contributors.erase(
            std::remove_if(m_contributors.begin(), m_contributors.end(),
                           [owner](const ContributorEntry& e) { return e.owner.isNull() || e.owner.data() == owner; }),
            m_contributors.end());
        if (m_contributors.size() != prevN)
            syncViewportPickerHighlights();
    }

    void MxPickTargetHub::clearContributorsInSubtree(const QObject* subtreeRoot)
    {
        if (!subtreeRoot)
            return;
        auto belongsToRoot = [subtreeRoot](const QObject* obj) -> bool {
            for (const QObject* cur = obj; cur != nullptr; cur = cur->parent())
            {
                if (cur == subtreeRoot)
                    return true;
            }
            return false;
        };
        m_contributors.erase(
            std::remove_if(m_contributors.begin(), m_contributors.end(),
                           [&](const ContributorEntry& e) { return e.owner.isNull() || belongsToRoot(e.owner.data()); }),
            m_contributors.end());
        if (m_selState && m_contributors.empty())
        {
            for (uint32_t nid : m_contributorBoxNodes)
                m_selState->partBoxHighlights.erase(nid);
            m_contributorBoxNodes.clear();
            for (uint32_t nid : m_contributorSurfaceNodes)
                m_selState->partSurfaceHighlights.erase(nid);
            m_contributorSurfaceNodes.clear();
            m_selState->selectedHits.clear();
            m_selState->tempTopoHighlights.clear();
            m_selState->hasActivePickerPoint = false;
            MxRender::MxBgfxContext::instance().requestFrame();
        }
        else
        {
            syncViewportPickerHighlights();
        }
    }

    void MxPickTargetHub::syncViewportPickerHighlights()
    {
        if (!m_selState)
            return;

        m_contributors.erase(
            std::remove_if(m_contributors.begin(), m_contributors.end(),
                           [](const ContributorEntry& e) { return e.owner.isNull() || !e.provider; }),
            m_contributors.end());

        for (uint32_t nid : m_contributorBoxNodes)
            m_selState->partBoxHighlights.erase(nid);
        m_contributorBoxNodes.clear();
        for (uint32_t nid : m_contributorSurfaceNodes)
            m_selState->partSurfaceHighlights.erase(nid);
        m_contributorSurfaceNodes.clear();

        if (m_contributors.empty() && m_activeOwner.isNull())
        {
            m_selState->tempTopoHighlights.clear();
            m_selState->hasActivePickerPoint = false;
            return;
        }

        auto isPickerShownInPanel = [](const QObject* obj) -> bool {
            const auto* w = qobject_cast<const QWidget*>(obj);
            if (!w)
                return true;
            for (const QWidget* cur = w; cur != nullptr; cur = cur->parentWidget())
            {
                if (cur->isHidden())
                    return false;
                if (qobject_cast<const MxActionPanelFrame*>(cur))
                    break;
            }
            return true;
        };

        m_selState->selectedHits.clear();
        m_selState->tempTopoHighlights.clear();
        m_selState->hasActivePickerPoint = false;

        std::vector<uint32_t> activeWireBoxNodes;
        std::vector<std::pair<uint32_t, QColor>> activeRoleSurfaceNodes;

        for (const auto& entry : m_contributors)
        {
            QObject* owner = entry.owner.data();
            if (!owner || !isPickerShownInPanel(owner))
                continue;
            const PickerHighlightSnapshot snap = entry.provider();
            const bool isActive = (!m_activeOwner.isNull() && m_activeOwner.data() == owner);
            if (isActive)
            {
                if (snap.partAsRoleSurface)
                {
                    const QColor surfCol = snap.activeSurfaceColor.isValid()
                        ? snap.activeSurfaceColor
                        : snap.inactiveTempColor;
                    for (const auto& h : snap.pickedTopoHits)
                    {
                        if (!h.isValid() || h.instanceNodeId == 0)
                            continue;
                        activeRoleSurfaceNodes.emplace_back(h.instanceNodeId, surfCol);
                    }
                }
                else
                {
                    for (const auto& h : snap.pickedTopoHits)
                    {
                        if (!h.isValid())
                            continue;
                        if (std::find(m_selState->selectedHits.begin(), m_selState->selectedHits.end(), h) == m_selState->selectedHits.end())
                            m_selState->selectedHits.push_back(h);
                        if (snap.tempPartAsWireBox && h.instanceNodeId > 0)
                            activeWireBoxNodes.push_back(h.instanceNodeId);
                    }
                }
                for (const auto& th : snap.extraTempTopoHits)
                {
                    if (th.isValid())
                        m_selState->tempTopoHighlights.push_back({owner, th, snap.inactiveTempColor});
                }
                if (snap.hasActivePoint)
                {
                    m_selState->hasActivePickerPoint   = true;
                    m_selState->activePickerPointWorld = snap.activePointWorld;
                }
            }
            else if (snap.showTempTopoWhenInactive)
            {
                if (snap.partAsRoleSurface)
                {
                    for (const auto& h : snap.pickedTopoHits)
                    {
                        if (h.isValid() && h.instanceNodeId > 0)
                        {
                            m_selState->partSurfaceHighlights[h.instanceNodeId] = snap.inactiveTempColor;
                            m_contributorSurfaceNodes.push_back(h.instanceNodeId);
                        }
                    }
                }
                else if (snap.tempPartAsWireBox)
                {
                    for (const auto& h : snap.pickedTopoHits)
                    {
                        if (h.isValid() && h.instanceNodeId > 0)
                        {
                            m_selState->partBoxHighlights[h.instanceNodeId] = snap.inactiveTempColor;
                            m_contributorBoxNodes.push_back(h.instanceNodeId);
                        }
                    }
                }
                else
                {
                    for (const auto& h : snap.pickedTopoHits)
                    {
                        if (h.isValid())
                            m_selState->tempTopoHighlights.push_back({owner, h, snap.inactiveTempColor});
                    }
                }
                for (const auto& th : snap.extraTempTopoHits)
                {
                    if (th.isValid())
                        m_selState->tempTopoHighlights.push_back({owner, th, snap.inactiveTempColor});
                }
            }
        }
        // 激活态角色三维表面高亮最后覆写，确保当前激活选体器始终呈现高对比度角色焦点色
        for (const auto& kv : activeRoleSurfaceNodes)
        {
            m_selState->partSurfaceHighlights[kv.first] = kv.second;
            m_contributorSurfaceNodes.push_back(kv.first);
        }
        for (uint32_t nid : activeWireBoxNodes)
        {
            m_selState->partBoxHighlights[nid] = QColor(255, 143, 13);
            m_contributorBoxNodes.push_back(nid);
        }
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    bool MxPickTargetHub::isOwnedBySubtree(const QObject* subtreeRoot) const
    {
        if (!subtreeRoot || m_activeOwner.isNull())
            return false;
        for (const QObject* cur = m_activeOwner.data(); cur != nullptr; cur = cur->parent())
        {
            if (cur == subtreeRoot)
                return true;
        }
        return false;
    }

    void MxPickTargetHub::clearReceiverIfOwnedBySubtree(const QObject* subtreeRoot)
    {
        if (isOwnedBySubtree(subtreeRoot))
            clearActiveReceiver();
    }

    MxPickTargetHub::SavedSession MxPickTargetHub::detachIfOwnedBySubtree(const QObject* subtreeRoot)
    {
        SavedSession out;
        if (!isOwnedBySubtree(subtreeRoot))
            return out;
        out.owner        = m_activeOwner;
        out.onPick       = std::move(m_onPick);
        out.onDeactivate = std::move(m_onDeactivate);
        out.filter       = m_activeFilter;
        m_activeOwner    = nullptr;
        m_onPick         = nullptr;
        m_onDeactivate   = nullptr;
        m_activeFilter   = MxRender::PickFilterMode::SmartAll;
        return out;
    }

    void MxPickTargetHub::restoreDetachedSession(SavedSession&& session)
    {
        if (!session.isValid())
            return;
        if (m_activeOwner && m_activeOwner.data() != session.owner.data())
        {
            auto prevDeact = std::move(m_onDeactivate);
            m_activeOwner  = nullptr;
            m_onPick       = nullptr;
            m_onDeactivate = nullptr;
            if (prevDeact)
                prevDeact();
        }
        m_activeOwner  = session.owner;
        m_onPick       = std::move(session.onPick);
        m_onDeactivate = std::move(session.onDeactivate);
        m_activeFilter = session.filter;
        if (m_filterSync)
            m_filterSync(m_activeFilter);
        syncViewportPickerHighlights();
    }

    bool MxPickTargetHub::dispatchViewportHit(const MxGeo::MxAssemblyDocument& doc,
                                              const MxGeo::SmartPickHit& hit,
                                              float explosionFactor)
    {
        if (!m_activeOwner || !m_onPick || !hit.isValid())
            return false;
        return m_onPick(doc, hit, explosionFactor);
    }

    // =========================================================================
    // 2. MxActionPanelFrame
    // =========================================================================
    MxActionPanelFrame::MxActionPanelFrame(const QString& panelTitle,
                                           bool showApplyButton,
                                           QWidget* parent)
        : MechMainWindow::mPanelBase(parent)
    {
        setTitle(panelTitle);
        setEditing(true);
        setObjectName(QStringLiteral("mxActionPanelFrame"));

        auto* rootLay = new QVBoxLayout(this);
        rootLay->setContentsMargins(0, 0, 0, 0);
        rootLay->setSpacing(0);

        // 顶部简洁操作标题栏（仅对带确定/取消提交栏的建模面板按需显示；多体实时参数面板默认隐藏以 1:1 对齐原版参数停靠栏）
        m_headerBar = new QWidget(this);
        m_headerBar->setObjectName(QStringLiteral("mxActionPanelHeader"));
        m_headerBar->setFixedHeight(UiMetrics::foldHeaderHeight() + 4);
        m_headerBar->setStyleSheet(QStringLiteral(
            "#mxActionPanelHeader { background-color:%1; border-bottom:1px solid %2; }")
            .arg(UiPalette::headerHex(), UiPalette::borderHex()));
        auto* hLay = new QHBoxLayout(m_headerBar);
        hLay->setContentsMargins(UiMetrics::fieldInset(), 0, UiMetrics::fieldInset(), 0);
        hLay->setSpacing(6);

        m_headerTitleLbl = new QLabel(panelTitle, m_headerBar);
        m_headerTitleLbl->setStyleSheet(QStringLiteral(
            "font-family:'%3'; font-weight:400; font-size:%1px; color:%2; background:transparent;")
            .arg(UiMetrics::bodyFontSize())
            .arg(UiPalette::textHex(), UiMetrics::uiFontFamily()));
        hLay->addWidget(m_headerTitleLbl, 1);

        auto* closeIconBtn = new QToolButton(m_headerBar);
        closeIconBtn->setText(QStringLiteral("×"));
        closeIconBtn->setToolTip(QStringLiteral("关闭当前参数面板，快捷键 Esc"));
        closeIconBtn->setFixedSize(22, 22);
        closeIconBtn->setStyleSheet(QStringLiteral(
            "QToolButton { border:none; background:transparent; font-size:15px; font-weight:bold; color:%1; }"
            "QToolButton:hover { background-color:%2; border-radius:3px; }")
            .arg(UiPalette::mutedHex(), UiPalette::panelHex()));
        hLay->addWidget(closeIconBtn);
        rootLay->addWidget(m_headerBar);

        // 中部折叠分组滚动区
        m_scrollArea = new QScrollArea(this);
        m_scrollArea->setWidgetResizable(true);
        m_scrollArea->setFrameShape(QFrame::NoFrame);
        m_scrollArea->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

        m_bodyHost = new QWidget(m_scrollArea);
        m_bodyHost->setObjectName(QStringLiteral("mxActionPanelBody"));
        m_bodyHost->setMinimumWidth(0);
        m_bodyLayout = new QVBoxLayout(m_bodyHost);
        m_bodyLayout->setContentsMargins(2, 2, 2, 6);
        m_bodyLayout->setSpacing(4);
        m_bodyLayout->addStretch(1);
        m_scrollArea->setWidget(m_bodyHost);
        if (m_scrollArea->viewport())
            m_scrollArea->viewport()->installEventFilter(this);
        rootLay->addWidget(m_scrollArea, 1);

        // 底部固定操作栏：确定 | 应用 | 取消
        m_commitBar = new QWidget(this);
        m_commitBar->setObjectName(QStringLiteral("mxActionPanelCommitBar"));
        m_commitBar->setStyleSheet(QStringLiteral(
            "#mxActionPanelCommitBar { background-color:%1; border-top:1px solid %2; }")
            .arg(UiPalette::surfaceHex(), UiPalette::borderHex()));
        m_commitLayout = new QHBoxLayout(m_commitBar);
        m_commitLayout->setContentsMargins(8, 6, 8, 6);
        m_commitLayout->setSpacing(6);

        m_okBtn = new QPushButton(QStringLiteral("确定"), m_commitBar);
        m_okBtn->setObjectName(QStringLiteral("mxPanelOkBtn"));
        m_okBtn->setFixedHeight(UiMetrics::controlHeight());
        m_okBtn->setMinimumWidth(44);
        m_okBtn->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        m_okBtn->setToolTip(QStringLiteral("确认应用当前参数并关闭面板，快捷键 Enter"));
        m_okBtn->setStyleSheet(QStringLiteral(
            "QPushButton#mxPanelOkBtn { width:auto; min-width:44px; background-color:%1; color:#FFFFFF; border:1px solid %1; font-weight:600; padding:0 8px; }"
            "QPushButton#mxPanelOkBtn:hover { background-color:%2; border-color:%2; }")
            .arg(UiPalette::primaryHex(), UiPalette::focusHex()));

        m_applyBtn = new QPushButton(QStringLiteral("应用"), m_commitBar);
        m_applyBtn->setObjectName(QStringLiteral("mxPanelApplyBtn"));
        m_applyBtn->setFixedHeight(UiMetrics::controlHeight());
        m_applyBtn->setMinimumWidth(44);
        m_applyBtn->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        m_applyBtn->setStyleSheet(QStringLiteral("QPushButton#mxPanelApplyBtn { width:auto; min-width:44px; padding:0 8px; }"));
        m_applyBtn->setToolTip(QStringLiteral("立即应用当前参数并保持面板开启以便继续创建或调整"));
        m_applyBtn->setVisible(showApplyButton);

        m_cancelBtn = new QPushButton(QStringLiteral("取消"), m_commitBar);
        m_cancelBtn->setObjectName(QStringLiteral("mxPanelCancelBtn"));
        m_cancelBtn->setFixedHeight(UiMetrics::controlHeight());
        m_cancelBtn->setMinimumWidth(44);
        m_cancelBtn->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        m_cancelBtn->setStyleSheet(QStringLiteral("QPushButton#mxPanelCancelBtn { width:auto; min-width:44px; padding:0 8px; }"));
        m_cancelBtn->setToolTip(QStringLiteral("放弃未提交修改并关闭当前面板，快捷键 Esc"));

        m_commitLayout->addWidget(m_okBtn, 1);
        if (showApplyButton)
            m_commitLayout->addWidget(m_applyBtn, 1);
        m_commitLayout->addWidget(m_cancelBtn, 1);
        rootLay->addWidget(m_commitBar);

        auto triggerCancel = [this] {
            if (m_onCancel)
                m_onCancel();
            runTeardownOnce();
            if (auto* ph = MechCommon::panelHostRef())
                ph->unEditInfoWindow();
        };

        connect(closeIconBtn, &QToolButton::clicked, this, triggerCancel);
        connect(m_cancelBtn, &QPushButton::clicked, this, triggerCancel);
        bindShortcut(QKeySequence(Qt::Key_Escape), triggerCancel);

        connect(m_okBtn, &QPushButton::clicked, this, [this] {
            bool ok = true;
            if (m_onCommit)
                ok = m_onCommit(true);
            if (ok)
            {
                runTeardownOnce();
                if (auto* ph = MechCommon::panelHostRef())
                    ph->unEditInfoWindow();
            }
        });

        connect(m_applyBtn, &QPushButton::clicked, this, [this] {
            if (m_onCommit)
                m_onCommit(false);
        });
    }

    MxActionPanelFrame::~MxActionPanelFrame()
    {
        runTeardownOnce();
    }

    bool MxActionPanelFrame::eventFilter(QObject* watched, QEvent* event)
    {
        if (m_scrollArea && m_bodyHost && watched == m_scrollArea->viewport() &&
            event && (event->type() == QEvent::Resize || event->type() == QEvent::Show))
        {
            const int vw = m_scrollArea->viewport()->width();
            if (vw > 40)
                m_bodyHost->setMaximumWidth(vw);
        }
        return MechMainWindow::mPanelBase::eventFilter(watched, event);
    }

    void MxActionPanelFrame::setPanelHeaderTitle(const QString& title)
    {
        setTitle(title);
        if (m_headerTitleLbl)
            m_headerTitleLbl->setText(title);
    }

    void MxActionPanelFrame::addSection(MechMainWindow::FoldSection* section)
    {
        if (!section || !m_bodyLayout)
            return;
        const int idx = std::max(0, m_bodyLayout->count() - 1);
        m_bodyLayout->insertWidget(idx, section);
    }

    void MxActionPanelFrame::setCommitCallbacks(std::function<bool(bool)> onCommit,
                                                std::function<void()> onCancel)
    {
        m_onCommit = std::move(onCommit);
        m_onCancel = std::move(onCancel);
    }

    void MxActionPanelFrame::setTeardownCallback(std::function<void()> onTeardown)
    {
        m_onTeardown = std::move(onTeardown);
    }

    QPushButton* MxActionPanelFrame::addExtraActionButton(const QString& text, std::function<void()> onClick)
    {
        auto* btn = new QPushButton(text, m_commitBar);
        btn->setFixedHeight(UiMetrics::controlHeight());
        btn->setToolTip(text);
        const int insertIdx = std::max(0, m_commitLayout->count() - 1);
        m_commitLayout->insertWidget(insertIdx, btn, 1);
        if (onClick)
            connect(btn, &QPushButton::clicked, this, std::move(onClick));
        return btn;
    }

    void MxActionPanelFrame::setHeaderBarVisible(bool visible)
    {
        m_headerExplicitlySet = true;
        if (m_headerBar)
            m_headerBar->setVisible(visible);
    }

    void MxActionPanelFrame::setCommitBarVisible(bool visible)
    {
        if (m_commitBar)
            m_commitBar->setVisible(visible);
        // 原版参数停靠栏内无内部重复标题条：当隐藏底部提交栏时默认同步收起内部标题条
        if (!visible && !m_headerExplicitlySet && m_headerBar)
            m_headerBar->setVisible(false);
    }

    void MxActionPanelFrame::hideEvent(QHideEvent* event)
    {
        MechMainWindow::mPanelBase::hideEvent(event);
    }

    void MxActionPanelFrame::runTeardownOnce()
    {
        if (m_tornDown)
            return;
        m_tornDown = true;
        setEditing(false);
        MxPickTargetHub::instance().clearReceiverIfOwnedBySubtree(this);
        MxPickTargetHub::instance().clearContributorsInSubtree(this);
        if (m_onTeardown)
            m_onTeardown();
    }

    // =========================================================================
    // 3. MxPartAssignmentWidget（1:1 复刻 mMotionBodyPanel 运动体对象多部件分配器）
    // =========================================================================
    MxPartAssignmentWidget::MxPartAssignmentWidget(const MxGeo::MxAssemblyDocument* doc,
                                                   MxRender::SceneSelectionState* selState,
                                                   QWidget* parent)
        : QWidget(parent)
        , m_doc(doc)
        , m_selState(selState)
    {
        auto* outerLay = new QVBoxLayout(this);
        outerLay->setContentsMargins(0, 0, 0, 0);
        outerLay->setSpacing(4);

        auto* gridWrap = new QWidget(this);
        auto* assignLayout = new QGridLayout(gridWrap);
        assignLayout->setContentsMargins(0, 0, 0, 0);
        assignLayout->setHorizontalSpacing(4);
        assignLayout->setVerticalSpacing(4);

        m_listAssignPart = new QListWidget(gridWrap);
        m_listAssignPart->setObjectName(QStringLiteral("mxAssignedPartList"));
        m_listAssignPart->setSelectionMode(QAbstractItemView::ExtendedSelection);
        m_listAssignPart->setMinimumHeight(132);
        m_listAssignPart->setMaximumHeight(180);

        auto makeSideBtn = [gridWrap](const char* iconPath, const QString& tip) {
            auto* b = new QToolButton(gridWrap);
            b->setIcon(QIcon(QString::fromLatin1(iconPath)));
            b->setIconSize(QSize(16, 16));
            b->setFixedSize(26, 26);
            b->setToolTip(tip);
            return b;
        };

        m_btnAllPart    = makeSideBtn(":/mMainWidgets/Icon/xuanzequanbu.png", QStringLiteral("全部部件"));
        m_btnAddPart    = makeSideBtn(":/mMainWidgets/Icon/daoru3x.png",      QStringLiteral("增加部件，点击视口部件或输入名称自动补全"));
        m_btnReducePart = makeSideBtn(":/mMainWidgets/Icon/minimize3x.png",   QStringLiteral("减少部件"));
        m_btnClearPart  = makeSideBtn(":/mMainWidgets/Icon/shanchu3x.png",    QStringLiteral("清空部件"));

        assignLayout->addWidget(m_listAssignPart, 0, 0, 8, 7);
        assignLayout->addWidget(m_btnAllPart,    0, 7);
        assignLayout->addWidget(m_btnAddPart,    1, 7);
        assignLayout->addWidget(m_btnReducePart, 2, 7);
        assignLayout->addWidget(m_btnClearPart,  3, 7);
        outerLay->addWidget(gridWrap);

        // 行内名称检索自动补全输入条（点击“增加部件”展开，支持回车立即加入列表）
        m_inlineSearchEdit = new QLineEdit(this);
        m_inlineSearchEdit->setPlaceholderText(QStringLiteral("输入部件名称检索回车添加，或直接点击三维视口部件…"));
        m_inlineSearchEdit->setVisible(false);
        if (m_doc)
        {
            QStringList leafNames;
            for (const auto& n : m_doc->nodes())
            {
                if (!n.isSubAssembly && n.protoId > 0)
                    leafNames << n.name;
            }
            auto* comp = new QCompleter(leafNames, m_inlineSearchEdit);
            comp->setCaseSensitivity(Qt::CaseInsensitive);
            comp->setFilterMode(Qt::MatchContains);
            m_inlineSearchEdit->setCompleter(comp);
        }
        outerLay->addWidget(m_inlineSearchEdit);

        m_listAssignPart->installEventFilter(this);
        m_listAssignPart->viewport()->installEventFilter(this);
        m_inlineSearchEdit->installEventFilter(this);

        connect(m_btnAllPart,    &QToolButton::clicked, this, &MxPartAssignmentWidget::addAllLeafParts);
        connect(m_btnAddPart,    &QToolButton::clicked, this, &MxPartAssignmentWidget::openInlineCompleterAddRow);
        connect(m_btnReducePart, &QToolButton::clicked, this, &MxPartAssignmentWidget::removeSelectedParts);
        connect(m_btnClearPart,  &QToolButton::clicked, this, &MxPartAssignmentWidget::clearAllParts);

        connect(m_listAssignPart, &QListWidget::itemSelectionChanged, this, [this] {
            refreshSurfaceHighlights();
        });

        connect(m_inlineSearchEdit, &QLineEdit::returnPressed, this, [this] {
            if (!m_doc)
                return;
            const QString target = m_inlineSearchEdit->text().trimmed();
            if (target.isEmpty())
                return;
            for (const auto& n : m_doc->nodes())
            {
                if (!n.isSubAssembly && n.protoId > 0 &&
                    n.name.compare(target, Qt::CaseInsensitive) == 0)
                {
                    toggleOrAddPartFromViewport(n.nodeId);
                    m_inlineSearchEdit->clear();
                    return;
                }
            }
        });

        updateActiveBorderStyle(false);
    }

    MxPartAssignmentWidget::~MxPartAssignmentWidget()
    {
        MxPickTargetHub::instance().deactivateReceiver(this);
        clearSurfaceHighlights();
    }

    bool MxPartAssignmentWidget::eventFilter(QObject* watched, QEvent* event)
    {
        if (event && (watched == m_listAssignPart ||
                      watched == m_listAssignPart->viewport() ||
                      watched == m_inlineSearchEdit) &&
            (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::FocusIn))
        {
            if (!m_pickActive || !MxPickTargetHub::instance().isActiveOwner(this))
                activatePickSession();
        }
        return QWidget::eventFilter(watched, event);
    }

    void MxPartAssignmentWidget::setAssignedNodeIds(const std::vector<uint32_t>& nodeIds)
    {
        QSignalBlocker blocker(m_listAssignPart);
        m_listAssignPart->clear();
        if (!m_doc)
            return;

        for (uint32_t nid : nodeIds)
        {
            const MxGeo::AssemblyNode* n = m_doc->node(nid);
            if (!n || n->isSubAssembly)
                continue;
            auto* item = new QListWidgetItem(QIcon(QStringLiteral(":/mMainWidgets/Icon/BrowserTree/part.png")),
                                             n->name, m_listAssignPart);
            item->setData(kPartNodeIdRole, static_cast<uint>(nid));
        }
        refreshSurfaceHighlights();
    }

    std::vector<uint32_t> MxPartAssignmentWidget::assignedNodeIds() const
    {
        std::vector<uint32_t> out;
        out.reserve(static_cast<std::size_t>(m_listAssignPart->count()));
        for (int i = 0; i < m_listAssignPart->count(); ++i)
        {
            const uint32_t nid = m_listAssignPart->item(i)->data(kPartNodeIdRole).toUInt();
            if (nid != 0 && std::find(out.begin(), out.end(), nid) == out.end())
                out.push_back(nid);
        }
        return out;
    }

    void MxPartAssignmentWidget::activatePickSession()
    {
        m_pickActive = true;
        updateActiveBorderStyle(true);
        emit pickSessionActivated();

        MxPickTargetHub::instance().activateReceiver(
            this,
            [this](const MxGeo::MxAssemblyDocument& /*doc*/, const MxGeo::SmartPickHit& hit, float /*exp*/) -> bool {
                if (hit.instanceNodeId == 0)
                    return false;
                toggleOrAddPartFromViewport(hit.instanceNodeId);
                return true;
            },
            [this] {
                m_pickActive = false;
                updateActiveBorderStyle(false);
            },
            MxRender::PickFilterMode::SmartAll);
        refreshSurfaceHighlights();
    }

    void MxPartAssignmentWidget::deactivatePickSession()
    {
        m_pickActive = false;
        updateActiveBorderStyle(false);
        MxPickTargetHub::instance().deactivateReceiver(this);
    }

    void MxPartAssignmentWidget::clearSurfaceHighlights()
    {
        if (m_selState && (!m_selState->partSurfaceHighlights.empty() || !m_selState->partBoxHighlights.empty()))
        {
            m_selState->partSurfaceHighlights.clear();
            m_selState->partBoxHighlights.clear();
            MxRender::MxBgfxContext::instance().requestFrame();
        }
    }

    void MxPartAssignmentWidget::refreshSurfaceHighlights()
    {
        if (!m_selState)
            return;
        m_selState->partSurfaceHighlights.clear();
        m_selState->partBoxHighlights.clear();

        // 1:1 原版 mMotionBodyPanel / mMotionPartSurfaceHighlight：
        // 运动体与批量定义运动体严格采用纯三维表面高亮（抑制 PartAABB 线框包围盒），已分配部件暖橙色、列表选中部件亮青蓝色
        const QColor assignedOrange(255, 145, 50);
        const QColor activeItemCyan(0, 150, 255);

        for (int i = 0; i < m_listAssignPart->count(); ++i)
        {
            auto* it = m_listAssignPart->item(i);
            const uint32_t nid = it->data(kPartNodeIdRole).toUInt();
            if (nid != 0)
            {
                const QColor c = it->isSelected() ? activeItemCyan : assignedOrange;
                m_selState->partSurfaceHighlights[nid] = c;
            }
        }
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    void MxPartAssignmentWidget::updateActiveBorderStyle(bool active)
    {
        const QString borderCol = active ? QStringLiteral("rgba(255, 140, 0, 220)") : UiPalette::borderHex();
        const int borderPx = active ? 2 : 1;
        m_listAssignPart->setStyleSheet(QStringLiteral(
            "QListWidget#mxAssignedPartList { background-color:%1; color:%2; border:%3px solid %4; border-radius:%5px; }"
            "QListWidget#mxAssignedPartList::item { height:22px; padding-left:4px; }"
            "QListWidget#mxAssignedPartList::item:selected { background-color:%6; color:%2; }")
            .arg(UiPalette::surfaceHex(), UiPalette::textHex())
            .arg(borderPx)
            .arg(borderCol)
            .arg(UiMetrics::zoneRadius())
            .arg(UiPalette::selectedHex()));
    }

    void MxPartAssignmentWidget::addAllLeafParts()
    {
        if (!m_doc)
            return;
        activatePickSession();
        std::vector<uint32_t> allLeaves;
        for (const auto& n : m_doc->nodes())
        {
            if (!n.isSubAssembly && n.protoId > 0)
                allLeaves.push_back(n.nodeId);
        }
        setAssignedNodeIds(allLeaves);
        emit assignedPartsChanged();
    }

    void MxPartAssignmentWidget::openInlineCompleterAddRow()
    {
        activatePickSession();
        m_inlineSearchEdit->setVisible(!m_inlineSearchEdit->isVisible());
        if (m_inlineSearchEdit->isVisible())
            m_inlineSearchEdit->setFocus();
    }

    void MxPartAssignmentWidget::removeSelectedParts()
    {
        activatePickSession();
        const auto selected = m_listAssignPart->selectedItems();
        if (selected.isEmpty() && m_listAssignPart->count() > 0)
        {
            delete m_listAssignPart->takeItem(m_listAssignPart->count() - 1);
        }
        else
        {
            for (QListWidgetItem* item : selected)
                delete m_listAssignPart->takeItem(m_listAssignPart->row(item));
        }
        refreshSurfaceHighlights();
        emit assignedPartsChanged();
    }

    void MxPartAssignmentWidget::clearAllParts()
    {
        activatePickSession();
        m_listAssignPart->clear();
        refreshSurfaceHighlights();
        emit assignedPartsChanged();
    }

    void MxPartAssignmentWidget::toggleOrAddPartFromViewport(uint32_t nodeId)
    {
        if (!m_doc || nodeId == 0)
            return;
        const MxGeo::AssemblyNode* n = m_doc->node(nodeId);
        if (!n || n->isSubAssembly)
            return;

        for (int i = 0; i < m_listAssignPart->count(); ++i)
        {
            if (m_listAssignPart->item(i)->data(kPartNodeIdRole).toUInt() == nodeId)
            {
                // 若已存在则选中并提示或再次点击移除
                delete m_listAssignPart->takeItem(i);
                refreshSurfaceHighlights();
                emit assignedPartsChanged();
                return;
            }
        }

        auto* item = new QListWidgetItem(QIcon(QStringLiteral(":/mMainWidgets/Icon/BrowserTree/part.png")),
                                         n->name, m_listAssignPart);
        item->setData(kPartNodeIdRole, static_cast<uint>(nodeId));
        m_listAssignPart->clearSelection();
        item->setSelected(true);
        refreshSurfaceHighlights();
        emit assignedPartsChanged();
    }

    // =========================================================================
    // 4. MxPointPickerWidget（1:1 还原 mPointPickerWidget：请选择框 + 单行逗号分隔 x, y, z 坐标框）
    // =========================================================================
    bool paintFittedNumbers(QLineEdit* edit, const QStyleOptionFrame& frame, const QStringList& numbers)
    {
        if (edit->hasFocus() || edit->isModified() || edit->hasSelectedText())
            return false;
        QRect area = edit->style()->subElementRect(QStyle::SE_LineEditContents, &frame, edit)
            .marginsRemoved(edit->textMargins()).adjusted(2, 0, -2, 0);
        const auto metrics = edit->fontMetrics();
        if (metrics.horizontalAdvance(edit->text()) <= area.width())
            return false;

        // 对坐标使用相同的有效位数，优先保留三轴、符号和指数。
        QString display = QStringLiteral("…");
        for (int precision = 10; precision > 0; --precision) {
            QStringList parts;
            for (const auto& number : numbers) {
                bool ok = false;
                const double value = number.toDouble(&ok);
                if (!ok)
                    return false;
                QString s = QString::number(value, 'g', precision);
                const int e = s.indexOf(QLatin1Char('e'));
                if (e >= 0)
                    s = s.left(e + 1) + QString::number(s.mid(e + 1).toInt());
                parts << s;
            }
            const QString candidate = parts.join(QStringLiteral(", "));
            if (metrics.horizontalAdvance(candidate) <= area.width()) {
                display = candidate;
                break;
            }
        }
        QStylePainter painter(edit);
        painter.drawPrimitive(QStyle::PE_PanelLineEdit, frame);
        painter.drawItemText(area, Qt::AlignLeft | Qt::AlignVCenter, frame.palette, edit->isEnabled(),
                             display, QPalette::Text);
        return true;
    }

    namespace {
        class CoordinateEdit final : public QLineEdit
        {
        public:
            using QLineEdit::QLineEdit;
        protected:
            void paintEvent(QPaintEvent* event) override
            {
                QStyleOptionFrame frame;
                initStyleOption(&frame);
                if (!paintFittedNumbers(this, frame, text().split(QLatin1Char(','))))
                    QLineEdit::paintEvent(event);
            }
        };
    }

    QString MxPointPickerWidget::vectorToString(const QVector3D& v)
    {
        auto fmtComp = [](float c) -> QString {
            double dv = (std::abs(c) < 1.0e-5f) ? 0.0 : static_cast<double>(c);
            QString s = QString::number(dv, 'f', 3);
            if (s.contains(QLatin1Char('.')))
            {
                while (s.endsWith(QLatin1Char('0')))
                    s.chop(1);
                if (s.endsWith(QLatin1Char('.')))
                    s.chop(1);
            }
            if (s == QLatin1String("-0"))
                s = QStringLiteral("0");
            return s;
        };
        return QStringLiteral("%1, %2, %3").arg(fmtComp(v.x()), fmtComp(v.y()), fmtComp(v.z()));
    }

    bool MxPointPickerWidget::parseVectorString(const QString& text, QVector3D& outVec)
    {
        QString cleaned = text.trimmed();
        cleaned.replace(QStringLiteral("，"), QStringLiteral(","));
        cleaned.replace(QStringLiteral("；"), QStringLiteral(","));
        cleaned.replace(QLatin1Char(';'), QLatin1Char(','));

        QStringList parts = cleaned.split(QLatin1Char(','), Qt::SkipEmptyParts);
        if (parts.size() != 3)
            parts = cleaned.split(QRegularExpression(QStringLiteral("\\s+")), Qt::SkipEmptyParts);
        if (parts.size() != 3)
            return false;

        double vals[3] = {0.0, 0.0, 0.0};
        for (int i = 0; i < 3; ++i)
        {
            const QString token = parts[i].trimmed();
            bool ok = false;
            vals[i] = token.toDouble(&ok);
            if (!ok && !MxFunctions::mCalcLineEdit::calculate(token, vals[i]))
                return false;
        }
        outVec = QVector3D(static_cast<float>(vals[0]),
                           static_cast<float>(vals[1]),
                           static_cast<float>(vals[2]));
        return true;
    }

    MxPointPickerWidget::MxPointPickerWidget(const QString& groupTitle,
                                             const QString& pickLabelText,
                                             QWidget* parent)
        : QWidget(parent)
    {
        auto* rootLay = new QVBoxLayout(this);
        rootLay->setContentsMargins(0, 0, 0, 0);
        rootLay->setSpacing(0);

        QGridLayout* grid = nullptr;
        QWidget* host = this;
        if (!groupTitle.isEmpty())
        {
            m_groupBox = new MxFunctions::mGroupBox(groupTitle, QPixmap(), QPixmap(), this);
            rootLay->addWidget(m_groupBox);
            grid = m_groupBox->grid();
            host = m_groupBox->contentWidget();
        }
        else
        {
            auto* flat = new QWidget(this);
            grid = new QGridLayout(flat);
            grid->setContentsMargins(0, 0, 0, 0);
            grid->setHorizontalSpacing(UiMetrics::columnGap());
            grid->setVerticalSpacing(UiMetrics::rowGap());
            rootLay->addWidget(flat);
            host = flat;
        }

        QString cleanLabel = pickLabelText.trimmed();
        if (cleanLabel.endsWith(QLatin1Char(':')) || cleanLabel.endsWith(QChar(0xFF1A)))
            cleanLabel.chop(1);

        auto* pickLbl = new PanelLabel(cleanLabel, host);
        pickLbl->setFixedWidth(UiMetrics::labelWidth());

        // 第一行：标签 | 请选择框（含右侧清除按钮） | 可选“应用”按钮
        m_pickFrame = new QWidget(host);
        m_pickFrame->setObjectName(QStringLiteral("mxPickBoxFrame"));
        m_pickFrame->setFixedHeight(UiMetrics::controlHeight());
        m_pickFrame->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        auto* pfLay = new QHBoxLayout(m_pickFrame);
        pfLay->setContentsMargins(2, 0, 2, 0);
        pfLay->setSpacing(2);

        m_pickBtn = new QPushButton(QStringLiteral("请选择"), m_pickFrame);
        m_pickBtn->setProperty("mxBtnNoMinCap", true);
        m_pickBtn->setCheckable(true);
        m_pickBtn->setFlat(true);
        m_pickBtn->setMinimumWidth(36);
        m_pickBtn->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
        m_pickBtn->setToolTip(QStringLiteral("激活三维空间点拾取：可在视口点选顶点、圆心、边中点或曲面拾取坐标"));

        m_clearBtn = new QToolButton(m_pickFrame);
        m_clearBtn->setIcon(QIcon(QStringLiteral(":/mMainWidgets/Icon/pickIcon/clear.png")));
        m_clearBtn->setIconSize(QSize(13, 13));
        m_clearBtn->setFixedSize(18, 18);
        m_clearBtn->setToolTip(QStringLiteral("重置拾取"));
        m_clearBtn->setStyleSheet(QStringLiteral("QToolButton { border:none; background:transparent; }"));
        m_clearBtn->setVisible(false);

        pfLay->addWidget(m_pickBtn, 1);
        pfLay->addWidget(m_clearBtn);

        m_applyBtn = new QToolButton(host);
        m_applyBtn->setText(QStringLiteral("应用"));
        m_applyBtn->setFixedSize(42, UiMetrics::controlHeight());
        m_applyBtn->setToolTip(QStringLiteral("将当前输入或拾取的三维坐标应用至目标参数"));
        m_applyBtn->setVisible(false); // 默认点击视口即刻写入坐标；需要手动应用时调用 setApplyButtonVisible(true)

        grid->addWidget(pickLbl,     0, 0, Qt::AlignVCenter);
        grid->addWidget(m_pickFrame, 0, 1, Qt::AlignVCenter);
        grid->addWidget(m_applyBtn,  0, 2, Qt::AlignVCenter);
        grid->setColumnStretch(1, 1);

        // 窄面板中坐标横跨三列，宽面板与上方拾取框对齐。
        m_coordEdit = new CoordinateEdit(vectorToString(m_cachedCoord), host);
        m_coordEdit->setPlaceholderText(QStringLiteral("x, y, z"));
        m_coordEdit->setFixedHeight(UiMetrics::controlHeight());
        m_coordEdit->setMinimumWidth(40);
        m_coordEdit->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        m_coordRow = new QHBoxLayout;
        m_coordRow->addWidget(m_coordEdit);
        grid->addLayout(m_coordRow, 1, 0, 1, 3);
        connect(m_coordEdit, &QLineEdit::textChanged, this, &MxPointPickerWidget::refreshCoordinateTip);
        refreshCoordinateTip();

        this->installEventFilter(this);
        if (m_groupBox)
            m_groupBox->installEventFilter(this);
        m_pickFrame->installEventFilter(this);
        m_coordEdit->installEventFilter(this);

        connect(m_coordEdit, &QLineEdit::textEdited, this, [this] {
            setProperty("mxCadReferenceEdited",true);
        });
        connect(m_coordEdit, &QLineEdit::editingFinished, this, [this] {
            QVector3D parsed;
            if (parseVectorString(m_coordEdit->text(), parsed))
            {
                if (property("mxCadReferenceEdited").toBool()) {
                    clearPickBadge();
                    setProperty("mxCadReferenceAction",-1);
                }
                m_cachedCoord = parsed;
                if (m_preciseCoordText.isEmpty())
                    m_coordEdit->setText(vectorToString(m_cachedCoord));
                else {
                    m_preciseCoordText = m_coordEdit->text();
                    m_coordEdit->setModified(false);
                }
                m_coordEdit->setCursorPosition(0);
                emitCurrentCoord();
            }
            else
            {
                m_coordEdit->setText(m_preciseCoordText.isEmpty() ? vectorToString(m_cachedCoord) : m_preciseCoordText);
                m_coordEdit->setCursorPosition(0);
            }
        });

        connect(m_applyBtn, &QToolButton::clicked, this, [this] {
            emitCurrentCoord();
        });

        connect(m_clearBtn, &QToolButton::clicked, this, [this] {
            clearPickBadge();
            setProperty("mxCadReferenceAction",-1);
            setCoordinate(QVector3D(0.0f, 0.0f, 0.0f), true);
            activatePick();
        });

        connect(m_pickBtn, &QPushButton::clicked, this, [this](bool checked) {
            if (checked || !MxPickTargetHub::instance().isActiveOwner(this))
                activatePick();
            else
                deactivatePick();
        });

        MxPickTargetHub::instance().registerHighlightContributor(this, [this] {
            MxPickTargetHub::PickerHighlightSnapshot snap;
            if (m_lastHit.isValid())
                snap.pickedTopoHits.push_back(m_lastHit);
            snap.inactiveTempColor        = QColor(56, 148, 236);
            snap.showTempTopoWhenInactive = true;
            snap.hasActivePoint           = true;
            snap.activePointWorld         = coordinate();
            return snap;
        });

        updatePickButtonStyle(false);
    }

    bool MxPointPickerWidget::eventFilter(QObject* watched, QEvent* event)
    {
        if (watched == this && event->type() == QEvent::Resize) {
            const int indent = UiMetrics::labelWidth() + UiMetrics::columnGap();
            m_coordRow->setContentsMargins(width() < 4 * indent ? 0 : indent, 0, 0, 0);
        }
        if (event && isEnabled())
        {
            const bool isSubInput  = (watched == m_coordEdit || watched == m_pickFrame);
            const bool isContainer = (watched == this || watched == m_groupBox);
            if ((isSubInput && (event->type() == QEvent::FocusIn || event->type() == QEvent::MouseButtonPress)) ||
                (isContainer && event->type() == QEvent::MouseButtonPress))
            {
                if (!MxPickTargetHub::instance().isActiveOwner(this))
                    activatePick();
            }
        }
        return QWidget::eventFilter(watched, event);
    }

    MxPointPickerWidget::~MxPointPickerWidget()
    {
        MxPickTargetHub::instance().unregisterHighlightContributor(this);
        MxPickTargetHub::instance().deactivateReceiver(this);
    }

    QVector3D MxPointPickerWidget::coordinate() const
    {
        if (m_coordEdit)
        {
            QVector3D parsed;
            if (parseVectorString(m_coordEdit->text(), parsed))
                return parsed;
        }
        return m_cachedCoord;
    }

    void MxPointPickerWidget::refreshCoordinateTip()
    {
        const auto values = m_coordEdit->text().split(QLatin1Char(','));
        m_coordEdit->setToolTip(values.size() == 3
            ? QStringLiteral("X = %1\nY = %2\nZ = %3").arg(values[0].trimmed(), values[1].trimmed(), values[2].trimmed())
            : m_coordEdit->text());
    }

    void MxPointPickerWidget::setPreciseCoordinate(double x, double y, double z)
    {
        QSignalBlocker blocker(m_coordEdit);
        m_cachedCoord = QVector3D(float(x), float(y), float(z));
        auto format = [](double v) { return QString::number(v, 'g', QLocale::FloatingPointShortest); };
        m_preciseCoordText = QStringLiteral("%1, %2, %3").arg(format(x), format(y), format(z));
        m_coordEdit->setText(m_preciseCoordText);
        m_coordEdit->setCursorPosition(0);
        refreshCoordinateTip();
    }

    void MxPointPickerWidget::setCoordinate(const QVector3D& pt, bool emitSignal)
    {
        if (!m_preciseCoordText.isEmpty()) {
            setPreciseCoordinate(pt.x(), pt.y(), pt.z());
        } else {
            QSignalBlocker blocker(m_coordEdit);
            m_cachedCoord = QVector3D(
                std::abs(pt.x()) < 1.0e-6f ? 0.0f : pt.x(),
                std::abs(pt.y()) < 1.0e-6f ? 0.0f : pt.y(),
                std::abs(pt.z()) < 1.0e-6f ? 0.0f : pt.z());
            m_coordEdit->setText(vectorToString(m_cachedCoord));
            m_coordEdit->setCursorPosition(0);
            refreshCoordinateTip();
        }
        if (MxPickTargetHub::instance().isActiveOwner(this))
            MxPickTargetHub::instance().syncViewportPickerHighlights();
        if (emitSignal)
            emit coordinateChanged(m_cachedCoord);
    }

    void MxPointPickerWidget::setApplyButtonVisible(bool visible)
    {
        if (m_applyBtn)
            m_applyBtn->setVisible(visible);
    }

    void MxPointPickerWidget::clearPickBadge()
    {
        m_hasPickedBadge = false;
        m_lastHit = MxGeo::SmartPickHit{};
        if (m_pickBtn)
            m_pickBtn->setText(QStringLiteral("请选择"));
        if (m_clearBtn)
            m_clearBtn->setVisible(false);
        updatePickButtonStyle(MxPickTargetHub::instance().isActiveOwner(this));
        MxPickTargetHub::instance().syncViewportPickerHighlights();
    }

    void MxPointPickerWidget::activatePick()
    {
        if (m_pickBtn)
        {
            QSignalBlocker b(m_pickBtn);
            m_pickBtn->setChecked(true);
        }
        updatePickButtonStyle(true);
        emit pickerActivated();

        MxPickTargetHub::instance().activateReceiver(
            this,
            [this](const MxGeo::MxAssemblyDocument& doc, const MxGeo::SmartPickHit& hit, float exp) -> bool {
                m_lastHit = hit;
                QVector3D resolved = hit.worldHitPoint;
                if (m_snapMode == OriginSnapMode::ArcOrAxisCenter && m_snapCenter && hit.hasAnalyticInference)
                {
                    resolved = hit.snappedWorldCenter;
                }
                else if (m_snapMode == OriginSnapMode::GeometricCenter)
                {
                    if (const auto* proto = doc.prototype(hit.protoId))
                    {
                        const QMatrix4x4 wm = doc.effectiveWorldMatrix(hit.instanceNodeId, exp);
                        if (hit.topoKind == MxGeo::TopoKind::Face &&
                            hit.subShapeIndex < proto->faceTriOffset.size() &&
                            hit.subShapeIndex < proto->faceTriCount.size() &&
                            proto->faceTriCount[hit.subShapeIndex] > 0)
                        {
                            MxGeo::BBox3D fb;
                            const uint32_t t0 = proto->faceTriOffset[hit.subShapeIndex];
                            const uint32_t tn = proto->faceTriCount[hit.subShapeIndex];
                            for (uint32_t ti = t0; ti < t0 + tn && ti * 3 + 2 < proto->triIndices.size(); ++ti)
                            {
                                for (uint32_t k = 0; k < 3; ++k)
                                {
                                    const auto& v = proto->triVertices[proto->triIndices[ti * 3 + k]];
                                    fb.expand(wm.map(QVector3D(v.px, v.py, v.pz)));
                                }
                            }
                            if (fb.isValid())
                                resolved = fb.center();
                        }
                        else if (proto->localBounds.isValid())
                        {
                            MxGeo::BBox3D pb;
                            pb.expandBox(proto->localBounds, wm);
                            if (pb.isValid())
                                resolved = pb.center();
                        }
                    }
                }
                setCoordinate(resolved, false);

                m_hasPickedBadge = true;
                if (m_pickBtn)
                    m_pickBtn->setText(QStringLiteral("已选择1个"));
                if (m_clearBtn)
                    m_clearBtn->setVisible(true);
                updatePickButtonStyle(true);
                MxPickTargetHub::instance().syncViewportPickerHighlights();

                setProperty("mxCadReferenceEdited",false);
                setProperty("mxCadReferenceAction",1);
                emit pointPicked(hit, resolved);
                emit coordinateChanged(resolved);
                return true;
            },
            [this] {
                if (m_pickBtn)
                {
                    QSignalBlocker b(m_pickBtn);
                    m_pickBtn->setChecked(false);
                    updatePickButtonStyle(false);
                }
            });
    }

    void MxPointPickerWidget::deactivatePick()
    {
        if (m_pickBtn)
        {
            QSignalBlocker b(m_pickBtn);
            m_pickBtn->setChecked(false);
            updatePickButtonStyle(false);
        }
        MxPickTargetHub::instance().deactivateReceiver(this);
    }

    void MxPointPickerWidget::setWidgetEnabled(bool enabled)
    {
        if (!enabled)
            deactivatePick();
        setEnabled(enabled);
    }

    void MxPointPickerWidget::setSnapCenterDefault(bool snapCenter)
    {
        m_snapCenter = snapCenter;
    }

    void MxPointPickerWidget::updatePickButtonStyle(bool active)
    {
        if (!m_pickFrame || !m_pickBtn)
            return;
        const QString bgCol     = active ? UiPalette::selectedHex() : UiPalette::surfaceHex();
        const QString borderCol = active ? UiPalette::primaryHex()  : UiPalette::borderHex();
        const QString txtCol    = m_hasPickedBadge ? UiPalette::textHex() : UiPalette::primaryHex();
        m_pickFrame->setStyleSheet(QStringLiteral(
            "QWidget#mxPickBoxFrame { background-color:%1; border:1px solid %2; border-radius:3px; }")
            .arg(bgCol, borderCol));
        m_pickBtn->setStyleSheet(QStringLiteral(
            "QPushButton { background:transparent; border:none; text-align:left; padding:0 4px; color:%1; font-weight:%2; }")
            .arg(txtCol, active ? QStringLiteral("600") : QStringLiteral("400")));
    }

    void MxPointPickerWidget::emitCurrentCoord()
    {
        emit coordinateChanged(coordinate());
    }

    // =========================================================================
    // 5. MxDirectionPickerWidget（1:1 还原 mDirectionSelectorWidget）
    // =========================================================================
    MxDirectionPickerWidget::MxDirectionPickerWidget(const QString& groupTitle,
                                                     bool showMagnitude,
                                                     const QString& magnitudeLabel,
                                                     const QString& unitText,
                                                     QWidget* parent)
        : QWidget(parent)
    {
        auto* rootLay = new QVBoxLayout(this);
        rootLay->setContentsMargins(0, 0, 0, 0);
        rootLay->setSpacing(UiMetrics::rowGap());

        QGridLayout* grid = nullptr;
        QWidget* host = this;
        if (!groupTitle.isEmpty())
        {
            m_groupBox = new MxFunctions::mGroupBox(groupTitle, QPixmap(), QPixmap(), this);
            rootLay->addWidget(m_groupBox);
            grid = m_groupBox->grid();
            host = m_groupBox->contentWidget();
        }
        else
        {
            auto* flat = new QWidget(this);
            grid = new QGridLayout(flat);
            grid->setContentsMargins(0, 0, 0, 0);
            grid->setHorizontalSpacing(UiMetrics::columnGap());
            grid->setVerticalSpacing(UiMetrics::rowGap());
            rootLay->addWidget(flat);
            host = flat;
        }

        auto* modeLbl = new PanelLabel(QStringLiteral("定义方式"), host);
        modeLbl->setFixedWidth(UiMetrics::labelWidth());

        auto* topRow = new QWidget(host);
        auto* topLay = new QHBoxLayout(topRow);
        topLay->setContentsMargins(0, 0, 0, 0);
        topLay->setSpacing(4);

        m_modeCombo = new QComboBox(topRow);
        m_modeCombo->setMinimumWidth(48);
        m_modeCombo->setFixedHeight(UiMetrics::controlHeight());
        m_modeCombo->addItem(QStringLiteral("X轴"),       int(PosX));
        m_modeCombo->addItem(QStringLiteral("Y轴"),       int(PosY));
        m_modeCombo->addItem(QStringLiteral("Z轴"),       int(PosZ));
        m_modeCombo->addItem(QStringLiteral("起点-终点"), int(TwoPoints));
        m_modeCombo->addItem(QStringLiteral("选择对象"),  int(SelectObject));
        m_modeCombo->addItem(QStringLiteral("向量"),      int(DirectInput));
        m_modeCombo->setCurrentIndex(2); // 默认 Z轴

        m_reverseBtn = new QToolButton(topRow);
        QIcon revIcon(QStringLiteral(":/mMainWidgets/Icon/choice/fanxiang3x.png"));
        if (!revIcon.isNull())
            m_reverseBtn->setIcon(revIcon);
        else
            m_reverseBtn->setText(QStringLiteral("⇄"));
        m_reverseBtn->setIconSize(QSize(15, 15));
        m_reverseBtn->setToolTip(QStringLiteral("反向"));
        m_reverseBtn->setCheckable(true);
        m_reverseBtn->setFixedSize(UiMetrics::controlHeight(), UiMetrics::controlHeight());

        topLay->addWidget(m_modeCombo, 1);
        topLay->addWidget(m_reverseBtn);
        grid->addWidget(modeLbl, 0, 0, Qt::AlignVCenter);
        grid->addWidget(topRow,  0, 1, Qt::AlignVCenter);
        grid->setColumnStretch(1, 1);

        // 动态子页面
        m_stack = new QStackedWidget(host);
        auto* emptyPage = new QWidget(m_stack);
        emptyPage->setFixedHeight(0);
        m_stack->addWidget(emptyPage); // page 0: X轴 / Y轴 / Z轴

        // page 1: 选择对象（带左缘颜色标识块 CBRed/CBBlue/CBGreen/CBYellow）
        auto* objPage = new QWidget(m_stack);
        auto* objGrid = new QGridLayout(objPage);
        objGrid->setContentsMargins(0, 0, 0, 0);
        objGrid->setHorizontalSpacing(UiMetrics::columnGap());
        auto* objLbl = new PanelLabel(QStringLiteral("选择方向"), objPage);
        objLbl->setFixedWidth(UiMetrics::labelWidth());
        m_objPickBtn = new QPushButton(QStringLiteral("请选择"), objPage);
        m_objPickBtn->setProperty("mxBtnNoMinCap", true);
        m_objPickBtn->setCheckable(true);
        m_objPickBtn->setFixedHeight(UiMetrics::controlHeight());
        m_objPickBtn->setToolTip(QStringLiteral("在三维视口拾取平面法向、直线边或圆柱面轴线作为方向矢量"));
        objGrid->addWidget(objLbl,       0, 0, Qt::AlignVCenter);
        objGrid->addWidget(m_objPickBtn, 0, 1, Qt::AlignVCenter);
        objGrid->setColumnStretch(1, 1);
        m_stack->addWidget(objPage);

        // page 2: 起点-终点（两组“拾取 + x, y, z 输入框”）
        auto* twoPtPage = new QWidget(m_stack);
        auto* tpGrid = new QGridLayout(twoPtPage);
        tpGrid->setContentsMargins(0, 0, 0, 0);
        tpGrid->setHorizontalSpacing(UiMetrics::columnGap());
        tpGrid->setVerticalSpacing(UiMetrics::rowGap());

        auto* stLbl = new PanelLabel(QStringLiteral("起点"), twoPtPage);
        stLbl->setFixedWidth(UiMetrics::labelWidth());
        m_ptStartBtn = new QPushButton(QStringLiteral("请选择"), twoPtPage);
        m_ptStartBtn->setProperty("mxBtnNoMinCap", true);
        m_ptStartBtn->setCheckable(true);
        m_ptStartBtn->setFixedHeight(UiMetrics::controlHeight());
        m_ptStartBtn->setToolTip(QStringLiteral("在三维视口拾取方向矢量的起点坐标"));
        m_ptStartEdit = new QLineEdit(MxPointPickerWidget::vectorToString(m_twoPtStart), twoPtPage);
        m_ptStartEdit->setPlaceholderText(QStringLiteral("x, y, z"));
        m_ptStartEdit->setFixedHeight(UiMetrics::controlHeight());
        m_ptStartEdit->setMinimumWidth(40);

        auto* edLbl = new PanelLabel(QStringLiteral("终点"), twoPtPage);
        edLbl->setFixedWidth(UiMetrics::labelWidth());
        m_ptEndBtn = new QPushButton(QStringLiteral("请选择"), twoPtPage);
        m_ptEndBtn->setProperty("mxBtnNoMinCap", true);
        m_ptEndBtn->setCheckable(true);
        m_ptEndBtn->setFixedHeight(UiMetrics::controlHeight());
        m_ptEndBtn->setToolTip(QStringLiteral("在三维视口拾取方向矢量的终点坐标"));
        m_ptEndEdit = new QLineEdit(MxPointPickerWidget::vectorToString(m_twoPtEnd), twoPtPage);
        m_ptEndEdit->setPlaceholderText(QStringLiteral("x, y, z"));
        m_ptEndEdit->setFixedHeight(UiMetrics::controlHeight());
        m_ptEndEdit->setMinimumWidth(40);

        tpGrid->addWidget(stLbl,         0, 0, Qt::AlignVCenter);
        tpGrid->addWidget(m_ptStartBtn,  0, 1, Qt::AlignVCenter);
        tpGrid->addWidget(m_ptStartEdit, 1, 1, Qt::AlignVCenter);
        tpGrid->addWidget(edLbl,         2, 0, Qt::AlignVCenter);
        tpGrid->addWidget(m_ptEndBtn,    2, 1, Qt::AlignVCenter);
        tpGrid->addWidget(m_ptEndEdit,   3, 1, Qt::AlignVCenter);
        tpGrid->setColumnStretch(1, 1);
        m_stack->addWidget(twoPtPage);

        // page 3: 向量（方向向量 | 单行逗号分隔 0, 0, 1 输入框，1:1 对齐 09b_joint_panel_after_select_body.png）
        auto* dirPage = new QWidget(m_stack);
        auto* dGrid = new QGridLayout(dirPage);
        dGrid->setContentsMargins(0, 0, 0, 0);
        dGrid->setHorizontalSpacing(UiMetrics::columnGap());
        auto* vecLbl = new PanelLabel(QStringLiteral("方向向量"), dirPage);
        vecLbl->setFixedWidth(UiMetrics::labelWidth());
        m_vecEdit = new QLineEdit(MxPointPickerWidget::vectorToString(m_directVec), dirPage);
        m_vecEdit->setPlaceholderText(QStringLiteral("x, y, z"));
        m_vecEdit->setFixedHeight(UiMetrics::controlHeight());
        m_vecEdit->setMinimumWidth(40);
        dGrid->addWidget(vecLbl,    0, 0, Qt::AlignVCenter);
        dGrid->addWidget(m_vecEdit, 0, 1, Qt::AlignVCenter);
        dGrid->setColumnStretch(1, 1);
        m_stack->addWidget(dirPage);

        grid->addWidget(m_stack, 1, 0, 1, 2);

        if (showMagnitude)
        {
            auto* magLbl = new PanelLabel(magnitudeLabel, host);
            magLbl->setFixedWidth(UiMetrics::labelWidth());
            m_magEdit = new MxFunctions::mCalcLineEdit(QStringLiteral("20"), host);
            m_magEdit->setFixedHeight(UiMetrics::controlHeight());
            if (!unitText.isEmpty())
                m_magEdit->setUnit(unitText);
            connect(m_magEdit, &QLineEdit::editingFinished, this, [this] {
                emit magnitudeChanged(m_magEdit->value());
            });
            grid->addWidget(magLbl,    2, 0, Qt::AlignVCenter);
            grid->addWidget(m_magEdit, 2, 1, Qt::AlignVCenter);
        }

        this->installEventFilter(this);
        if (m_groupBox)
            m_groupBox->installEventFilter(this);
        m_vecEdit->installEventFilter(this);
        m_ptStartEdit->installEventFilter(this);
        m_ptEndEdit->installEventFilter(this);

        connect(m_vecEdit, &QLineEdit::editingFinished, this, [this] {
            if (property("mxDirectionReference").isValid() && !m_vecEdit->isModified()) return;
            QVector3D v;
            if (MxPointPickerWidget::parseVectorString(m_vecEdit->text(), v) && v.lengthSquared() > 1.0e-10f)
            {
                m_directVec = v;
                m_vecEdit->setText(MxPointPickerWidget::vectorToString(m_directVec));
                notifyDirectionChanged();
            }
            else
            {
                m_vecEdit->setText(MxPointPickerWidget::vectorToString(m_directVec));
            }
        });

        connect(m_ptStartEdit, &QLineEdit::editingFinished, this, [this] {
            QVector3D v;
            if (MxPointPickerWidget::parseVectorString(m_ptStartEdit->text(), v))
            {
                m_twoPtStart = v;
                m_hasStartPt = true;
                m_ptStartEdit->setText(MxPointPickerWidget::vectorToString(m_twoPtStart));
                notifyDirectionChanged();
            }
        });

        connect(m_ptEndEdit, &QLineEdit::editingFinished, this, [this] {
            QVector3D v;
            if (MxPointPickerWidget::parseVectorString(m_ptEndEdit->text(), v))
            {
                m_twoPtEnd = v;
                m_ptEndEdit->setText(MxPointPickerWidget::vectorToString(m_twoPtEnd));
                notifyDirectionChanged();
            }
        });

        connect(m_modeCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] {
            syncModeStack();
            const int curMode = m_modeCombo->currentData().toInt();
            // 只有实时写模型且声明了参考方向的选择器才要求本轮完成。
            const auto reference=property("mxDirectionReference");
            if (reference.isValid()) {
                if (curMode==int(TwoPoints)) {
                    m_hasStartPt=false;
                    m_twoPtStartHit={};m_twoPtEndHit={};
                    m_twoPtStart={};m_twoPtEnd={};
                    m_ptStartEdit->clear();m_ptEndEdit->clear();
                    m_ptStartBtn->setText(QStringLiteral("请选择"));
                    m_ptEndBtn->setText(QStringLiteral("请选择"));
                } else if (curMode==int(SelectObject)) {
                    m_pickedObjHit={};
                    m_objPickBtn->setText(QStringLiteral("请选择"));
                } else if (curMode==int(DirectInput)) {
                    setDirectionVectorMode(reference.value<QVector3D>());
                    MxPickTargetHub::instance().deactivateReceiver(this);
                    return;
                }
            }
            if (curMode == int(SelectObject))
                activateObjectPick();
            else if (curMode == int(TwoPoints))
                activateTwoPointPick(false);
            else
                MxPickTargetHub::instance().deactivateReceiver(this);
            notifyDirectionChanged();
        });

        connect(m_reverseBtn, &QToolButton::toggled, this, [this](bool rev) {
            m_reversed = rev;
            if (m_modeCombo->currentData().toInt() == int(DirectInput))
            {
                m_directVec = -m_directVec;
                m_reversed = false;
                QSignalBlocker br(m_reverseBtn), bv(m_vecEdit);
                m_reverseBtn->setChecked(false);
                m_vecEdit->setText(MxPointPickerWidget::vectorToString(m_directVec));
            }
            notifyDirectionChanged();
        });

        connect(m_objPickBtn, &QPushButton::clicked, this, [this](bool checked) {
            if (checked || !MxPickTargetHub::instance().isActiveOwner(this))
                activateObjectPick();
            else
                MxPickTargetHub::instance().deactivateReceiver(this);
        });

        connect(m_ptStartBtn, &QPushButton::clicked, this, [this](bool checked) {
            if (checked || !MxPickTargetHub::instance().isActiveOwner(this) || m_activeTwoPtEndpoint != 1)
                activateTwoPointPick(false);
            else
                MxPickTargetHub::instance().deactivateReceiver(this);
        });

        connect(m_ptEndBtn, &QPushButton::clicked, this, [this](bool checked) {
            if (checked || !MxPickTargetHub::instance().isActiveOwner(this) || m_activeTwoPtEndpoint != 2)
                activateTwoPointPick(true);
            else
                MxPickTargetHub::instance().deactivateReceiver(this);
        });

        MxPickTargetHub::instance().registerHighlightContributor(this, [this] {
            MxPickTargetHub::PickerHighlightSnapshot snap;
            switch (m_colorBlock)
            {
            case CBRed:    snap.inactiveTempColor = QColor(255, 44, 44);  break; // #FF2C2C 1:1 原版 CBRed
            case CBBlue:   snap.inactiveTempColor = QColor(44, 79, 255);  break; // #2C4FFF 1:1 原版 CBBlue
            case CBGreen:  snap.inactiveTempColor = QColor(34, 197, 94);  break;
            case CBYellow: snap.inactiveTempColor = QColor(234, 179, 8);  break;
            default:       snap.inactiveTempColor = QColor(56, 148, 236); break;
            }
            const int curMode = m_modeCombo ? m_modeCombo->currentData().toInt() : int(PosZ);
            if (curMode == int(SelectObject))
            {
                if (m_pickedObjHit.isValid())
                    snap.pickedTopoHits.push_back(m_pickedObjHit);
            }
            else if (curMode == int(TwoPoints))
            {
                const bool isSelfActive = MxPickTargetHub::instance().isActiveOwner(this);
                if (isSelfActive && m_activeTwoPtEndpoint == 1)
                {
                    if (m_twoPtStartHit.isValid()) snap.pickedTopoHits.push_back(m_twoPtStartHit);
                    if (m_twoPtEndHit.isValid())   snap.extraTempTopoHits.push_back(m_twoPtEndHit);
                    snap.hasActivePoint   = true;
                    snap.activePointWorld = m_twoPtStart;
                }
                else if (isSelfActive && m_activeTwoPtEndpoint == 2)
                {
                    if (m_twoPtEndHit.isValid())   snap.pickedTopoHits.push_back(m_twoPtEndHit);
                    if (m_twoPtStartHit.isValid()) snap.extraTempTopoHits.push_back(m_twoPtStartHit);
                    snap.hasActivePoint   = true;
                    snap.activePointWorld = m_twoPtEnd;
                }
                else
                {
                    if (m_twoPtStartHit.isValid()) snap.pickedTopoHits.push_back(m_twoPtStartHit);
                    if (m_twoPtEndHit.isValid())   snap.pickedTopoHits.push_back(m_twoPtEndHit);
                }
            }
            return snap;
        });

        updateObjectPickStyle(false);
        updateTwoPointPickStyle(0);
        syncModeStack();
    }

    bool MxDirectionPickerWidget::eventFilter(QObject* watched, QEvent* event)
    {
        if (event && isEnabled() &&
            (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::FocusIn))
        {
            const int curMode = m_modeCombo ? m_modeCombo->currentData().toInt() : int(PosZ);
            if (curMode == int(TwoPoints))
            {
                if (watched == m_ptStartEdit)
                    activateTwoPointPick(false);
                else if (watched == m_ptEndEdit)
                    activateTwoPointPick(true);
                else if (!MxPickTargetHub::instance().isActiveOwner(this) && (watched == this || watched == m_groupBox))
                    activateTwoPointPick(m_hasStartPt);
            }
            else if (curMode == int(SelectObject) && !MxPickTargetHub::instance().isActiveOwner(this) &&
                     (watched == this || watched == m_groupBox))
            {
                activateObjectPick();
            }
            else if (watched == m_vecEdit && MxPickTargetHub::instance().hasActiveReceiver() &&
                     !MxPickTargetHub::instance().isActiveOwner(this))
            {
                // 焦点切入直输向量框时，自动令原先激活的原点/面拾取控件退回临时高亮
                MxPickTargetHub::instance().clearActiveReceiver();
            }
        }
        return QWidget::eventFilter(watched, event);
    }

    MxDirectionPickerWidget::~MxDirectionPickerWidget()
    {
        MxPickTargetHub::instance().unregisterHighlightContributor(this);
        MxPickTargetHub::instance().deactivateReceiver(this);
    }

    QVector3D MxDirectionPickerWidget::direction() const
    {
        QVector3D base(0.0f, 0.0f, 1.0f);
        const int mode = m_modeCombo->currentData().toInt();
        switch (mode)
        {
        case PosX: base = QVector3D(1.0f, 0.0f, 0.0f); break;
        case PosY: base = QVector3D(0.0f, 1.0f, 0.0f); break;
        case PosZ: base = QVector3D(0.0f, 0.0f, 1.0f); break;
        case SelectObject:
            base = (m_pickedObjAxis.lengthSquared() > 1e-8f) ? m_pickedObjAxis.normalized() : QVector3D(0, 0, 1);
            break;
        case TwoPoints:
        {
            const QVector3D d = m_twoPtEnd - m_twoPtStart;
            base = (d.lengthSquared() > 1e-8f) ? d.normalized() : QVector3D(0, 0, 1);
            break;
        }
        case DirectInput:
        default:
        {
            QVector3D d = m_directVec;
            if (m_vecEdit)
                MxPointPickerWidget::parseVectorString(m_vecEdit->text(), d);
            base = (d.lengthSquared() > 1e-8f) ? d.normalized() : QVector3D(0, 0, 1);
            break;
        }
        }
        return m_reversed ? -base : base;
    }

    void MxDirectionPickerWidget::setDirection(const QVector3D& dir, bool switchToDirectIfArbitrary)
    {
        const QVector3D n = (dir.lengthSquared() > 1e-8f) ? dir.normalized() : QVector3D(0, 0, 1);
        QSignalBlocker bc(m_modeCombo), br(m_reverseBtn), bv(m_vecEdit);
        m_directVec = n;
        if (m_vecEdit)
            m_vecEdit->setText(MxPointPickerWidget::vectorToString(n));

        if (std::abs(std::abs(n.x()) - 1.0f) < 1e-4f)
        {
            m_modeCombo->setCurrentIndex(m_modeCombo->findData(int(PosX)));
            m_reversed = (n.x() < 0.0f);
        }
        else if (std::abs(std::abs(n.y()) - 1.0f) < 1e-4f)
        {
            m_modeCombo->setCurrentIndex(m_modeCombo->findData(int(PosY)));
            m_reversed = (n.y() < 0.0f);
        }
        else if (std::abs(std::abs(n.z()) - 1.0f) < 1e-4f)
        {
            m_modeCombo->setCurrentIndex(m_modeCombo->findData(int(PosZ)));
            m_reversed = (n.z() < 0.0f);
        }
        else if (switchToDirectIfArbitrary)
        {
            m_modeCombo->setCurrentIndex(m_modeCombo->findData(int(DirectInput)));
            m_reversed = false;
        }
        else
        {
            m_pickedObjAxis = n;
            m_modeCombo->setCurrentIndex(m_modeCombo->findData(int(SelectObject)));
            m_reversed = false;
        }
        m_reverseBtn->setChecked(m_reversed);
        syncModeStack();
    }

    void MxDirectionPickerWidget::setDirectionVectorMode(const QVector3D& dir)
    {
        const QVector3D n = (dir.lengthSquared() > 1e-8f) ? dir.normalized() : QVector3D(0, 0, 1);
        m_directVec = n;
        m_reversed = false;
        QSignalBlocker bc(m_modeCombo), br(m_reverseBtn), bv(m_vecEdit);
        m_modeCombo->setCurrentIndex(m_modeCombo->findData(int(DirectInput)));
        m_reverseBtn->setChecked(false);
        if (m_vecEdit)
            m_vecEdit->setText(MxPointPickerWidget::vectorToString(n));
        syncModeStack();
    }

    void MxDirectionPickerWidget::setObjectColorBlock(ColorBlock cb)
    {
        m_colorBlock = cb;
        updateObjectPickStyle(MxPickTargetHub::instance().isActiveOwner(this));
    }

    void MxDirectionPickerWidget::setReversed(bool rev)
    {
        m_reversed = rev;
        if (m_reverseBtn)
        {
            QSignalBlocker b(m_reverseBtn);
            m_reverseBtn->setChecked(rev);
        }
    }

    double MxDirectionPickerWidget::magnitude() const
    {
        return m_magEdit ? m_magEdit->value() : 0.0;
    }

    void MxDirectionPickerWidget::setMagnitude(double val)
    {
        if (m_magEdit)
            m_magEdit->setValue(val);
    }

    void MxDirectionPickerWidget::setMagnitudeRange(double minVal, double maxVal)
    {
        if (m_magEdit)
            m_magEdit->setRange(minVal, maxVal);
    }

    void MxDirectionPickerWidget::setWidgetEnabled(bool enabled)
    {
        if (!enabled)
            MxPickTargetHub::instance().deactivateReceiver(this);
        setEnabled(enabled);
    }

    void MxDirectionPickerWidget::activateObjectPick()
    {
        if (m_modeCombo->currentData().toInt() != int(SelectObject))
        {
            QSignalBlocker b(m_modeCombo);
            m_modeCombo->setCurrentIndex(m_modeCombo->findData(int(SelectObject)));
            syncModeStack();
        }
        if (m_objPickBtn)
        {
            QSignalBlocker b(m_objPickBtn);
            m_objPickBtn->setChecked(true);
        }
        updateObjectPickStyle(true);
        updateTwoPointPickStyle(0);

        MxPickTargetHub::instance().activateReceiver(
            this,
            [this](const MxGeo::MxAssemblyDocument& doc, const MxGeo::SmartPickHit& hit, float explosionFactor) -> bool {
                QVector3D resolvedAxis(0.0f, 0.0f, 0.0f);
                if (hit.hasAnalyticInference && hit.worldFeature.axis.lengthSquared() > 1e-6f)
                {
                    resolvedAxis = hit.worldFeature.axis.normalized();
                }
                else if (const auto* proto = doc.prototype(hit.protoId))
                {
                    const QMatrix4x4 wm = doc.effectiveWorldMatrix(hit.instanceNodeId, explosionFactor);
                    const uint32_t sub = hit.subShapeIndex;
                    if (hit.topoKind == MxGeo::TopoKind::Face)
                    {
                        if (sub < proto->faceMeta.size() && proto->faceMeta[sub].axis.lengthSquared() > 1e-6f)
                        {
                            resolvedAxis = wm.mapVector(proto->faceMeta[sub].axis).normalized();
                        }
                        else if (sub < proto->faceTriOffset.size() && sub < proto->faceTriCount.size() &&
                                 proto->faceTriCount[sub] > 0)
                        {
                            const uint32_t tri0 = proto->faceTriOffset[sub];
                            if (tri0 * 3 + 2 < proto->triIndices.size())
                            {
                                const auto& v0 = proto->triVertices[proto->triIndices[tri0 * 3]];
                                const QVector3D ln(v0.nx, v0.ny, v0.nz);
                                if (ln.lengthSquared() > 1e-6f)
                                    resolvedAxis = wm.mapVector(ln).normalized();
                            }
                        }
                    }
                    else if (hit.topoKind == MxGeo::TopoKind::Edge)
                    {
                        if (sub < proto->edgeMeta.size() && proto->edgeMeta[sub].axis.lengthSquared() > 1e-6f)
                        {
                            resolvedAxis = wm.mapVector(proto->edgeMeta[sub].axis).normalized();
                        }
                        else if (sub < proto->edgeSegOffset.size() && sub < proto->edgeSegCount.size() &&
                                 proto->edgeSegCount[sub] > 0)
                        {
                            const uint32_t seg0 = proto->edgeSegOffset[sub];
                            const uint32_t segN = proto->edgeSegCount[sub];
                            if ((seg0 + segN - 1) * 2 + 1 < proto->edgeIndices.size())
                            {
                                const auto& va = proto->edgeVertices[proto->edgeIndices[seg0 * 2]];
                                const auto& vb = proto->edgeVertices[proto->edgeIndices[(seg0 + segN - 1) * 2 + 1]];
                                QVector3D chord(vb.px - va.px, vb.py - va.py, vb.pz - va.pz);
                                if (chord.lengthSquared() < 1e-6f)
                                {
                                    const auto& vm = proto->edgeVertices[proto->edgeIndices[seg0 * 2 + 1]];
                                    chord = QVector3D(vm.px - va.px, vm.py - va.py, vm.pz - va.pz);
                                }
                                if (chord.lengthSquared() > 1e-6f)
                                    resolvedAxis = wm.mapVector(chord).normalized();
                            }
                        }
                    }
                }
                if (resolvedAxis.lengthSquared() < 1e-6f)
                    return false;
                m_pickedObjHit  = hit;
                m_pickedObjAxis = resolvedAxis.normalized();
                m_directVec     = m_pickedObjAxis;
                if (m_vecEdit)
                {
                    QSignalBlocker bv(m_vecEdit);
                    m_vecEdit->setText(MxPointPickerWidget::vectorToString(m_directVec));
                }
                m_objPickBtn->setText(QStringLiteral("已选择1个"));
                MxPickTargetHub::instance().syncViewportPickerHighlights();
                notifyDirectionChanged();
                return true;
            },
            [this] {
                if (m_objPickBtn)
                {
                    QSignalBlocker b(m_objPickBtn);
                    m_objPickBtn->setChecked(false);
                    updateObjectPickStyle(false);
                }
            });
    }

    void MxDirectionPickerWidget::syncModeStack()
    {
        const int mode = m_modeCombo->currentData().toInt();
        int idx = 0;
        if (mode == SelectObject) idx = 1;
        else if (mode == TwoPoints) idx = 2;
        else if (mode == DirectInput) idx = 3;
        m_stack->setCurrentIndex(idx);
        m_stack->setVisible(idx != 0);
        if (idx == 0)
            m_stack->setFixedHeight(0);
        else
        {
            m_stack->setMinimumHeight(0);
            m_stack->setMaximumHeight(QWIDGETSIZE_MAX);
        }
    }

    void MxDirectionPickerWidget::updateObjectPickStyle(bool active)
    {
        if (!m_objPickBtn)
            return;
        QString blockHex = QStringLiteral("#EF4444"); // CBRed
        if (m_colorBlock == CBBlue)        blockHex = QStringLiteral("#3B82F6");
        else if (m_colorBlock == CBGreen)  blockHex = QStringLiteral("#22C55E");
        else if (m_colorBlock == CBYellow) blockHex = QStringLiteral("#EAB308");
        else if (m_colorBlock == CBNone)   blockHex = active ? UiPalette::primaryHex() : QStringLiteral("#94A3B8");

        const QString border = active ? UiPalette::primaryHex() : UiPalette::borderHex();
        m_objPickBtn->setStyleSheet(QStringLiteral(
            "QPushButton { text-align:left; padding-left:6px; background-color:%1; color:%2;"
            " border:1px solid %3; border-left:5px solid %4; border-radius:3px; }")
            .arg(active ? UiPalette::selectedHex() : UiPalette::surfaceHex(),
                 UiPalette::primaryHex(), border, blockHex));
    }

    void MxDirectionPickerWidget::activateTwoPointPick(bool pickEnd)
    {
        if (m_modeCombo && m_modeCombo->currentData().toInt() != int(TwoPoints))
        {
            QSignalBlocker b(m_modeCombo);
            m_modeCombo->setCurrentIndex(m_modeCombo->findData(int(TwoPoints)));
            syncModeStack();
        }
        m_activeTwoPtEndpoint = pickEnd ? 2 : 1;
        updateObjectPickStyle(false);
        updateTwoPointPickStyle(m_activeTwoPtEndpoint);

        MxPickTargetHub::instance().activateReceiver(
            this,
            [this, pickEnd](const MxGeo::MxAssemblyDocument&, const MxGeo::SmartPickHit& hit, float) -> bool {
                const QVector3D pt = hit.hasAnalyticInference ? hit.snappedWorldCenter : hit.worldHitPoint;
                if (!pickEnd)
                {
                    m_twoPtStart    = pt;
                    m_twoPtStartHit = hit;
                    m_hasStartPt    = true;
                    if (m_ptStartBtn)
                        m_ptStartBtn->setText(QStringLiteral("已选择1个"));
                    if (m_ptStartEdit)
                    {
                        QSignalBlocker b(m_ptStartEdit);
                        m_ptStartEdit->setText(MxPointPickerWidget::vectorToString(m_twoPtStart));
                    }
                    MxPickTargetHub::instance().syncViewportPickerHighlights();
                    if ((m_twoPtEnd - m_twoPtStart).lengthSquared() > 1e-6f)
                        notifyDirectionChanged();
                    activateTwoPointPick(true);
                }
                else
                {
                    m_twoPtEnd    = pt;
                    m_twoPtEndHit = hit;
                    if (m_ptEndBtn)
                        m_ptEndBtn->setText(QStringLiteral("已选择1个"));
                    if (m_ptEndEdit)
                    {
                        QSignalBlocker b(m_ptEndEdit);
                        m_ptEndEdit->setText(MxPointPickerWidget::vectorToString(m_twoPtEnd));
                    }
                    MxPickTargetHub::instance().syncViewportPickerHighlights();
                    if (m_hasStartPt && (m_twoPtEnd - m_twoPtStart).lengthSquared() > 1e-6f)
                        notifyDirectionChanged();
                }
                return true;
            },
            [this] {
                m_activeTwoPtEndpoint = 0;
                updateTwoPointPickStyle(0);
            });
    }

    void MxDirectionPickerWidget::updateTwoPointPickStyle(int activeEndpoint)
    {
        auto applyBtnStyle = [](QPushButton* btn, bool active) {
            if (!btn)
                return;
            QSignalBlocker blk(btn);
            btn->setChecked(active);
            const QString border = active ? UiPalette::primaryHex() : UiPalette::borderHex();
            btn->setStyleSheet(QStringLiteral(
                "QPushButton { text-align:left; padding-left:6px; background-color:%1; color:%2;"
                " border:1px solid %3; border-radius:3px; }")
                .arg(active ? UiPalette::selectedHex() : UiPalette::surfaceHex(),
                     UiPalette::primaryHex(), border));
        };
        applyBtnStyle(m_ptStartBtn, activeEndpoint == 1);
        applyBtnStyle(m_ptEndBtn,   activeEndpoint == 2);
    }

    void MxDirectionPickerWidget::notifyDirectionChanged()
    {
        if (property("mxDirectionReference").isValid()) {
            const int mode=m_modeCombo->currentData().toInt();
            if (mode==SelectObject && !m_pickedObjHit.isValid()) return;
            if (mode==TwoPoints) {
                QVector3D a,b;
                if (!m_hasStartPt || m_ptStartEdit->isModified() || m_ptEndEdit->isModified() ||
                    !MxPointPickerWidget::parseVectorString(m_ptStartEdit->text(),a) ||
                    !MxPointPickerWidget::parseVectorString(m_ptEndEdit->text(),b) ||
                    !std::isfinite((b-a).lengthSquared()) || (b-a).lengthSquared()<=1.e-8f ||
                    !std::isfinite((m_twoPtEnd-m_twoPtStart).lengthSquared()) ||
                    (m_twoPtEnd-m_twoPtStart).lengthSquared()<=1.e-8f) return;
            }
            const auto v=direction();
            if (!std::isfinite(v.lengthSquared()) || v.lengthSquared()<=1.e-8f) return;
            setProperty("mxDirectionReference",QVariant::fromValue(v));
        }
        emit directionChanged(direction());
    }

    // =========================================================================
    // 6. MxTopoPickRowWidget
    // =========================================================================
    MxTopoPickRowWidget::MxTopoPickRowWidget(MxRender::PickFilterMode filterMode,
                                             bool allowMultiSelect,
                                             bool showTangentChainOption,
                                             bool showCoplanarHoleExpand,
                                             QWidget* parent)
        : QWidget(parent)
        , m_filterMode(filterMode)
        , m_allowMulti(allowMultiSelect)
        , m_promptText(topoFilterPrompt(filterMode))
    {
        auto* vLay = new QVBoxLayout(this);
        vLay->setContentsMargins(0, 0, 0, 0);
        vLay->setSpacing(3);

        auto* row1 = new QWidget(this);
        auto* hLay = new QHBoxLayout(row1);
        hLay->setContentsMargins(0, 0, 0, 0);
        hLay->setSpacing(4);

        m_pickPillBtn = new QPushButton(m_promptText, row1);
        m_pickPillBtn->setCheckable(true);
        m_pickPillBtn->setFixedHeight(UiMetrics::controlHeight());
        m_pickPillBtn->setToolTip(QStringLiteral("激活三维几何拓扑拾取，在视口中点选目标对象，按住 Ctrl 可多选"));

        m_clearBtn = new QToolButton(row1);
        m_clearBtn->setIcon(QIcon(QStringLiteral(":/mMainWidgets/Icon/shanchu3x.png")));
        m_clearBtn->setToolTip(QStringLiteral("清空已选对象"));
        m_clearBtn->setFixedSize(UiMetrics::controlHeight(), UiMetrics::controlHeight());

        hLay->addWidget(m_pickPillBtn, 1);
        hLay->addWidget(m_clearBtn);
        vLay->addWidget(row1);

        if (showTangentChainOption || showCoplanarHoleExpand)
        {
            auto* row2 = new QWidget(this);
            auto* optLay = new QHBoxLayout(row2);
            optLay->setContentsMargins(0, 0, 0, 0);
            optLay->setSpacing(6);

            if (showTangentChainOption)
            {
                m_tangentChainChk = new QCheckBox(QStringLiteral("相切边链自动追踪"), row2);
                m_tangentChainChk->setChecked(true);
                optLay->addWidget(m_tangentChainChk);
            }
            if (showCoplanarHoleExpand)
            {
                m_expandHoleBtn = new QPushButton(QStringLiteral("扩展同径孔组"), row2);
                m_expandHoleBtn->setFixedHeight(22);
                m_expandHoleBtn->setToolTip(QStringLiteral("自动查找并加入与当前已选圆柱孔同平面、等直径的全部孔面"));
                optLay->addWidget(m_expandHoleBtn);
                connect(m_expandHoleBtn, &QPushButton::clicked, this, [this] {
                    if (!m_lastDoc || m_hits.empty())
                        return;
                    const auto more = m_lastDoc->findCoplanarSameDiameterHoles(m_hits.back());
                    for (const auto& h : more)
                    {
                        if (std::find(m_hits.begin(), m_hits.end(), h) == m_hits.end())
                            m_hits.push_back(h);
                    }
                    refreshBadgeText(m_lastDoc);
                    syncViewportHighlight();
                    emit hitsChanged();
                });
            }
            optLay->addStretch(1);
            vLay->addWidget(row2);
        }

        this->installEventFilter(this);
        if (m_tangentChainChk)
            m_tangentChainChk->installEventFilter(this);
        if (m_expandHoleBtn)
            m_expandHoleBtn->installEventFilter(this);

        connect(m_pickPillBtn, &QPushButton::clicked, this, [this](bool checked) {
            // 配合面板中重复点击当前行仍表示在此行拾取，不能退回普通视口选择。
            if (checked || (m_selState && m_selState->pickingAssemblyMate) ||
                !MxPickTargetHub::instance().isActiveOwner(this))
                activatePick();
            else
                deactivatePick();
        });
        connect(m_clearBtn, &QToolButton::clicked, this, [this] {
            clearHits(true);
            activatePick();
        });

        MxPickTargetHub::instance().registerHighlightContributor(this, [this] {
            MxPickTargetHub::PickerHighlightSnapshot snap;
            snap.pickedTopoHits           = m_hits;
            snap.inactiveTempColor        = QColor(56, 148, 236);
            snap.showTempTopoWhenInactive = true;
            return snap;
        });

        updatePillStyle(false);
    }

    bool MxTopoPickRowWidget::eventFilter(QObject* watched, QEvent* event)
    {
        if (event && isEnabled() &&
            (watched == this || watched == m_tangentChainChk || watched == m_expandHoleBtn) &&
            (event->type() == QEvent::MouseButtonPress || event->type() == QEvent::FocusIn))
        {
            if (!MxPickTargetHub::instance().isActiveOwner(this))
                activatePick();
        }
        return QWidget::eventFilter(watched, event);
    }

    MxTopoPickRowWidget::~MxTopoPickRowWidget()
    {
        MxPickTargetHub::instance().unregisterHighlightContributor(this);
        MxPickTargetHub::instance().deactivateReceiver(this);
    }

    void MxTopoPickRowWidget::setHits(const std::vector<MxGeo::SmartPickHit>& hits,
                                      const MxGeo::MxAssemblyDocument* docForLabel,
                                      bool emitSig)
    {
        m_hits.clear();
        for (const auto& h : hits)
        {
            if (!h.isValid())
                continue;
            if (m_filterMode == MxRender::PickFilterMode::FaceOnly && h.topoKind != MxGeo::TopoKind::Face)
                continue;
            if (m_filterMode == MxRender::PickFilterMode::EdgeOnly && h.topoKind != MxGeo::TopoKind::Edge)
                continue;
            m_hits.push_back(h);
            if (!m_allowMulti)
                break;
        }
        if (docForLabel)
            m_lastDoc = docForLabel;
        refreshBadgeText(m_lastDoc);
        syncViewportHighlight();
        if (emitSig)
            emit hitsChanged();
    }

    void MxTopoPickRowWidget::clearHits(bool emitSig)
    {
        m_hits.clear();
        refreshBadgeText(m_lastDoc);
        syncViewportHighlight();
        if (emitSig)
            emit hitsChanged();
    }

    uint32_t MxTopoPickRowWidget::primaryNodeId() const
    {
        return m_hits.empty() ? 0u : m_hits.front().instanceNodeId;
    }

    std::vector<uint32_t> MxTopoPickRowWidget::subIndicesForPrimaryNode() const
    {
        std::vector<uint32_t> out;
        const uint32_t nid = primaryNodeId();
        if (nid == 0)
            return out;
        for (const auto& h : m_hits)
        {
            if (h.instanceNodeId == nid && h.subShapeIndex > 0 &&
                std::find(out.begin(), out.end(), h.subShapeIndex) == out.end())
            {
                out.push_back(h.subShapeIndex);
            }
        }
        return out;
    }

    void MxTopoPickRowWidget::activatePick()
    {
        if (m_pickPillBtn)
        {
            QSignalBlocker b(m_pickPillBtn);
            m_pickPillBtn->setChecked(true);
        }
        updatePillStyle(true);

        MxPickTargetHub::instance().activateReceiver(
            this,
            [this](const MxGeo::MxAssemblyDocument& doc, const MxGeo::SmartPickHit& rawHit, float exp) -> bool {
                m_lastDoc = &doc;
                MxGeo::SmartPickHit hit = rawHit;
                if (m_filterMode == MxRender::PickFilterMode::FaceOnly && hit.topoKind != MxGeo::TopoKind::Face)
                    return false;
                if (m_filterMode == MxRender::PickFilterMode::EdgeOnly && hit.topoKind != MxGeo::TopoKind::Edge)
                    return false;
                if (m_filterMode == MxRender::PickFilterMode::PartOnly)
                {
                    hit.topoKind = MxGeo::TopoKind::Part;
                    hit.subShapeIndex = 1;
                }

                if (!m_allowMulti)
                {
                    m_hits.clear();
                    m_hits.push_back(hit);
                }
                else
                {
                    // 若开启相切边链自动追踪，自动沿 C1 连续边扩展
                    if (m_tangentChainChk && m_tangentChainChk->isChecked() && hit.topoKind == MxGeo::TopoKind::Edge)
                    {
                        const auto chain = doc.findTangentConnectedEdges(hit.instanceNodeId, hit.subShapeIndex, 6.0);
                        for (uint32_t eIdx : chain)
                        {
                            MxGeo::SmartPickHit ch = doc.enrichGpuPickHit(
                                hit.instanceNodeId, MxGeo::TopoKind::Edge, eIdx,
                                hit.worldHitPoint + QVector3D(0, 0, 10), QVector3D(0, 0, -1), exp);
                            if (std::find(m_hits.begin(), m_hits.end(), ch) == m_hits.end())
                                m_hits.push_back(ch);
                        }
                    }
                    else
                    {
                        auto it = std::find(m_hits.begin(), m_hits.end(), hit);
                        if (it != m_hits.end())
                            m_hits.erase(it);
                        else
                            m_hits.push_back(hit);
                    }
                }

                refreshBadgeText(&doc);
                syncViewportHighlight();
                emit hitsChanged();
                return true;
            },
            [this] {
                if (m_pickPillBtn)
                {
                    QSignalBlocker b(m_pickPillBtn);
                    m_pickPillBtn->setChecked(false);
                    updatePillStyle(false);
                }
            },
            m_filterMode);
    }

    void MxTopoPickRowWidget::deactivatePick()
    {
        if (m_pickPillBtn)
        {
            QSignalBlocker b(m_pickPillBtn);
            m_pickPillBtn->setChecked(false);
            updatePillStyle(false);
        }
        MxPickTargetHub::instance().deactivateReceiver(this);
    }

    void MxTopoPickRowWidget::setPromptText(const QString& prompt)
    {
        m_promptText = prompt;
        if (m_hits.empty() && m_pickPillBtn)
            refreshBadgeText(m_lastDoc);
    }

    void MxTopoPickRowWidget::refreshBadgeText(const MxGeo::MxAssemblyDocument* doc)
    {
        if (!m_pickPillBtn)
            return;
        if (m_hits.empty())
        {
            m_pickPillBtn->setText(m_promptText);
            m_pickPillBtn->setToolTip(m_selState && m_selState->pickingAssemblyMate
                ? QStringLiteral("选择零件几何。固定件自动作为参考，Tab 或 Alt 加左键切换遮挡候选。")
                : QStringLiteral("在视口中选择几何对象。"));
            return;
        }
        const uint32_t nid = m_hits.front().instanceNodeId;
        const QString partName = (doc && doc->node(nid)) ? doc->node(nid)->name : QStringLiteral("未命名零件");

        QString unitStr = QStringLiteral("个对象");
        if (m_filterMode == MxRender::PickFilterMode::FaceOnly) unitStr = QStringLiteral("个曲面");
        else if (m_filterMode == MxRender::PickFilterMode::EdgeOnly) unitStr = QStringLiteral("条边");
        else if (m_filterMode == MxRender::PickFilterMode::PartOnly) unitStr = QStringLiteral("个部件");

        if (m_hits.size() == 1 && (m_filterMode == MxRender::PickFilterMode::PartOnly ||
                                   (m_selState && m_selState->pickingAssemblyMate)))
        {
            m_pickPillBtn->setText(partName);
            m_pickPillBtn->setToolTip(m_selState && m_selState->pickingAssemblyMate ?
                partName+QStringLiteral("\n可重选固定面。改用活动零件作参考时，先清空参考件。") : partName);
        }
        else
        {
            m_pickPillBtn->setText(QStringLiteral("已选 %1 %2 · %3").arg(m_hits.size()).arg(unitStr, partName));
            m_pickPillBtn->setToolTip(m_pickPillBtn->text());
        }
    }

    void MxTopoPickRowWidget::updatePillStyle(bool active)
    {
        if (!m_pickPillBtn)
            return;
        const QString stripe = active ? QStringLiteral("#0D9488") : QStringLiteral("#94A3B8");
        const QString border = active ? QStringLiteral("#0D9488") : UiPalette::borderHex();
        m_pickPillBtn->setStyleSheet(QStringLiteral(
            "QPushButton { text-align:left; padding-left:8px; background-color:%1; color:%2;"
            " border:1px solid %3; border-left:4px solid %4; border-radius:%5px; }")
            .arg(active ? UiPalette::selectedHex() : UiPalette::surfaceHex(),
                 UiPalette::textHex(), border, stripe)
            .arg(UiMetrics::zoneRadius()));
    }

    void MxTopoPickRowWidget::syncViewportHighlight()
    {
        if (MxPickTargetHub::instance().hasSceneSelection())
        {
            MxPickTargetHub::instance().syncViewportPickerHighlights();
            return;
        }
        if (!m_selState)
            return;
        m_selState->selectedHits = m_hits;
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    // =========================================================================
    // 7. MxExprBuilderWidget（驱动与载荷激励函数表达式构建器 + 实时曲线画布）
    // =========================================================================
    namespace
    {
        class MiniExprWaveWidget final : public QWidget
        {
        public:
            explicit MiniExprWaveWidget(QWidget* parent = nullptr) : QWidget(parent)
            {
                setFixedHeight(78);
            }

            void setSamples(std::vector<double> ys, bool valid)
            {
                m_ys = std::move(ys);
                m_valid = valid;
                update();
            }

        protected:
            void paintEvent(QPaintEvent*) override
            {
                QPainter p(this);
                p.setRenderHint(QPainter::Antialiasing, true);
                const QRectF r = rect().adjusted(1, 1, -1, -1);
                p.setPen(QPen(UiPalette::border(), 1.0));
                p.setBrush(UiPalette::surface());
                p.drawRoundedRect(r, 3.0, 3.0);

                if (!m_valid || m_ys.size() < 2)
                {
                    p.setPen(UiPalette::muted());
                    p.drawText(r, Qt::AlignCenter, QStringLiteral("表达式待完善"));
                    return;
                }

                double yMin = m_ys.front();
                double yMax = m_ys.front();
                for (double v : m_ys)
                {
                    yMin = std::min(yMin, v);
                    yMax = std::max(yMax, v);
                }
                const double span = (std::abs(yMax - yMin) < 1e-9) ? 2.0 : (yMax - yMin);
                if (std::abs(yMax - yMin) < 1e-9)
                {
                    yMin -= 1.0;
                    yMax += 1.0;
                }

                const QRectF plot = r.adjusted(8, 12, -8, -12);
                // 零基线或中轴参考虚线
                p.setPen(QPen(UiPalette::border(), 1.0, Qt::DotLine));
                p.drawLine(QPointF(plot.left(), plot.center().y()), QPointF(plot.right(), plot.center().y()));

                QPainterPath path;
                for (std::size_t i = 0; i < m_ys.size(); ++i)
                {
                    const double tx = double(i) / double(m_ys.size() - 1);
                    const double ty = (m_ys[i] - yMin) / span;
                    const QPointF pt(plot.left() + tx * plot.width(),
                                     plot.bottom() - ty * plot.height());
                    if (i == 0) path.moveTo(pt);
                    else        path.lineTo(pt);
                }
                p.setPen(QPen(QColor(37, 99, 235), 1.8));
                p.drawPath(path);

                QFont f(UiMetrics::uiFontFamily());
                f.setPixelSize(UiMetrics::bodyFontSize());
                p.setFont(f);
                p.setPen(UiPalette::muted());
                p.drawText(r.adjusted(6, 2, -6, -2), Qt::AlignTop | Qt::AlignRight,
                           QStringLiteral("%1 ~ %2").arg(yMin, 0, 'g', 3).arg(yMax, 0, 'g', 3));
            }

        private:
            std::vector<double> m_ys;
            bool m_valid = true;
        };

        std::function<double(const QString&, double, bool*)>& Detail_customExprEvalSlot()
        {
            static std::function<double(const QString&, double, bool*)> s_eval;
            return s_eval;
        }

        std::function<bool(const QString&, bool, QString*)>& Detail_customExprCompileSlot()
        {
            static std::function<bool(const QString&, bool, QString*)> s_comp;
            return s_comp;
        }

        std::function<void(const QString&, const QString&, bool)>& Detail_curveDockPreviewSlot()
        {
            static std::function<void(const QString&, const QString&, bool)> s_prev;
            return s_prev;
        }
    } // namespace

    double MxExprBuilderWidget::evaluateAtTime(const QString& expr, double tSec, bool* outOk)
    {
        QString s = expr.trimmed();
        if (s.isEmpty())
        {
            if (outOk) *outOk = false;
            return 0.0;
        }

        auto replaceVars = [tSec](QString text) -> QString {
            const QString tStr = QStringLiteral("(%1)").arg(QString::number(tSec, 'g', 12));
            text.replace(QRegularExpression(QStringLiteral("\\bTIME\\b"), QRegularExpression::CaseInsensitiveOption), tStr);
            text.replace(QRegularExpression(QStringLiteral("\\bt\\b"), QRegularExpression::CaseInsensitiveOption), tStr);
            text.replace(QRegularExpression(QStringLiteral("\\b[xv]\\b"), QRegularExpression::CaseInsensitiveOption), QStringLiteral("(0.0)"));
            return text;
        };

        // 支持 STEP(t, t0, h0, t1, h1) 和 HAVERSINE(t, t0, h0, t1, h1) 标准多体激励函数
        auto evalStepFunc = [&](const QString& fnName, bool& matched, bool& valid) -> double {
            if (!s.startsWith(fnName + QStringLiteral("("), Qt::CaseInsensitive) || !s.endsWith(QLatin1Char(')')))
                return 0.0;
            const QString inner = s.mid(fnName.size() + 1, s.size() - fnName.size() - 2);
            const QStringList args = inner.split(QLatin1Char(','));
            if (args.size() != 5)
                return 0.0;
            matched = true;
            double vals[5] = {};
            for (int i = 0; i < 5; ++i)
            {
                const QString ai = replaceVars(args[i].trimmed());
                if (!MxFunctions::mCalcLineEdit::calculate(ai, vals[i]))
                {
                    valid = false;
                    return 0.0;
                }
            }
            valid = true;
            const double x = vals[0], x0 = vals[1], h0 = vals[2], x1 = vals[3], h1 = vals[4];
            if (x <= x0) return h0;
            if (x >= x1 || std::abs(x1 - x0) < 1e-12) return h1;
            const double u = (x - x0) / (x1 - x0);
            if (fnName.compare(QStringLiteral("HAVERSINE"), Qt::CaseInsensitive) == 0)
                return h0 + (h1 - h0) * 0.5 * (1.0 - std::cos(M_PI * u));
            return h0 + (h1 - h0) * u * u * (3.0 - 2.0 * u);
        };

        bool matched = false, stepValid = false;
        double stepVal = evalStepFunc(QStringLiteral("STEP"), matched, stepValid);
        if (!matched)
            stepVal = evalStepFunc(QStringLiteral("HAVERSINE"), matched, stepValid);
        if (matched)
        {
            if (outOk) *outOk = stepValid;
            return stepVal;
        }

        // 优先调用注入的高性能状态表达式编译引擎（支持 t, time, x, v, step, clamp, if_pos 等完整函数集）
        if (auto& extFn = Detail_customExprEvalSlot(); extFn)
        {
            bool extOk = false;
            const double val = extFn(s, tSec, &extOk);
            if (extOk)
            {
                if (outOk) *outOk = true;
                return val;
            }
        }

        const QString replaced = replaceVars(s);
        double res = 0.0;
        const bool ok = MxFunctions::mCalcLineEdit::calculate(replaced, res);
        if (outOk) *outOk = ok;
        return ok ? res : 0.0;
    }

    void MxExprBuilderWidget::setCustomTimeEvaluator(std::function<double(const QString&, double, bool*)> evaluator)
    {
        Detail_customExprEvalSlot() = std::move(evaluator);
    }

    void MxExprBuilderWidget::setCustomCompileValidator(std::function<bool(const QString&, bool, QString*)> validator)
    {
        Detail_customExprCompileSlot() = std::move(validator);
    }

    void MxExprBuilderWidget::setCurveDockPreviewHandler(
        std::function<void(const QString& expr, const QString& unit, bool allowStateVars)> handler)
    {
        Detail_curveDockPreviewSlot() = std::move(handler);
    }

    void MxExprBuilderWidget::setModelFunctions(ModelValidator validator, ModelEditor editor)
    {
        m_modelValidator = std::move(validator);
        m_modelEditor = std::move(editor);
        m_btnModel->setVisible(bool(m_modelEditor));
        setUnitText(m_unitText);
    }

    void MxExprBuilderWidget::applyEditedExpression(const QString& value)
    {
        if (value.trimmed() != expression())
            m_exprEdit->setPlainText(value.trimmed());
    }

    void MxExprBuilderWidget::openHighResPreviewDialog()
    {
        if (m_modelEditor && (property("mxUsesMeasurement").toBool() || QRegularExpression(QStringLiteral("\\b(?:x|v)\\b")).match(expression()).hasMatch()))
        {
            m_modelEditor(m_unitText, true);
            return;
        }
        if (auto& dockPrev = Detail_curveDockPreviewSlot(); dockPrev)
        {
            dockPrev(expression(), m_unitText, m_allowStateVars);
            return;
        }

        QDialog dlg(window());
        dlg.setWindowTitle(QStringLiteral("函数曲线预览"));
        dlg.resize(560, 340);
        auto* lay = new QVBoxLayout(&dlg);
        auto* titleLbl = new QLabel(QStringLiteral("表达式: %1").arg(expression()), &dlg);
        lay->addWidget(titleLbl);

        auto* canvas = new MiniExprWaveWidget(&dlg);
        canvas->setMinimumHeight(240);
        std::vector<double> ys;
        ys.reserve(401);
        bool allOk = !expression().isEmpty();
        double minY = 1e30, maxY = -1e30;
        for (int i = 0; i <= 400 && allOk; ++i)
        {
            bool ok = false;
            const double y = evaluateAtTime(expression(), double(i) / 40.0, &ok);
            if (!ok) allOk = false;
            minY = std::min(minY, y);
            maxY = std::max(maxY, y);
            ys.push_back(y);
        }
        canvas->setSamples(std::move(ys), allOk);
        lay->addWidget(canvas, 1);

        auto* statLbl = new QLabel(allOk
            ? QStringLiteral("语法正确 | 最小值: %1   最大值: %2")
                  .arg(minY, 0, 'g', 5).arg(maxY, 0, 'g', 5)
            : QStringLiteral("表达式语法错误，请检查括号或变量名"), &dlg);
        lay->addWidget(statLbl);
        dlg.exec();
    }

    MxExprBuilderWidget::MxExprBuilderWidget(const QString& initialExpr,
                                             QWidget* parent,
                                             const QString& unitText,
                                             bool allowStateVars)
        : QWidget(parent)
        , m_unitText(unitText)
        , m_allowStateVars(allowStateVars)
    {
        setMinimumWidth(0);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);

        auto* vLay = new QVBoxLayout(this);
        vLay->setContentsMargins(0, 0, 0, 0);
        vLay->setSpacing(4);

        // 1. 多行函数表达式编辑框（固定高 64 px，1:1 还原 mMotionExprBuilderWidget，支持 250px 窄栏零裁切）
        m_exprEdit = new QPlainTextEdit(initialExpr, this);
        m_exprEdit->setObjectName(QStringLiteral("mxMotionExprEdit"));
        auto formulaFont=font();
        formulaFont.setFamily(UiMetrics::uiFontFamily());
        formulaFont.setPixelSize(UiMetrics::bodyFontSize());
        formulaFont.setWeight(QFont::Normal);
        m_exprEdit->setFont(formulaFont);
        m_exprEdit->document()->setDefaultFont(formulaFont);
        m_exprEdit->setFixedHeight(UiMetrics::controlHeight()*2+8);
        m_exprEdit->setMinimumWidth(0);
        m_exprEdit->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        m_exprEdit->setPlaceholderText(QStringLiteral("输入表达式"));
        vLay->addWidget(m_exprEdit);

        // 2. 实时编译状态与右对齐物理单位栏
        auto* statusRow = new QWidget(this);
        statusRow->setMinimumWidth(0);
        auto* stLay = new QHBoxLayout(statusRow);
        stLay->setContentsMargins(0, 0, 0, 0);
        stLay->setSpacing(4);
        m_statusBadge = new QLabel(QStringLiteral("语法正确"), statusRow);
        m_statusBadge->setMinimumWidth(0);
        m_unitLabel   = new QLabel(statusRow);
        m_unitLabel->setMinimumWidth(0);
        m_unitLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
        m_unitLabel->setStyleSheet(QStringLiteral("color:%1;").arg(UiPalette::labelHex()));
        stLay->addWidget(m_statusBadge, 1);
        stLay->addWidget(m_unitLabel);
        vLay->addWidget(statusRow);

        // 3. 函数分类选择框 + 函数/变量列表与“插入”按钮
        m_cmbCategory = new QComboBox(this);
        m_cmbCategory->setMinimumWidth(0);
        m_cmbCategory->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        m_cmbCategory->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        m_cmbCategory->setObjectName("mxFormulaGroup");
        m_cmbCategory->setMinimumContentsLength(4);
        m_cmbCategory->setFixedHeight(UiMetrics::controlHeight());
        m_cmbCategory->addItem(QStringLiteral("数学函数"), 0);
        m_cmbCategory->addItem(QStringLiteral("变量与常数"), 1);
        vLay->addWidget(m_cmbCategory);

        auto* fnRow = new QWidget(this);
        fnRow->setMinimumWidth(0);
        auto* fnLay = new QHBoxLayout(fnRow);
        fnLay->setContentsMargins(0, 0, 0, 0);
        fnLay->setSpacing(4);

        m_cmbFunction = new QComboBox(fnRow);
        m_cmbFunction->setMinimumWidth(0);
        m_cmbFunction->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        m_cmbFunction->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        m_cmbFunction->setObjectName("mxFormulaChoice");
        m_cmbFunction->setMinimumContentsLength(4);
        m_cmbFunction->setFixedHeight(UiMetrics::controlHeight());

        m_btnInsert = new QPushButton(QStringLiteral("插入"), fnRow);
        m_btnInsert->setObjectName("mxFormulaInsert");
        m_btnInsert->setProperty("mxBtnNoMinCap", true);
        m_btnInsert->setToolTip(QStringLiteral("在光标处插入选中的函数或变量。"));
        m_btnInsert->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        m_btnInsert->setStyleSheet(QStringLiteral("QPushButton#mxFormulaInsert { width:auto; min-width:0px; padding:0px 3px; }"));
        m_btnInsert->setFixedHeight(UiMetrics::controlHeight());
        m_btnInsert->setMaximumWidth(4*UiMetrics::bodyFontSize());

        fnLay->addWidget(m_cmbFunction, 3);
        fnLay->addWidget(m_btnInsert, 1);
        vLay->addWidget(fnRow);

        // 4. 2x4 算术运算符快捷键盘 (+ - * / ^ ( ) ,)
        auto* padWidget = new QWidget(this);
        padWidget->setMinimumWidth(0);
        auto* padGrid = new QGridLayout(padWidget);
        padGrid->setContentsMargins(0, 0, 0, 0);
        padGrid->setHorizontalSpacing(3);
        padGrid->setVerticalSpacing(3);

        static const char* kOps[8] = {"+", "-", "*", "/", "^", "(", ")", ","};
        for (int i = 0; i < 8; ++i)
        {
            const QString opStr = QString::fromLatin1(kOps[i]);
            auto* opBtn = new QPushButton(opStr, padWidget);
            opBtn->setProperty("mxBtnNoMinCap", true);
            opBtn->setMinimumWidth(0);
            opBtn->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            opBtn->setFixedHeight(23);
            opBtn->setToolTip(QStringLiteral("在表达式光标处插入运算符 %1").arg(opStr));
            opBtn->setStyleSheet(QStringLiteral("QPushButton { width:auto; min-width: 0px; padding: 0px 2px; }"));
            connect(opBtn, &QPushButton::clicked, this, [this, opStr] {
                if (!m_exprEdit)
                    return;
                m_exprEdit->insertPlainText(opStr);
                m_exprEdit->setFocus();
            });
            padGrid->addWidget(opBtn, i / 4, i % 4);
            padGrid->setColumnStretch(i % 4, 1);
        }
        vLay->addWidget(padWidget);

        // 5. 底部右对齐“预览曲线”按钮（直接绘制 401 点至底部“函数与曲线”停靠窗）
        auto* prevRow = new QWidget(this);
        prevRow->setMinimumWidth(0);
        auto* pvLay = new QHBoxLayout(prevRow);
        pvLay->setContentsMargins(0, 0, 0, 0);
        pvLay->setSpacing(6);
        m_btnModel = new QPushButton(QStringLiteral("函数编辑器…"), prevRow);
        m_btnModel->setObjectName(QStringLiteral("mxModelFunctionEditor"));
        m_btnModel->setFixedHeight(UiMetrics::controlHeight());
        m_btnModel->setToolTip(QStringLiteral("插入测量、运动体或参数，检查单位并试算函数"));
        m_btnModel->hide();
        connect(m_btnModel, &QPushButton::clicked, this, [this] {
            if (m_modelEditor) m_modelEditor(m_unitText, false);
        });
        pvLay->addWidget(m_btnModel);
        pvLay->addStretch(1);
        m_btnPreview = new QPushButton(QStringLiteral("预览曲线"), prevRow);
        m_btnPreview->setProperty("mxBtnNoMinCap", true);
        m_btnPreview->setMinimumWidth(0);
        m_btnPreview->setFixedHeight(UiMetrics::controlHeight());
        m_btnPreview->setToolTip(QStringLiteral("采样计算当前函数表达式并在绘图窗预览高分辨率波形曲线"));
        m_btnPreview->setStyleSheet(QStringLiteral("QPushButton { min-width: 0px; padding: 0px 10px; }"));
        connect(m_btnPreview, &QPushButton::clicked, this, &MxExprBuilderWidget::openHighResPreviewDialog);
        pvLay->addWidget(m_btnPreview);
        vLay->addWidget(prevRow);

        connect(m_cmbCategory, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
            rebuildFunctionCatalog();
        });
        connect(m_btnInsert, &QPushButton::clicked, this, &MxExprBuilderWidget::insertSelectedFunctionToken);
        connect(m_exprEdit, &QPlainTextEdit::textChanged, this, [this] {
            refreshValidationStatus();
            const QString cur = expression();
            emit expressionChanged(cur);
            if (m_syntaxValid)
                emit expressionAccepted(cur);
        });

        setUnitText(m_unitText);
        rebuildFunctionCatalog();
        refreshValidationStatus();
    }

    void MxExprBuilderWidget::rebuildFunctionCatalog()
    {
        if (!m_cmbFunction || !m_cmbCategory)
            return;
        if(!m_cmbCategory->currentData().isValid())return;
        MxFormulaUi::functionChoices(m_cmbFunction,m_cmbCategory->currentData().toInt(),
                                      property("mxUsesMeasurement").toBool(),m_allowStateVars);
    }

    void MxExprBuilderWidget::insertSelectedFunctionToken()
    {
        if(!m_exprEdit || !m_cmbFunction || !m_cmbCategory->currentData().isValid())return;
        MxFormulaUi::insertTemplate(m_exprEdit,m_cmbFunction->currentData().toStringList().value(0));
    }

    void MxExprBuilderWidget::refreshValidationStatus()
    {
        const QString ex = expression();
        QString errMsg;
        bool valid = !ex.isEmpty();
        if (valid)
        {
            if (m_modelValidator)
                valid = m_modelValidator(ex, m_unitText, &errMsg);
            else if (auto& compFn = Detail_customExprCompileSlot(); compFn)
            {
                valid = compFn(ex, m_allowStateVars, &errMsg);
            }
            else
            {
                bool ok0 = false, ok1 = false;
                (void)evaluateAtTime(ex, 0.0, &ok0);
                (void)evaluateAtTime(ex, 0.25, &ok1);
                valid = ok0 && ok1;
                if (!valid)
                    errMsg = QStringLiteral("语法错误");
            }
        }
        else
        {
            errMsg = QStringLiteral("表达式为空");
        }

        if(m_cmbCategory->currentData().isValid() &&
           (m_cmbFunction->property("physicalCatalog").toBool()!=property("mxUsesMeasurement").toBool() ||
            m_cmbFunction->property("stateCatalog").toBool()!=m_allowStateVars))rebuildFunctionCatalog();
        m_syntaxValid = valid;
        if (m_statusBadge)
        {
            m_statusBadge->setToolTip(errMsg.isEmpty()?m_statusBadge->property("expressionVariables").toString():errMsg);
            m_statusBadge->setText(valid ? (property("mxUsesMeasurement").toBool() ? QStringLiteral("量纲正确") : QStringLiteral("语法正确"))
                                         : (errMsg.isEmpty() ? QStringLiteral("语法错误") : errMsg));
            m_statusBadge->setWordWrap(!valid);
            m_statusBadge->setStyleSheet(QStringLiteral("color:%1;")
                .arg(valid ? QStringLiteral("#2E7D32") : QStringLiteral("#C62828")));
        }
        if (m_btnPreview)
            m_btnPreview->setEnabled(valid);
    }

    void MxExprBuilderWidget::setUnitText(const QString& unitText)
    {
        m_unitText = unitText;
        setProperty("mxOutputUnit",unitText);
        if (m_modelValidator) refreshValidationStatus();
        if (!m_unitLabel)
            return;
        const bool prescribed=property("mxTimeOnly").toBool() ||
            (property("mxDriveFormula").toBool() && m_unitText!="N" && m_unitText!="N·mm");
        const QString varHint=prescribed?QStringLiteral("t 与参数"):m_modelEditor?(m_allowStateVars?QStringLiteral("t、x、v 与模型变量"):QStringLiteral("t 与模型变量")):
            (m_allowStateVars?QStringLiteral("变量 t, x, v"):QStringLiteral("变量 t / s"));
        m_unitLabel->setText(m_unitText.isEmpty()?QString():QStringLiteral("单位: %1").arg(m_unitText));
        m_unitLabel->setToolTip(varHint);
        if (m_statusBadge) {
            m_statusBadge->setProperty("expressionVariables",varHint);
            if (m_syntaxValid) m_statusBadge->setToolTip(varHint);
        }
    }

    void MxExprBuilderWidget::setAllowStateVariables(bool allow)
    {
        if (m_allowStateVars == allow)
            return;
        m_allowStateVars = allow;
        setUnitText(m_unitText);
        rebuildFunctionCatalog();
        refreshValidationStatus();
    }

    QString MxExprBuilderWidget::expression() const
    {
        return m_exprEdit ? m_exprEdit->toPlainText().trimmed() : QString();
    }

    void MxExprBuilderWidget::setExpression(const QString& expr)
    {
        if (m_exprEdit)
        {
            QSignalBlocker b(m_exprEdit);
            m_exprEdit->setPlainText(expr);
            refreshValidationStatus();
        }
    }
} // namespace MxUi
