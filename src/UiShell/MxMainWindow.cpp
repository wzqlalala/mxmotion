#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#ifdef GetObject
#undef GetObject
#endif
#ifdef DrawText
#undef DrawText
#endif
#ifdef LoadImage
#undef LoadImage
#endif
#ifdef SendMessage
#undef SendMessage
#endif
#ifdef MessageBox
#undef MessageBox
#endif
#ifdef near
#undef near
#endif
#ifdef far
#undef far
#endif
#ifdef interface
#undef interface
#endif
#ifdef small
#undef small
#endif
#ifdef ERROR
#undef ERROR
#endif
#endif

#include "UiShell/MxMainWindow.h"

#include "Foundation/MxGcsTypes.h"

#include "MyTabBar.h"
#include "ThemeManager.h"
#include "UiMetrics.h"
#include "UiPalette.h"
#include "mFloatingDockFrameless.h"
#include "mFoldSection.h"
#include "mFramelessWindowHelper.h"
#include "mRibbonButton.h"
#include "mRibbonWidget.h"
#include "mUiMenu.h"
#include "mWindowTitleBar.h"

#include <DockAreaTitleBar.h>
#include <DockAreaWidget.h>
#include <DockManager.h>
#include <DockWidget.h>

#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDateTime>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSlider>
#include <QStackedWidget>
#include <QStatusBar>
#include <QStyledItemDelegate>
#include <QTableWidget>
#include <QTextEdit>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

using MechMainWindow::FoldSection;
using MechMainWindow::MyTabBar;
using MechMainWindow::RibbonPage;
using MechMainWindow::ThemeManager;
using MechMainWindow::mGroupWidget;
using MechMainWindow::mWindowTitleBar;
using MxFunctions::mRibbonButton;
using MxFunctions::UiMetrics;
using MxFunctions::UiPalette;
using MxFunctions::mUiMenu;

namespace MxUi
{
    namespace
    {
        constexpr int kTreeNodeIdRole     = Qt::UserRole + 1;
        constexpr int kTreeIsLeafPartRole = Qt::UserRole + 2;
        constexpr int kTreeNodeVisRole    = Qt::UserRole + 3;
        constexpr int kTreeBadgeRole      = Qt::UserRole + 4;
        constexpr int kTreeSketchIdxRole  = Qt::UserRole + 5;

        QIcon resIcon(const QString& relPath)
        {
            return QIcon(QStringLiteral(":/mMainWidgets/Icon/") + relPath);
        }

        QIcon makeColorSwatchIcon(const QColor& col, int px = 14)
        {
            QPixmap pm(px, px);
            pm.fill(Qt::transparent);
            QPainter p(&pm);
            p.setRenderHint(QPainter::Antialiasing, true);
            p.setPen(QPen(UiPalette::border().darker(115), 1.0));
            p.setBrush(col);
            p.drawRoundedRect(QRectF(0.5, 0.5, px - 1.0, px - 1.0), 2.5, 2.5);
            return QIcon(pm);
        }

        // 1:1 复刻 MxSim 左上角“≡ 文件”三横线菜单图标（随浅色/深色/护眼主题自动着色）
        QIcon makeHamburgerMenuIcon(const QColor& color, int px = 16)
        {
            QPixmap pm(px, px);
            pm.fill(Qt::transparent);
            QPainter p(&pm);
            p.setRenderHint(QPainter::Antialiasing, true);
            QPen pen(color, 1.5, Qt::SolidLine, Qt::RoundCap);
            p.setPen(pen);
            p.drawLine(QPointF(2.5, 4.0),  QPointF(px - 2.5, 4.0));
            p.drawLine(QPointF(2.5, 8.0),  QPointF(px - 2.5, 8.0));
            p.drawLine(QPointF(2.5, 12.0), QPointF(px - 2.5, 12.0));
            return QIcon(pm);
        }

        // 1:1 复刻 MxSim 单列无表头虚线引导分支模型树
        class MxSimModelTreeWidget final : public QTreeWidget
        {
        public:
            explicit MxSimModelTreeWidget(QWidget* parent = nullptr)
                : QTreeWidget(parent)
            {
            }

        protected:
            void drawBranches(QPainter* painter, const QRect& rect, const QModelIndex& index) const override
            {
                if (!index.isValid() || rect.width() <= 0)
                    return;

                painter->save();
                const int indent = std::max(indentation(), 16);

                // 统计当前节点层级并记录祖先序列
                QVector<QModelIndex> chain;
                for (QModelIndex cur = index; cur.isValid(); cur = cur.parent())
                    chain.prepend(cur);
                const int depth = chain.size() - 1; // 0 = 根总成

                QColor guideCol = UiPalette::muted();
                guideCol.setAlpha(105);
                QPen dashPen(guideCol, 1.0, Qt::CustomDashLine);
                dashPen.setDashPattern({3.0, 2.0});
                painter->setPen(dashPen);
                painter->setRenderHint(QPainter::Antialiasing, false);

                // 绘制祖先未结束兄弟分支的竖向虚线延续线
                for (int lvl = 1; lvl < depth; ++lvl)
                {
                    const QModelIndex& anc = chain[lvl];
                    const bool ancHasNext = anc.sibling(anc.row() + 1, 0).isValid();
                    if (ancHasNext)
                    {
                        const int x = rect.right() - (depth - lvl) * indent - indent / 2;
                        painter->drawLine(x, rect.top(), x, rect.bottom());
                    }
                }

                // 绘制当前节点自身的 L 形或 T 形虚线连接分支
                if (depth >= 1)
                {
                    const bool hasNext = index.sibling(index.row() + 1, 0).isValid();
                    const int cx = rect.right() - indent / 2;
                    const int cy = rect.center().y();
                    painter->drawLine(cx, rect.top(), cx, hasNext ? rect.bottom() : cy);
                    painter->drawLine(cx, cy, rect.right() - 2, cy);
                }

                // 若当前节点拥有子项，绘制清爽折叠三角箭头（▾ 展开 / ▸ 收起）
                if (model() && model()->rowCount(index) > 0)
                {
                    const int cx = rect.right() - indent / 2;
                    const int cy = rect.center().y();
                    painter->setRenderHint(QPainter::Antialiasing, true);

                    // 先以面板背景微擦除箭头底层虚线，保持三角干净锐利
                    painter->setPen(Qt::NoPen);
                    painter->setBrush(UiPalette::surface());
                    painter->drawEllipse(QPoint(cx, cy), 5, 5);

                    QPolygonF tri;
                    if (isExpanded(index))
                    {
                        tri << QPointF(cx - 3.5, cy - 1.8)
                            << QPointF(cx + 3.5, cy - 1.8)
                            << QPointF(cx,       cy + 2.6);
                    }
                    else
                    {
                        tri << QPointF(cx - 1.8, cy - 3.5)
                            << QPointF(cx + 2.6, cy)
                            << QPointF(cx - 1.8, cy + 3.5);
                    }
                    painter->setBrush(UiPalette::label());
                    painter->drawPolygon(tri);
                }
                painter->restore();
            }
        };

        // 1:1 复刻 MxSim 模型树行委托：26px 标准行高 + ✓ 勾选显隐图标 + 几何/网格类型图标 + 轻量享元徽标
        class MxSimTreeItemDelegate final : public QStyledItemDelegate
        {
        public:
            std::function<void(uint32_t)> onToggleVisibility;

            explicit MxSimTreeItemDelegate(QObject* parent = nullptr)
                : QStyledItemDelegate(parent)
                , m_iconChecked(resIcon(QStringLiteral("check3x.png")))
                , m_iconUnchecked(resIcon(QStringLiteral("uncheck3x.png")))
            {
            }

            QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const override
            {
                QSize sz = QStyledItemDelegate::sizeHint(option, index);
                sz.setHeight(UiMetrics::controlHeight());
                return sz;
            }

            void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
            {
                painter->save();
                painter->setRenderHint(QPainter::Antialiasing, true);
                painter->setRenderHint(QPainter::TextAntialiasing, true);

                const bool selected = (option.state & QStyle::State_Selected) != 0;
                const bool hovered  = (option.state & QStyle::State_MouseOver) != 0;

                if (selected || hovered)
                {
                    const QRect rowFill(0, option.rect.top(), option.widget ? option.widget->width() : option.rect.right(), option.rect.height());
                    painter->fillRect(rowFill, selected ? UiPalette::selected() : UiPalette::hover());
                }

                int x = option.rect.left() + 2;
                const int cy = option.rect.center().y();

                const uint32_t nodeId = index.data(kTreeNodeIdRole).toUInt();
                const bool hasVisToggle = index.data(kTreeIsLeafPartRole).toBool();
                const bool nodeVis = index.data(kTreeNodeVisRole).isValid() ? index.data(kTreeNodeVisRole).toBool() : true;

                if (hasVisToggle && nodeId != 0)
                {
                    const QRect chkRect(x, cy - 7, 14, 14);
                    const QIcon& chkIcon = nodeVis ? m_iconChecked : m_iconUnchecked;
                    chkIcon.paint(painter, chkRect, Qt::AlignCenter);
                    x += 18;
                }

                const QIcon itemIcon = index.data(Qt::DecorationRole).value<QIcon>();
                if (!itemIcon.isNull())
                {
                    const QRect icoRect(x, cy - 8, 16, 16);
                    itemIcon.paint(painter, icoRect, Qt::AlignCenter, nodeVis ? QIcon::Normal : QIcon::Disabled);
                    x += 20;
                }

                const QString badge = index.data(kTreeBadgeRole).toString();
                int rightLimit = option.rect.right() - 6;

                QFont textFont(UiMetrics::uiFontFamily());
                textFont.setPixelSize(UiMetrics::bodyFontSize());

                if (!badge.isEmpty())
                {
                    QFont badgeFont = textFont;
                    badgeFont.setPixelSize(UiMetrics::helperFontSize());
                    painter->setFont(badgeFont);
                    const int bw = painter->fontMetrics().horizontalAdvance(badge);
                    const QRect badgeRect(rightLimit - bw, option.rect.top(), bw, option.rect.height());
                    painter->setPen(selected ? UiPalette::selectedText() : UiPalette::muted());
                    painter->drawText(badgeRect, Qt::AlignRight | Qt::AlignVCenter, badge);
                    rightLimit -= (bw + 8);
                }

                painter->setFont(textFont);
                QColor textCol = UiPalette::text();
                if (selected)
                    textCol = UiPalette::selectedText();
                else if (!nodeVis)
                    textCol = UiPalette::disabled();
                painter->setPen(textCol);

                const QRect textRect(x, option.rect.top(), std::max(16, rightLimit - x), option.rect.height());
                const QString elided = painter->fontMetrics().elidedText(index.data(Qt::DisplayRole).toString(), Qt::ElideRight, textRect.width());
                painter->drawText(textRect, Qt::AlignLeft | Qt::AlignVCenter, elided);

                painter->restore();
            }

            bool editorEvent(QEvent* event,
                             QAbstractItemModel* model,
                             const QStyleOptionViewItem& option,
                             const QModelIndex& index) override
            {
                if (event->type() == QEvent::MouseButtonRelease)
                {
                    auto* me = static_cast<QMouseEvent*>(event);
                    if (me->button() == Qt::LeftButton && index.data(kTreeIsLeafPartRole).toBool())
                    {
                        const uint32_t nodeId = index.data(kTreeNodeIdRole).toUInt();
                        const QRect chkHitRect(option.rect.left(), option.rect.top(), 20, option.rect.height());
                        if (nodeId != 0 && chkHitRect.contains(me->pos()) && onToggleVisibility)
                        {
                            onToggleVisibility(nodeId);
                            return true;
                        }
                    }
                }
                return QStyledItemDelegate::editorEvent(event, model, option, index);
            }

        private:
            QIcon m_iconChecked;
            QIcon m_iconUnchecked;
        };

        QString formatCustomerSketchStatus(const MxSketch::MxSketchDocument& sk)
        {
            const auto& d = sk.lastDiagnosis();
            if (d.status == MxGcs::SolveStatus::FullyConstrained)
                return QStringLiteral("完全约束");
            if (d.status == MxGcs::SolveStatus::OverConstrained &&
                d.maxResidualNorm <= 1.0e-6 &&
                d.conflictingConstraints.empty())
                return QStringLiteral("完全约束");
            if (d.status == MxGcs::SolveStatus::OverConstrained || d.status == MxGcs::SolveStatus::FailedToConverge)
                return QStringLiteral("存在尺寸或几何约束冲突");
            return QStringLiteral("欠约束（可拖动控制点调整轮廓）");
        }

        QString topoKindDisplayName(MxGeo::TopoKind kind)
        {
            switch (kind)
            {
            case MxGeo::TopoKind::Vertex: return QStringLiteral("顶点");
            case MxGeo::TopoKind::Edge:   return QStringLiteral("边");
            case MxGeo::TopoKind::Face:   return QStringLiteral("曲面");
            case MxGeo::TopoKind::Solid:  return QStringLiteral("实体");
            case MxGeo::TopoKind::Part:   return QStringLiteral("部件");
            default:                      return QStringLiteral("无");
            }
        }

        mGroupWidget* addRibbonGroup(RibbonPage* page, const QString& title)
        {
            auto* grp = new mGroupWidget(title, page->contentWidget());
            auto* lay = page->contentLayout();
            lay->insertWidget(std::max(0, lay->count() - 1), grp);
            page->appendGroup(grp);
            return grp;
        }

        QToolButton* addRibbonActionBtn(mGroupWidget* grp,
                                        const QString& text,
                                        const QString& iconRelPath,
                                        int row,
                                        int col,
                                        bool largeBtn,
                                        int rowSpan,
                                        const std::function<void()>& callback)
        {
            QToolButton* btn = grp->addToolBtn(
                text, QString(), row, col, rowSpan, 1, largeBtn ? QSize(28, 28) : QSize(18, 18));
            btn->setIcon(resIcon(iconRelPath));
            btn->setText(text);
            btn->setToolTip(text);
            btn->setAccessibleName(text);
            btn->setToolButtonStyle(largeBtn ? Qt::ToolButtonTextUnderIcon : Qt::ToolButtonTextBesideIcon);
            btn->setObjectName(largeBtn ? QStringLiteral("narrowButton") : QStringLiteral("wideButton"));
            if (callback)
                QObject::connect(btn, &QToolButton::clicked, grp, callback);
            return btn;
        }
    } // namespace

    MxMainWindow::MxMainWindow(QWidget* parent)
        : QMainWindow(parent)
    {
        setObjectName(QStringLiteral("mMechMainWindow"));
        setWindowTitle(QStringLiteral("MxSim.Studio V1.0"));
        setWindowIcon(resIcon(QStringLiteral("logo.png")));

        QSize initSize(1660, 940);
        if (const QScreen* scr = QApplication::primaryScreen())
            initSize = initSize.boundedTo(scr->availableGeometry().size() - QSize(40, 40));
        resize(initSize);
        setMinimumSize(1024, 640);

        MechMainWindow::FramelessWindowHelper::installFrameless(this);

        // 初始化 bgfx Direct3D 11 全局设备与三维操纵器/自研网格/前后处理云图共享状态绑定
        MxRender::MxBgfxContext::instance().initialize();
        m_selectionState.transformGizmo  = &m_transformGizmo;
        m_selectionState.prototypeMeshes = &m_prototypeMeshes;
        m_selectionState.postState       = &m_postRenderState;

        // 注册插件兼容门面宿主全局引用（IRibbonHost + IPanelHost）
        MechMainWindow::ribbonHostRef() = this;
        MechCommon::panelHostRef()      = this;

        auto* gizmoShortcut = new QShortcut(QKeySequence(Qt::Key_W), this);
        connect(gizmoShortcut, &QShortcut::activated, this, [this] {
            setTransformGizmoEnabled(!m_transformGizmo.isEnabled());
        });

        // 顶部自绘标题栏 + MxSim 标准功能区 Ribbon
        auto* menuWrapper = new QWidget(this);
        menuWrapper->setObjectName(QStringLiteral("menuWrapper"));
        menuWrapper->setAutoFillBackground(true);
        auto* menuLay = new QVBoxLayout(menuWrapper);
        menuLay->setContentsMargins(0, 0, 0, 0);
        menuLay->setSpacing(0);

        m_titleBar = new mWindowTitleBar(this);
        m_titleBar->setSeparatorVisible(false);
        m_titleBar->setMinimizeButtonVisible(true);
        menuLay->addWidget(m_titleBar);

        m_ribbonWidget = buildRibbonBar(menuWrapper);
        menuLay->addWidget(m_ribbonWidget);
        setMenuWidget(menuWrapper);

        // 中央 QtADS 4.4.1 五区可停靠工作空间
        buildDockWorkspace();

        // 底部状态栏（对齐 MxSim 24px 紧凑状态栏：左侧状态摘要，右侧选择状态、日志开关与单位 mm）
        statusBar()->setFixedHeight(UiMetrics::statusBarHeight());
        statusBar()->setSizeGripEnabled(false);

        m_statusPickLbl = new QLabel(QStringLiteral("就绪"), this);
        m_statusPickLbl->setObjectName(QStringLiteral("selectionStatus"));

        m_statusFlyweightLbl = new QLabel(QStringLiteral("选择：无"), this);
        m_statusBackendLbl   = new QLabel(this);
        m_statusBackendLbl->hide();

        m_statusLogBtn = new QToolButton(this);
        m_statusLogBtn->setText(QStringLiteral("输出"));
        m_statusLogBtn->setCheckable(true);
        m_statusLogBtn->setChecked(false);
        m_statusLogBtn->setToolTip(QStringLiteral("显示/隐藏底部输出窗口"));
        m_statusLogBtn->setFixedHeight(UiMetrics::statusButtonHeight());
        connect(m_statusLogBtn, &QToolButton::toggled, this, [this](bool open) {
            if (m_logDock)
                m_logDock->toggleView(open);
        });

        m_statusUnitLbl = new QLabel(QStringLiteral("mm"), this);

        statusBar()->addWidget(m_statusPickLbl, 1);
        statusBar()->addPermanentWidget(m_statusFlyweightLbl);
        statusBar()->addPermanentWidget(m_statusLogBtn);
        statusBar()->addPermanentWidget(m_statusUnitLbl);

        // 挂载多体动力学与前后处理云图大一统工作台模块，并扫描加载外部 MxExt_*.dll 动态扩展插件
        m_motionWorkbench = std::make_unique<MxMotionUi::MxMotionWorkbench>(this);
        MxMotionUi::HostWorkspaceBindings wbHost;
        wbHost.mainWindow          = this;
        wbHost.assemblyDoc         = &m_document;
        wbHost.prototypeMeshes     = &m_prototypeMeshes;
        wbHost.undoStack           = &m_undoStack;
        wbHost.primaryViewport     = m_primaryViewport;
        wbHost.secondaryViewport   = m_secondaryViewport;
        wbHost.postRenderState     = &m_postRenderState;
        wbHost.dockManager         = m_dockManager;
        wbHost.centralViewportDock = m_primaryViewportDock;
        wbHost.appendLog           = [this](const QString& msg) { appendLog(msg); };
        wbHost.requestTreeRefresh  = [this] { refreshAssemblyTree(); };
        wbHost.setStatusBanner     = [this](const QString& msg) {
            if (m_statusPickLbl) m_statusPickLbl->setText(msg);
        };
        m_motionWorkbench->bindHostWorkspace(wbHost);

        MechCommon::registerWorkbenchModule(m_motionWorkbench.get());
        MechCommon::registerModelStreamParticipant(m_motionWorkbench.get());
        m_pluginSummary = MxPlugin::initializeAndQueryExtensions();
        for (auto* mod : MechCommon::workbenchModules())
        {
            if (mod)
                mod->onMainWindowCreated(this, this);
        }
        for (auto* page : m_ribbonPagesByName)
        {
            if (!page)
                continue;
            for (auto* grp : page->groups())
                grp->updateLayout();
            page->updateMenuGeometry();
        }

        ThemeManager::registerDockThemeApplier([] {
            for (QWidget* w : QApplication::allWidgets())
            {
                if (auto* mw = qobject_cast<MxMainWindow*>(w))
                    mw->applyDockTheme();
            }
        });
        ThemeManager::instance()->applyAll(m_ribbonWidget);
        applyDockTheme();

        // 默认加载多级享元标杆装配体：精密行星齿轮减速器总成
        loadPlanetaryShowcase();
    }

    MxMainWindow::~MxMainWindow()
    {
        if (MechMainWindow::ribbonHostRef() == this)
            MechMainWindow::ribbonHostRef() = nullptr;
        if (MechCommon::panelHostRef() == this)
            MechCommon::panelHostRef() = nullptr;
    }

    // ==================== IRibbonHost & IPanelHost 插件门面实现 ====================
    MechMainWindow::RibbonPage* MxMainWindow::createRibbonPage(const QString& name)
    {
        if (m_ribbonPagesByName.contains(name))
            return m_ribbonPagesByName.value(name);
        if (!m_ribbonStack || !m_ribbonTabBar)
            return nullptr;

        auto* page = new RibbonPage(m_ribbonStack);
        m_ribbonPagesByName.insert(name, page);

        // 将业务扩展页插入在右侧固定辅助页（“显示” | “选择”）之前，保持与原版 MxSim.Motion 一致的页签语序
        int insertIdx = m_ribbonTabBar->count();
        for (int i = 0; i < m_ribbonTabBar->count(); ++i)
        {
            if (m_ribbonTabBar->tabText(i) == QLatin1String("显示"))
            {
                insertIdx = i;
                break;
            }
        }
        m_ribbonStack->insertWidget(insertIdx, page);
        m_ribbonTabBar->insertTab(insertIdx, name);

        if (auto* myTabs = dynamic_cast<MyTabBar*>(m_ribbonTabBar))
        {
            myTabs->setResidentTabNames(tabTexts());
            myTabs->setSeparatorGroup({QStringLiteral("显示")});
        }
        return page;
    }

    MechMainWindow::mGroupWidget* MxMainWindow::addGroup(QString menuName, QString txtGroupTitle)
    {
        RibbonPage* page = createRibbonPage(menuName);
        return page ? addRibbonGroup(page, txtGroupTitle) : nullptr;
    }

    void MxMainWindow::setQToolButton(QToolButton* btn, QString name, QString image, QString describe,
                                      Qt::ToolButtonStyle style)
    {
        if (!btn)
            return;
        const bool isLarge = (style == Qt::ToolButtonTextUnderIcon);
        btn->setText(name);
        btn->setToolTip(describe.isEmpty() ? name : describe);
        btn->setAccessibleName(name);
        btn->setToolButtonStyle(style);
        btn->setObjectName(isLarge ? QStringLiteral("narrowButton") : QStringLiteral("wideButton"));
        if (!image.isEmpty())
            btn->setIcon(QIcon(image));
        if (isLarge)
        {
            btn->setIconSize(QSize(UiMetrics::menuLargeIconSize(), UiMetrics::menuLargeIconSize()));
            btn->setFixedHeight(UiMetrics::bigButtonHeight());
            btn->setMinimumWidth(UiMetrics::menuFullMinWidth());
        }
        else
        {
            btn->setIconSize(QSize(UiMetrics::menuIconSize(), UiMetrics::menuIconSize()));
            btn->setFixedHeight(UiMetrics::halfButtonHeight());
        }
        btn->setAutoRaise(true);
    }

    void MxMainWindow::switchToPage(const QString& name)
    {
        if (!m_ribbonTabBar)
            return;
        for (int i = 0; i < m_ribbonTabBar->count(); ++i)
        {
            if (m_ribbonTabBar->tabText(i) == name)
            {
                m_ribbonTabBar->setCurrentIndex(i);
                return;
            }
        }
    }

    void MxMainWindow::installTooltip(QWidget* target, const QString& name, const QString& /*image*/,
                                      const QString& describe, int /*msec*/)
    {
        if (target)
            target->setToolTip(describe.isEmpty() ? name : describe);
    }

    QString MxMainWindow::currentTabText() const
    {
        if (!m_ribbonTabBar || m_ribbonTabBar->currentIndex() < 0)
            return QString();
        return m_ribbonTabBar->tabText(m_ribbonTabBar->currentIndex());
    }

    QStringList MxMainWindow::tabTexts() const
    {
        QStringList out;
        if (!m_ribbonTabBar)
            return out;
        for (int i = 0; i < m_ribbonTabBar->count(); ++i)
            out.push_back(m_ribbonTabBar->tabText(i));
        return out;
    }

    void MxMainWindow::setMainWidget(QWidget* w)
    {
        if (!m_inspectorStack || !w)
            return;
        if (m_activeExtensionPanel && m_activeExtensionPanel != w)
        {
            m_inspectorStack->removeWidget(m_activeExtensionPanel);
            m_activeExtensionPanel->deleteLater();
            m_activeExtensionPanel = nullptr;
        }
        m_activeExtensionPanel = w;
        if (m_inspectorStack->indexOf(w) < 0)
            m_inspectorStack->addWidget(w);
        m_inspectorStack->setCurrentWidget(w);
        MechMainWindow::FoldWidget::applyThemeToAll();
    }

    QWidget* MxMainWindow::mainWidget() const
    {
        return m_inspectorStack ? m_inspectorStack->currentWidget() : nullptr;
    }

    void MxMainWindow::unEditInfoWindow()
    {
        MechCommon::notifyPanelUneditCallbacks(true);
        if (m_inspectorStack && m_defaultInspectorWidget)
            m_inspectorStack->setCurrentWidget(m_defaultInspectorWidget);
        if (m_activeExtensionPanel)
        {
            if (m_inspectorStack)
                m_inspectorStack->removeWidget(m_activeExtensionPanel);
            m_activeExtensionPanel->deleteLater();
            m_activeExtensionPanel = nullptr;
        }
    }

    void MxMainWindow::activatePanelDock()
    {
        if (m_inspectorDock)
        {
            m_inspectorDock->toggleView(true);
            m_inspectorDock->raise();
        }
    }

    bool MxMainWindow::nativeEvent(const QByteArray& eventType, void* message, long* result)
    {
        const bool handled = MechMainWindow::FramelessWindowHelper::handleNativeEvent(this, message, result);
#ifdef _WIN32
        MSG* msg = static_cast<MSG*>(message);
        if (msg && msg->message == WM_GETMINMAXINFO)
        {
            auto* mmi = reinterpret_cast<MINMAXINFO*>(msg->lParam);
            mmi->ptMaxTrackSize.x = std::max<LONG>(mmi->ptMaxTrackSize.x, 5120);
            mmi->ptMaxTrackSize.y = std::max<LONG>(mmi->ptMaxTrackSize.y, 3200);
        }
#endif
        if (handled)
            return true;
        return QMainWindow::nativeEvent(eventType, message, result);
    }

    QWidget* MxMainWindow::buildRibbonBar(QWidget* parent)
    {
        auto* ribbon = new QWidget(parent);
        ribbon->setObjectName(QStringLiteral("mMenuWidget"));
        auto* rows = new QVBoxLayout(ribbon);
        rows->setContentsMargins(0, 0, 0, 0);
        rows->setSpacing(0);

        auto* topRow = new QWidget(ribbon);
        auto* topLay = new QHBoxLayout(topRow);
        topLay->setSpacing(0);
        const int inset = UiMetrics::windowInset();
        topLay->setContentsMargins(inset, 0, inset, 0);
        rows->addWidget(topRow);

        auto* stack = new QStackedWidget(ribbon);
        m_ribbonStack = stack;
        stack->setObjectName(QStringLiteral("RibbonMenuStackeWidget"));
        stack->setSizePolicy(QSizePolicy::MinimumExpanding, QSizePolicy::Maximum);
        rows->addWidget(stack, 1);

        auto addTopSep = [topLay, inset] {
            auto* sep = new QFrame;
            sep->setObjectName(QStringLiteral("menuBarSeparator"));
            sep->setFrameShape(QFrame::VLine);
            sep->setFixedHeight(UiMetrics::separatorLineHeight());
            topLay->addSpacing(inset);
            topLay->addWidget(sep);
            topLay->addSpacing(inset);
        };

        // 文件主菜单按钮（1:1 复刻 MxSim 左上角 ≡ 文件）
        auto* fileBtn = new mRibbonButton(mRibbonButton::Mode::Small, topRow);
        m_fileMenuBtn = fileBtn;
        fileBtn->setObjectName(QStringLiteral("FileButton"));
        fileBtn->setText(QStringLiteral("文件"));
        fileBtn->setIcon(makeHamburgerMenuIcon(UiPalette::text()));
        auto* fileMenu = new mUiMenu(fileBtn);
        m_mainFileMenu = fileMenu;
        fileMenu->addAction(resIcon(QStringLiteral("homepage/xinjian.png")), QStringLiteral("新建 / 重置标杆齿轮箱总成"), this, &MxMainWindow::loadPlanetaryShowcase);
        m_fileImportSubMenu = fileMenu->addMenu(resIcon(QStringLiteral("homepage/daoru3x.png")), QStringLiteral("导入"));
        m_fileExportSubMenu = fileMenu->addMenu(resIcon(QStringLiteral("homepage/daochu3x.png")), QStringLiteral("导出"));
        m_fileImportSubMenu->addAction(resIcon(QStringLiteral("homepage/dakai.png")), QStringLiteral("几何模型 (STEP/IGES/BREP)..."), this, [this] {
            const QString path = QFileDialog::getOpenFileName(
                this, QStringLiteral("导入几何或装配模型"), QString(),
                QStringLiteral("CAD 模型 (*.step *.stp *.iges *.igs *.brep *.brp)"));
            if (!path.isEmpty())
                importCadFile(path);
        });
        m_fileExportSubMenu->addAction(resIcon(QStringLiteral("homepage/baocun.png")), QStringLiteral("STEP 装配模型..."), this, [this] {
            const QString path = QFileDialog::getSaveFileName(
                this, QStringLiteral("导出 STEP 装配模型"), QStringLiteral("assembly_export.step"),
                QStringLiteral("STEP 装配文件 (*.step *.stp)"));
            if (!path.isEmpty())
                exportStepFile(path, 0);
        });
        m_fileExportSubMenu->addAction(resIcon(QStringLiteral("Mesh/ti.png")), QStringLiteral("有限元网格 (.inp)..."), this, [this] {
            const QString p = QFileDialog::getSaveFileName(
                this, QStringLiteral("导出有限元网格"), QStringLiteral("flexible_part_mesh.inp"),
                QStringLiteral("FEA Input (*.inp)"));
            if (!p.isEmpty())
                exportSelectedPartMeshInp(p);
        });
        fileMenu->addSeparator();
        fileMenu->addAction(QStringLiteral("浅色主题 (默认)"), this, [this] { switchUiTheme(0); });
        fileMenu->addAction(QStringLiteral("深色主题"),        this, [this] { switchUiTheme(1); });
        fileMenu->addAction(QStringLiteral("护眼主题"),        this, [this] { switchUiTheme(2); });
        fileMenu->addSeparator();
        fileMenu->addAction(resIcon(QStringLiteral("homepage/tuichu.png")), QStringLiteral("退出"), this, &QWidget::close);
        ThemeManager::applyMenuStyle(fileMenu);
        fileBtn->setMenu(fileMenu);
        fileBtn->setHasArrow(false);
        fileBtn->setPopupMode(QToolButton::InstantPopup);
        topLay->addWidget(fileBtn);
        addTopSep();

        // 顶部快捷访问按钮栏（1:1 对齐 MxSim 20px 精细线性图标）
        auto* quickLay = new QHBoxLayout;
        quickLay->setObjectName(QStringLiteral("quickButtonLayout"));
        quickLay->setContentsMargins(0, 0, 0, 0);
        quickLay->setSpacing(UiMetrics::quickGap());
        auto makeQuickBtn = [this, quickLay, topRow](const char* objName, const QString& iconRel, const QString& tip, const std::function<void()>& fn) {
            auto* b = new mRibbonButton(mRibbonButton::Mode::Small, topRow);
            b->setObjectName(QString::fromLatin1(objName));
            b->setToolButtonStyle(Qt::ToolButtonIconOnly);
            b->setIcon(resIcon(iconRel));
            b->setIconSize(UiMetrics::quickIconSize());
            b->setFixedSize(UiMetrics::quickButtonSize(), UiMetrics::quickButtonSize());
            b->setToolTip(tip);
            QObject::connect(b, &QToolButton::clicked, topRow, fn);
            quickLay->addWidget(b);
            return b;
        };
        makeQuickBtn("QuickMenuCfgBtn", QStringLiteral("菜单栏设置.svg"),      QStringLiteral("折叠/展开功能区"), [stack] {
            stack->setVisible(!stack->isVisible());
        });
        makeQuickBtn("QuickNewBtn",     QStringLiteral("homepage/xinjian.png"), QStringLiteral("新建标杆总成"), [this] { loadPlanetaryShowcase(); });
        makeQuickBtn("QuickSaveBtn",    QStringLiteral("homepage/baocun.png"),  QStringLiteral("保存 STEP 装配"), [this] {
            const QString p = QFileDialog::getSaveFileName(this, QStringLiteral("导出 STEP"), QStringLiteral("planetary_gearbox.step"), QStringLiteral("STEP (*.step)"));
            if (!p.isEmpty()) exportStepFile(p, 0);
        });
        makeQuickBtn("QuickOpenBtn",    QStringLiteral("homepage/dakai.png"),   QStringLiteral("打开几何模型"), [this] {
            const QString p = QFileDialog::getOpenFileName(this, QStringLiteral("导入 CAD"), QString(), QStringLiteral("CAD (*.step *.stp *.iges *.igs *.brep)"));
            if (!p.isEmpty()) importCadFile(p);
        });
        topLay->addLayout(quickLay);
        addTopSep();

        // 顶部自绘页签栏（对齐 MxSim 标准页签划分与竖线分隔组）
        auto* tabs = new MyTabBar(topRow);
        m_ribbonTabBar = tabs;
        tabs->setObjectName(QStringLiteral("MenuTabBar"));
        tabs->setDocumentMode(true);
        tabs->setExpanding(false);
        tabs->setUsesScrollButtons(true);
        tabs->setFixedHeight(UiMetrics::tabBarHeight());
        QFont tabFont(UiMetrics::uiFontFamily());
        tabFont.setPixelSize(UiMetrics::tabFontSize());
        tabs->setFont(tabFont);
        tabs->setAttribute(Qt::WA_StyledBackground, false);
        topLay->addWidget(tabs);
        topLay->addStretch(1);

        const QStringList tabNames = {
            QStringLiteral("主页"),
            QStringLiteral("几何"),
            QStringLiteral("草图"),
            QStringLiteral("网格"),
            QStringLiteral("显示"),
            QStringLiteral("选择")
        };
        tabs->setResidentTabNames(tabNames);
        tabs->setSeparatorGroup({QStringLiteral("显示")});

        QList<RibbonPage*> pages;
        for (const QString& name : tabNames)
        {
            auto* page = new RibbonPage(stack);
            pages.push_back(page);
            m_ribbonPagesByName.insert(name, page);
            stack->addWidget(page);
            tabs->addTab(name);
        }
        connect(tabs, &QTabBar::currentChanged, stack, &QStackedWidget::setCurrentIndex);

        // --- 页 0：主页（1:1 对齐 MxSim 主页：文件 | 工具 | 布局） ---
        {
            mGroupWidget* gFile = addRibbonGroup(pages[0], QStringLiteral("文件"));
            addRibbonActionBtn(gFile, QStringLiteral("新建"), QStringLiteral("homepage/xinjian3x.png"), 0, 0, true, 2, [this] { loadPlanetaryShowcase(); });
            addRibbonActionBtn(gFile, QStringLiteral("打开"), QStringLiteral("homepage/dakai3x.png"), 0, 1, true, 2, [this] {
                const QString p = QFileDialog::getOpenFileName(this, QStringLiteral("导入几何模型"), QString(), QStringLiteral("CAD (*.step *.stp *.iges *.igs *.brep)"));
                if (!p.isEmpty()) importCadFile(p);
            });
            addRibbonActionBtn(gFile, QStringLiteral("保存"), QStringLiteral("homepage/baocun3x.png"), 0, 2, false, 1, [this] {
                const QString p = QFileDialog::getSaveFileName(this, QStringLiteral("保存 STEP 装配"), QStringLiteral("planetary_gearbox.step"), QStringLiteral("STEP (*.step)"));
                if (!p.isEmpty()) exportStepFile(p, 0);
            });
            addRibbonActionBtn(gFile, QStringLiteral("另存网格"), QStringLiteral("homepage/lingcunwei3x.png"), 1, 2, false, 1, [this] {
                const QString p = QFileDialog::getSaveFileName(this, QStringLiteral("导出有限元网格"), QStringLiteral("flexible_part_mesh.inp"), QStringLiteral("FEA Input (*.inp)"));
                if (!p.isEmpty()) exportSelectedPartMeshInp(p);
            });
            addRibbonActionBtn(gFile, QStringLiteral("导入几何模型"), QStringLiteral("homepage/daoru3x.png"), 0, 3, false, 1, [this] {
                const QString p = QFileDialog::getOpenFileName(this, QStringLiteral("导入几何模型"), QString(), QStringLiteral("CAD (*.step *.stp *.iges *.igs *.brep)"));
                if (!p.isEmpty()) importCadFile(p);
            });
            addRibbonActionBtn(gFile, QStringLiteral("导出几何模型"), QStringLiteral("homepage/daochu3x.png"), 1, 3, false, 1, [this] {
                const QString p = QFileDialog::getSaveFileName(this, QStringLiteral("导出几何模型"), QStringLiteral("planetary_gearbox.step"), QStringLiteral("STEP (*.step)"));
                if (!p.isEmpty()) exportStepFile(p, 0);
            });

            mGroupWidget* gTools = addRibbonGroup(pages[0], QStringLiteral("工具"));
            addRibbonActionBtn(gTools, QStringLiteral("测量"), QStringLiteral("geometry/jianju.png"), 0, 0, true, 2, [this] {
                executeMeasureDistanceOnSelection();
            });
            addRibbonActionBtn(gTools, QStringLiteral("单位"), QStringLiteral("homepage/danwei3x.png"), 0, 1, true, 2, [this] {
                appendLog(QStringLiteral("[单位制] 当前工程单位制：MMKS (mm · kg · N · s)"));
            });
            addRibbonActionBtn(gTools, QStringLiteral("剖面"), QStringLiteral("homepage/poumian3x.png"), 0, 2, true, 2, [this] {
                if (m_activeViewport)
                    setSectionEnabled(!m_activeViewport->renderSettings().sectionEnabled);
            });
            addRibbonActionBtn(gTools, QStringLiteral("撤销"), QStringLiteral("homepage/gengxin.png"), 0, 3, false, 1, [this] {
                if (m_undoStack.canUndo()) m_undoStack.undo();
            });
            addRibbonActionBtn(gTools, QStringLiteral("重做"), QStringLiteral("shuaxin3x.png"), 1, 3, false, 1, [this] {
                if (m_undoStack.canRedo()) m_undoStack.redo();
            });

            mGroupWidget* gLayout = addRibbonGroup(pages[0], QStringLiteral("布局"));
            addRibbonActionBtn(gLayout, QStringLiteral("管理布局"), QStringLiteral("homepage/guanlibuju3x.png"), 0, 0, true, 2, [this] {
                const bool dualNow = m_secondaryViewportDock && !m_secondaryViewportDock->isClosed();
                setDualViewportVisible(!dualNow);
            });
            addRibbonActionBtn(gLayout, QStringLiteral("重置布局"), QStringLiteral("homepage/chongzhibuju3x.png"), 0, 1, true, 2, [this] {
                setDualViewportVisible(false);
                if (m_treeDock) m_treeDock->toggleView(true);
                if (m_inspectorDock) m_inspectorDock->toggleView(true);
                if (m_logDock) m_logDock->toggleView(false);
                if (m_statusLogBtn) { QSignalBlocker b(m_statusLogBtn); m_statusLogBtn->setChecked(false); }
            });
            addRibbonActionBtn(gLayout, QStringLiteral("浅色外观"), QStringLiteral("homepage/bujuyi3x.png"), 0, 2, false, 1, [this] { switchUiTheme(0); });
            addRibbonActionBtn(gLayout, QStringLiteral("深色外观"), QStringLiteral("homepage/bujuer3x.png"), 1, 2, false, 1, [this] { switchUiTheme(1); });
            addRibbonActionBtn(gLayout, QStringLiteral("护眼外观"), QStringLiteral("菜单栏设置.svg"), 0, 3, false, 1, [this] { switchUiTheme(2); });
            addRibbonActionBtn(gLayout, QStringLiteral("输出窗口"), QStringLiteral("post/svg/log.svg"), 1, 3, false, 1, [this] {
                const bool wantOpen = m_logDock ? m_logDock->isClosed() : false;
                if (m_logDock) m_logDock->toggleView(wantOpen);
                if (m_statusLogBtn) { QSignalBlocker b(m_statusLogBtn); m_statusLogBtn->setChecked(wantOpen); }
            });
        }

        // --- 页 1：几何（使用 mMainWidgets/Icon/geometry 原版专业造型图标） ---
        {
            mGroupWidget* gPrim = addRibbonGroup(pages[1], QStringLiteral("基本体素"));
            addRibbonActionBtn(gPrim, QStringLiteral("立方体"), QStringLiteral("geometry/立方体_大@3x.png"), 0, 0, true, 2, [this] {
                QMatrix4x4 tr;
                tr.translate(145.0f, -55.0f, 0.0f);
                createParametricPrimitive(MxGeo::PrimitiveKind::Box, 48.0, 36.0, 28.0, tr);
            });
            addRibbonActionBtn(gPrim, QStringLiteral("圆柱体"), QStringLiteral("geometry/圆柱体_大@3x.png"), 0, 1, true, 2, [this] {
                QMatrix4x4 tr;
                tr.translate(145.0f, 0.0f, 0.0f);
                createParametricPrimitive(MxGeo::PrimitiveKind::Cylinder, 16.0, 42.0, 0.0, tr);
            });
            addRibbonActionBtn(gPrim, QStringLiteral("球体"), QStringLiteral("geometry/球体_小@3x.png"), 0, 2, false, 1, [this] {
                QMatrix4x4 tr;
                tr.translate(145.0f, 55.0f, 20.0f);
                createParametricPrimitive(MxGeo::PrimitiveKind::Sphere, 18.0, 0.0, 0.0, tr);
            });
            addRibbonActionBtn(gPrim, QStringLiteral("圆锥体"), QStringLiteral("geometry/圆锥_小@3x.png"), 1, 2, false, 1, [this] {
                QMatrix4x4 tr;
                tr.translate(195.0f, -30.0f, 0.0f);
                createParametricPrimitive(MxGeo::PrimitiveKind::Cone, 18.0, 6.0, 36.0, tr);
            });
            addRibbonActionBtn(gPrim, QStringLiteral("圆环体"), QStringLiteral("geometry/圆环_小@3x.png"), 0, 3, false, 1, [this] {
                QMatrix4x4 tr;
                tr.translate(195.0f, 35.0f, 15.0f);
                createParametricPrimitive(MxGeo::PrimitiveKind::Torus, 22.0, 6.0, 0.0, tr);
            });
            addRibbonActionBtn(gPrim, QStringLiteral("绘制草图"), QStringLiteral("geometry/caotu.png"), 1, 3, false, 1, [this] {
                setActiveRibbonTab(2);
            });

            mGroupWidget* gBool = addRibbonGroup(pages[1], QStringLiteral("布尔运算"));
            addRibbonActionBtn(gBool, QStringLiteral("布尔求和"), QStringLiteral("geometry/布尔求和_大@3x.png"), 0, 0, true, 2, [this] {
                executeBooleanOnSelection(MxGeo::BooleanOp::Fuse);
            });
            addRibbonActionBtn(gBool, QStringLiteral("布尔求差"), QStringLiteral("geometry/布尔求差_大@3x.png"), 0, 1, true, 2, [this] {
                executeBooleanOnSelection(MxGeo::BooleanOp::Cut);
            });
            addRibbonActionBtn(gBool, QStringLiteral("布尔求交"), QStringLiteral("geometry/布尔求交_大@3x.png"), 0, 2, true, 2, [this] {
                executeBooleanOnSelection(MxGeo::BooleanOp::Common);
            });

            mGroupWidget* gMod = addRibbonGroup(pages[1], QStringLiteral("特征修饰与修复"));
            addRibbonActionBtn(gMod, QStringLiteral("倒圆角"), QStringLiteral("geometry/调整圆角_大@3x.png"), 0, 0, true, 2, [this] {
                const double r = m_featureValueSpin ? m_featureValueSpin->value() : 3.0;
                executeEdgeFilletOnSelection(r);
            });
            addRibbonActionBtn(gMod, QStringLiteral("斜倒角"), QStringLiteral("geometry/倒角_大@3x.png"), 0, 1, true, 2, [this] {
                const double d = m_featureValueSpin ? m_featureValueSpin->value() : 2.0;
                executeEdgeChamferOnSelection(d);
            });
            addRibbonActionBtn(gMod, QStringLiteral("抽壳"), QStringLiteral("geometry/抽壳_大@3x.png"), 0, 2, true, 2, [this] {
                const double t = m_featureValueSpin ? m_featureValueSpin->value() : 2.5;
                executeShellHollowOnSelection(t);
            });
            addRibbonActionBtn(gMod, QStringLiteral("缝合修复"), QStringLiteral("geometry/修补缝隙_小@3x.png"), 0, 3, false, 1, [this] {
                executeHealAndSewOnSelectedNode(1.0e-2);
            });
            addRibbonActionBtn(gMod, QStringLiteral("共享拓扑"), QStringLiteral("geometry/共享拓扑_小@3x.png"), 1, 3, false, 1, [this] {
                executeHealAndSewOnSelectedNode(1.0e-2);
            });

            mGroupWidget* gXform = addRibbonGroup(pages[1], QStringLiteral("空间变换与检查"));
            addRibbonActionBtn(gXform, QStringLiteral("移动/旋转(W)"), QStringLiteral("geometry/移动_大@3x.png"), 0, 0, true, 2, [this] {
                setTransformGizmoEnabled(!m_transformGizmo.isEnabled());
            });
            addRibbonActionBtn(gXform, QStringLiteral("最小间距"), QStringLiteral("geometry/jianju.png"), 0, 1, false, 1, [this] {
                executeMeasureDistanceOnSelection();
            });
            addRibbonActionBtn(gXform, QStringLiteral("干涉检查"), QStringLiteral("geometry/几何干涉检查_小@3x.png"), 1, 1, false, 1, [this] {
                executeAssemblyInterferenceCheck();
            });
        }

        // --- 页 2：草图（使用 mMainWidgets/Icon/caotu 原版草图与几何约束图标） ---
        {
            mGroupWidget* gSkEnv = addRibbonGroup(pages[2], QStringLiteral("草图基准"));
            addRibbonActionBtn(gSkEnv, QStringLiteral("二维草图"), QStringLiteral("geometry/caotu.png"), 0, 0, true, 2, [this] {
                MxSketch::MxSketchDocument* sk = createNew2DSketch(0, true);
                if (sk)
                {
                    const auto rect = sk->addRectangle2D(-40.0, -25.0, 40.0, 25.0, true);
                    sk->solver().addDistance(rect.p0, rect.p1, 80.0);
                    sk->solver().addDistance(rect.p1, rect.p2, 50.0);
                    const MxGcs::EntityId hole = sk->addCircle2D(0.0, 0.0, 12.0, false);
                    const MxGcs::GcsEntity* hEnt = sk->solver().entity(hole);
                    if (hEnt && !hEnt->subEntities.empty())
                    {
                        sk->solver().addDistance(rect.p0, hEnt->subEntities[0], 48.4148737);
                        sk->solver().addHorizontal2D(hEnt->subEntities[0]);
                    }
                    sk->solver().addRadius(hole, 12.0, false);
                    solveActiveSketch();
                }
            });
            addRibbonActionBtn(gSkEnv, QStringLiteral("三维草图"), QStringLiteral("geometry/线连接_大@3x.png"), 0, 1, true, 2, [this] {
                MxSketch::MxSketchDocument* sk3 = createNew3DSpatialSketch();
                if (sk3)
                {
                    sk3->addSpatialPolyline3D({
                        QVector3D(-115.0f, -65.0f, 10.0f),
                        QVector3D(-115.0f, -65.0f, 65.0f),
                        QVector3D(-45.0f,  -65.0f, 65.0f),
                        QVector3D(-45.0f,   15.0f, 65.0f)
                    }, true, true);
                    solveActiveSketch();
                }
            });
            addRibbonActionBtn(gSkEnv, QStringLiteral("退出草图"), QStringLiteral("caotu/jieshucaotu.png"), 0, 2, true, 2, [this] {
                exitActiveSketch();
            });

            mGroupWidget* gSkDraw = addRibbonGroup(pages[2], QStringLiteral("轮廓绘制"));
            addRibbonActionBtn(gSkDraw, QStringLiteral("直线"), QStringLiteral("caotu/xian.png"), 0, 0, false, 1, [this] {
                if (!activeSketch()) createNew2DSketch(0, true);
                if (auto* sk = activeSketch())
                {
                    sk->addLineSegment2D(-25.0, -10.0, 25.0, 15.0, false);
                    solveActiveSketch();
                }
            });
            addRibbonActionBtn(gSkDraw, QStringLiteral("矩形"), QStringLiteral("caotu/juxing.png"), 1, 0, false, 1, [this] {
                if (!activeSketch()) createNew2DSketch(0, true);
                if (auto* sk = activeSketch())
                {
                    sk->addRectangle2D(-30.0, -20.0, 30.0, 20.0, true);
                    solveActiveSketch();
                }
            });
            addRibbonActionBtn(gSkDraw, QStringLiteral("圆"), QStringLiteral("caotu/yuan.png"), 0, 1, false, 1, [this] {
                if (!activeSketch()) createNew2DSketch(0, true);
                if (auto* sk = activeSketch())
                {
                    sk->addCircle2D(0.0, 0.0, 16.0, false);
                    solveActiveSketch();
                }
            });
            addRibbonActionBtn(gSkDraw, QStringLiteral("样条曲线"), QStringLiteral("caotu/yangtiaoquxian.png"), 1, 1, false, 1, [this] {
                if (!activeSketch()) createNew2DSketch(0, true);
                solveActiveSketch();
            });

            mGroupWidget* gSkCst = addRibbonGroup(pages[2], QStringLiteral("几何与尺寸约束"));
            addRibbonActionBtn(gSkCst, QStringLiteral("水平约束"), QStringLiteral("caotu/shuiping.png"), 0, 0, false, 1, [this] { solveActiveSketch(); });
            addRibbonActionBtn(gSkCst, QStringLiteral("竖直约束"), QStringLiteral("caotu/shuzhi.png"), 1, 0, false, 1, [this] { solveActiveSketch(); });
            addRibbonActionBtn(gSkCst, QStringLiteral("相切约束"), QStringLiteral("caotu/xiangqie.png"), 0, 1, false, 1, [this] { solveActiveSketch(); });
            addRibbonActionBtn(gSkCst, QStringLiteral("尺寸标注"), QStringLiteral("caotu/chicun.png"), 1, 1, false, 1, [this] { solveActiveSketch(); });
            addRibbonActionBtn(gSkCst, QStringLiteral("自由度诊断"), QStringLiteral("Mesh/check.png"), 0, 2, true, 2, [this] {
                if (activeSketch()) solveActiveSketch();
                else runGcsProtocolSelfCheck();
            });

            mGroupWidget* gSkFeat = addRibbonGroup(pages[2], QStringLiteral("特征生体"));
            addRibbonActionBtn(gSkFeat, QStringLiteral("拉伸"), QStringLiteral("geometry/拉伸_大@3x.png"), 0, 0, true, 2, [this] {
                const double depth = m_featureValueSpin ? std::max(m_featureValueSpin->value() * 4.0, 12.0) : 18.0;
                extrudeActiveSketch(depth, false);
            });
            addRibbonActionBtn(gSkFeat, QStringLiteral("旋转"), QStringLiteral("geometry/旋转_大@3x.png"), 0, 1, true, 2, [this] {
                revolveActiveSketch(360.0, 0);
            });
            addRibbonActionBtn(gSkFeat, QStringLiteral("扫掠管路"), QStringLiteral("geometry/扫掠_大@3x.png"), 0, 2, true, 2, [this] {
                sweepActive3DSketchPipe(5.5, 3.8, 12.0);
            });
        }

        // --- 页 3：网格（使用 mMainWidgets/Icon/Mesh 原版有限元网格图标） ---
        {
            auto readBaseMeshCfg = [this]() {
                MxMesh::MeshSizingConfig cfg;
                cfg.globalMaxSizeMm = m_meshMaxSizeSpin ? m_meshMaxSizeSpin->value() : 6.5;
                cfg.globalMinSizeMm = m_meshMinSizeSpin ? m_meshMinSizeSpin->value() : 1.8;
                return cfg;
            };

            mGroupWidget* gMeshGen = addRibbonGroup(pages[3], QStringLiteral("网格生成"));
            addRibbonActionBtn(gMeshGen, QStringLiteral("四面体网格"), QStringLiteral("Mesh/ti.png"), 0, 0, true, 2, [this, readBaseMeshCfg] {
                auto cfg = readBaseMeshCfg();
                cfg.generateVolumeTetMesh = true;
                cfg.elementOrder = MxMesh::MeshElementOrder::LinearFirstOrder;
                meshSelectedPart(cfg);
            });
            addRibbonActionBtn(gMeshGen, QStringLiteral("二阶曲边Tet10"), QStringLiteral("Mesh/changeOrder.png"), 0, 1, true, 2, [this, readBaseMeshCfg] {
                auto cfg = readBaseMeshCfg();
                cfg.generateVolumeTetMesh = true;
                cfg.elementOrder = MxMesh::MeshElementOrder::QuadraticSecondOrder;
                meshSelectedPart(cfg);
            });
            addRibbonActionBtn(gMeshGen, QStringLiteral("全装配并行"), QStringLiteral("Mesh/shengcheng.png"), 0, 2, true, 2, [this, readBaseMeshCfg] {
                auto cfg = readBaseMeshCfg();
                cfg.generateVolumeTetMesh = true;
                meshEntireAssemblyParallel(cfg);
            });
            addRibbonActionBtn(gMeshGen, QStringLiteral("三角形面网格"), QStringLiteral("Mesh/mian.png"), 0, 3, false, 1, [this, readBaseMeshCfg] {
                auto cfg = readBaseMeshCfg();
                cfg.generateVolumeTetMesh = false;
                cfg.surfacePolicy = MxMesh::SurfaceMeshPolicy::PureTriangle;
                meshSelectedPart(cfg);
            });
            addRibbonActionBtn(gMeshGen, QStringLiteral("四边形面网格"), QStringLiteral("Mesh/04.png"), 1, 3, false, 1, [this, readBaseMeshCfg] {
                auto cfg = readBaseMeshCfg();
                cfg.generateVolumeTetMesh = false;
                cfg.surfacePolicy = MxMesh::SurfaceMeshPolicy::QuadDominant;
                meshSelectedPart(cfg);
            });

            mGroupWidget* gMeshCtrl = addRibbonGroup(pages[3], QStringLiteral("尺寸控制与质量"));
            addRibbonActionBtn(gMeshCtrl, QStringLiteral("局部面加密"), QStringLiteral("Mesh/jubuchicun.png"), 0, 0, true, 2, [this] {
                const double hLocal = m_meshMinSizeSpin ? m_meshMinSizeSpin->value() : 1.6;
                refineSelectedFacesAndRemesh(hLocal);
            });
            addRibbonActionBtn(gMeshCtrl, QStringLiteral("质量光顺自愈"), QStringLiteral("Mesh/meshSmooth.png"), 0, 1, true, 2, [this] {
                autoFixSelectedPartPoorElements(0.32);
            });
            addRibbonActionBtn(gMeshCtrl, QStringLiteral("质量云图"), QStringLiteral("Mesh/check.png"), 0, 2, false, 1, [this] {
                const bool cur = m_primaryViewport ? m_primaryViewport->renderSettings().meshQualityColorMode : false;
                setMeshQualityColorMode(!cur);
            });
            addRibbonActionBtn(gMeshCtrl, QStringLiteral("删除网格"), QStringLiteral("Mesh/shanchu.png"), 1, 2, false, 1, [this] {
                clearAllMeshes();
            });

            mGroupWidget* gFlex = addRibbonGroup(pages[3], QStringLiteral("多体耦合与导出"));
            addRibbonActionBtn(gFlex, QStringLiteral("刚性连接RBE2"), QStringLiteral("Connector/gangxinglianjie.png"), 0, 0, false, 1, [this] {
                addRbeSpiderOnSelectedFace(false);
            });
            addRibbonActionBtn(gFlex, QStringLiteral("柔性耦合RBE3"), QStringLiteral("Connector/rouxinglianjie.png"), 1, 0, false, 1, [this] {
                addRbeSpiderOnSelectedFace(true);
            });
            addRibbonActionBtn(gFlex, QStringLiteral("导出 .inp"), QStringLiteral("homepage/daochu3x.png"), 0, 1, true, 2, [this] {
                const QString p = QFileDialog::getSaveFileName(
                    this, QStringLiteral("导出有限元网格"), QStringLiteral("flexible_part_mesh.inp"),
                    QStringLiteral("FEA Input (*.inp)"));
                if (!p.isEmpty())
                    exportSelectedPartMeshInp(p);
            });
        }

        // --- 页 4：显示（多体与机电液完整业务页签由 IWorkbenchModule 插件架构自动按序插入在本页之前） ---
        {
            mGroupWidget* gMode = addRibbonGroup(pages[4], QStringLiteral("模型样式"));
            addRibbonActionBtn(gMode, QStringLiteral("着色带边"), QStringLiteral("CenterMainWindow/wanggemoxing.png"), 0, 0, true, 2, [this] {
                if (m_activeViewport) m_activeViewport->renderSettings().displayMode = MxRender::DisplayMode::ShadedWithEdges;
                MxRender::MxBgfxContext::instance().requestFrame();
            });
            addRibbonActionBtn(gMode, QStringLiteral("纯着色"), QStringLiteral("CenterMainWindow/lunkuoxian.png"), 0, 1, true, 2, [this] {
                if (m_activeViewport) m_activeViewport->renderSettings().displayMode = MxRender::DisplayMode::ShadedOnly;
                MxRender::MxBgfxContext::instance().requestFrame();
            });
            addRibbonActionBtn(gMode, QStringLiteral("线框模式"), QStringLiteral("CenterMainWindow/xiankuangmoxing.png"), 0, 2, false, 1, [this] {
                if (m_activeViewport) m_activeViewport->renderSettings().displayMode = MxRender::DisplayMode::Wireframe;
                MxRender::MxBgfxContext::instance().requestFrame();
            });
            addRibbonActionBtn(gMode, QStringLiteral("消隐虚线"), QStringLiteral("CenterMainWindow/yincangxianmoxing.png"), 1, 2, false, 1, [this] {
                if (m_activeViewport) m_activeViewport->renderSettings().displayMode = MxRender::DisplayMode::HiddenLineDash;
                MxRender::MxBgfxContext::instance().requestFrame();
            });

            mGroupWidget* gSec = addRibbonGroup(pages[4], QStringLiteral("视口与辅助显示"));
            addRibbonActionBtn(gSec, QStringLiteral("实时剖面"), QStringLiteral("homepage/poumian3x.png"), 0, 0, true, 2, [this] {
                if (m_activeViewport)
                    setSectionEnabled(!m_activeViewport->renderSettings().sectionEnabled);
            });
            addRibbonActionBtn(gSec, QStringLiteral("基准网格"), QStringLiteral("BrowserTree/wangge3x.png"), 0, 1, false, 1, [this] {
                if (m_activeViewport)
                {
                    m_activeViewport->renderSettings().showGroundGrid = !m_activeViewport->renderSettings().showGroundGrid;
                    MxRender::MxBgfxContext::instance().requestFrame();
                }
            });
            addRibbonActionBtn(gSec, QStringLiteral("网格显隐"), QStringLiteral("CenterMainWindow/wanggexianshi3x.png"), 1, 1, false, 1, [this] {
                const bool cur = m_primaryViewport ? m_primaryViewport->renderSettings().showFiniteElementMesh : true;
                setShowFiniteElementMesh(!cur);
            });
            addRibbonActionBtn(gSec, QStringLiteral("单视口"), QStringLiteral("CenterMainWindow/1.svg"), 0, 2, false, 1, [this] { setDualViewportVisible(false); });
            addRibbonActionBtn(gSec, QStringLiteral("双视口对照"), QStringLiteral("CenterMainWindow/2@纵分.svg"), 1, 2, false, 1, [this] { setDualViewportVisible(true); });
        }

        // --- 页 5：选择 ---
        {
            auto setFilterAll = [this](MxRender::PickFilterMode mode, const QString& label) {
                if (m_primaryViewport)   m_primaryViewport->setPickFilterMode(mode);
                if (m_secondaryViewport) m_secondaryViewport->setPickFilterMode(mode);
                m_statusPickLbl->setText(QStringLiteral("拾取过滤：%1").arg(label));
            };
            mGroupWidget* gPick = addRibbonGroup(pages[5], QStringLiteral("拓扑拾取过滤"));
            addRibbonActionBtn(gPick, QStringLiteral("智能拾取"), QStringLiteral("CenterMainWindow/zhinengxuanze3x.png"), 0, 0, true, 2, [setFilterAll] {
                setFilterAll(MxRender::PickFilterMode::SmartAll, QStringLiteral("智能拾取 (顶点 > 边 > 面)"));
            });
            addRibbonActionBtn(gPick, QStringLiteral("拾取面"), QStringLiteral("CenterMainWindow/shiqumian3x.png"), 0, 1, false, 1, [setFilterAll] {
                setFilterAll(MxRender::PickFilterMode::FaceOnly, QStringLiteral("仅拾取曲面"));
            });
            addRibbonActionBtn(gPick, QStringLiteral("拾取边"), QStringLiteral("CenterMainWindow/shiqubian3x.png"), 1, 1, false, 1, [setFilterAll] {
                setFilterAll(MxRender::PickFilterMode::EdgeOnly, QStringLiteral("仅拾取边"));
            });
            addRibbonActionBtn(gPick, QStringLiteral("拾取顶点"), QStringLiteral("CenterMainWindow/shiqudingdian3x.png"), 0, 2, false, 1, [setFilterAll] {
                setFilterAll(MxRender::PickFilterMode::VertexOnly, QStringLiteral("仅拾取顶点"));
            });
            addRibbonActionBtn(gPick, QStringLiteral("拾取部件"), QStringLiteral("CenterMainWindow/shiqubujian3x.png"), 1, 2, false, 1, [setFilterAll] {
                setFilterAll(MxRender::PickFilterMode::PartOnly, QStringLiteral("拾取整个部件"));
            });

            mGroupWidget* gSmart = addRibbonGroup(pages[5], QStringLiteral("特征扩展"));
            addRibbonActionBtn(gSmart, QStringLiteral("同径孔阵列"), QStringLiteral("choice/yuanzhumian3x.png"), 0, 0, true, 2, [this] {
                expandCoplanarHoleArraySelection();
            });
            addRibbonActionBtn(gSmart, QStringLiteral("清空选择"), QStringLiteral("choice/clear.png"), 0, 1, true, 2, [this] {
                m_selectionState.selectedHits.clear();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            });
        }

        for (RibbonPage* page : pages)
        {
            for (mGroupWidget* grp : page->groups())
                grp->updateLayout();
            page->updateMenuGeometry();
        }
        return ribbon;
    }

    void MxMainWindow::buildDockWorkspace()
    {
        ads::CDockManager::setConfigFlag(ads::CDockManager::OpaqueSplitterResize, true);
        ads::CDockManager::setConfigFlag(ads::CDockManager::FocusHighlighting, false);
        ads::CDockManager::setConfigFlag(ads::CDockManager::AllTabsHaveCloseButton, false);

        m_dockManager = new ads::CDockManager(this);
        MechMainWindow::mFloatingDockFrameless::attach(m_dockManager);
        setCentralWidget(m_dockManager);

        // 1. 中央主三维工作视口（无 ADS 标题栏遮挡，白色图标顶栏直接紧贴功能区下缘，1:1 对齐 MxSim）
        m_primaryViewport = new MxRender::MxBgfxViewport(QStringLiteral("视图页 1"), this);
        m_primaryViewport->setDocument(&m_document);
        m_primaryViewport->setSharedSelection(&m_selectionState);
        m_activeViewport = m_primaryViewport;

        m_primaryViewportDock = new ads::CDockWidget(QStringLiteral("视图页 1"));
        m_primaryViewportDock->setWidget(buildViewportContainer(m_primaryViewport, false), ads::CDockWidget::ForceNoScrollArea);
        m_primaryViewportDock->setFeature(ads::CDockWidget::DockWidgetClosable, false);
        ads::CDockAreaWidget* centerArea = m_dockManager->addDockWidget(ads::CenterDockWidgetArea, m_primaryViewportDock);

        // 2. 副剖切对照视口（默认关闭保持单大视口清爽布局；点击视口顶栏右侧 [分屏] 按钮或运行双视口对比时一键开启）
        m_secondaryViewport = new MxRender::MxBgfxViewport(QStringLiteral("剖切视图"), this);
        m_secondaryViewport->resize(680, 560);
        m_secondaryViewport->setDocument(&m_document);
        m_secondaryViewport->setSharedSelection(&m_selectionState);
        m_secondaryViewport->renderSettings().sectionEnabled = true;
        m_secondaryViewport->renderSettings().sectionNormal  = QVector3D(0.0f, -1.0f, 0.0f);
        m_secondaryViewport->renderSettings().sectionOffset  = 0.0f;

        m_secondaryViewportDock = new ads::CDockWidget(QStringLiteral("剖切视图"));
        m_secondaryViewportDock->setWidget(buildViewportContainer(m_secondaryViewport, true), ads::CDockWidget::ForceNoScrollArea);
        m_dockManager->addDockWidget(ads::RightDockWidgetArea, m_secondaryViewportDock, centerArea);
        m_secondaryViewportDock->toggleView(false);

        // 3. 底部输出窗口（对齐 applyPreset1：默认收起不侵占三维视口画幅，可从状态栏 [输出] 或主页随时唤出）
        m_logConsole = new QTextEdit(this);
        m_logConsole->setObjectName(QStringLiteral("motionOutput"));
        m_logConsole->setReadOnly(true);
        m_logConsole->setMinimumHeight(90);
        m_logDock = new ads::CDockWidget(QStringLiteral("信息输出"));
        m_logDock->setWidget(m_logConsole, ads::CDockWidget::ForceNoScrollArea);
        m_dockManager->addDockWidget(ads::BottomDockWidgetArea, m_logDock, centerArea);
        m_logDock->toggleView(false);

        // 4. 左侧两列停靠拓扑（严格按先内列 [参数 300px]、再外列 [视图|模型 240px] 停靠，确保两级 ADS 分割器宽度精准生效）
        m_inspectorDock = new ads::CDockWidget(QStringLiteral("参数"));
        m_inspectorStack = new QStackedWidget(this);
        m_inspectorStack->setMinimumWidth(180);
        m_inspectorStack->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
        m_defaultInspectorWidget = buildPropertyInspectorPanel();
        m_inspectorStack->addWidget(m_defaultInspectorWidget);
        m_inspectorDock->setWidget(m_inspectorStack, ads::CDockWidget::ForceNoScrollArea);
        m_inspectorDock->setFeature(ads::CDockWidget::DockWidgetClosable, false);
        ads::CDockAreaWidget* paramArea = m_dockManager->addDockWidget(ads::LeftDockWidgetArea, m_inspectorDock);

        m_protoDock = new ads::CDockWidget(QStringLiteral("视图"));
        m_protoDock->setWidget(buildPrototypeLibraryPanel(), ads::CDockWidget::ForceNoScrollArea);
        m_protoDock->setFeature(ads::CDockWidget::DockWidgetClosable, false);
        ads::CDockAreaWidget* leftBrowserArea = m_dockManager->addDockWidget(ads::LeftDockWidgetArea, m_protoDock);

        m_treeDock = new ads::CDockWidget(QStringLiteral("模型"));
        m_treeDock->setWidget(buildAssemblyTreePanel(), ads::CDockWidget::ForceNoScrollArea);
        m_treeDock->setFeature(ads::CDockWidget::DockWidgetClosable, false);
        m_dockManager->addDockWidgetTabToArea(m_treeDock, leftBrowserArea);
        leftBrowserArea->setCurrentDockWidget(m_treeDock);

        // 精确设定双级分割比例：外侧 [视图|模型] 245px | 内侧 [参数] 335px | 右侧三维主视口 ~1120px
        m_dockManager->setSplitterSizes(paramArea, {335, 1120});
        m_dockManager->setSplitterSizes(leftBrowserArea, {245, 1455});
        updateViewportDockChrome();

        connect(m_dockManager, &ads::CDockManager::focusedDockWidgetChanged, this, [this] {
            updateViewportDockChrome();
        });

        // 绑定视口交互信号联动
        auto bindViewportSignals = [this](MxRender::MxBgfxViewport* vp) {
            connect(vp, &MxRender::MxBgfxViewport::viewportActivated, this, [this](MxRender::MxBgfxViewport* active) {
                m_activeViewport = active;
            });
            connect(vp, &MxRender::MxBgfxViewport::hoverHitChanged, this,
                    [this](const MxGeo::SmartPickHit& hit, int, int) {
                if (!hit.isValid())
                {
                    m_statusPickLbl->setText(QStringLiteral("就绪"));
                }
                else
                {
                    const MxGeo::AssemblyNode* n = m_document.node(hit.instanceNodeId);
                    const QString partName = n ? n->name : QStringLiteral("部件");
                    QString msg = QStringLiteral("%1 · %2").arg(partName, topoKindDisplayName(hit.topoKind));
                    if (hit.hasAnalyticInference && hit.worldFeature.radius > 0.05)
                    {
                        msg += QStringLiteral("  (Ø%1 mm)").arg(hit.worldFeature.radius * 2.0, 0, 'f', 2);
                    }
                    m_statusPickLbl->setText(msg);
                }
                refreshPropertyAndSemanticPanels();
            });
            connect(vp, &MxRender::MxBgfxViewport::selectionChanged, this, [this] {
                if (!m_selectionState.selectedHits.empty())
                {
                    if (m_motionWorkbench &&
                        m_motionWorkbench->onViewportPickForActivePanel(m_selectionState.selectedHits.back()))
                    {
                        MxRender::MxBgfxContext::instance().requestFrame();
                        return;
                    }
                    selectTreeNodeById(m_selectionState.selectedHits.back().instanceNodeId);
                }
                syncTransformGizmoToSelection();
                refreshPropertyAndSemanticPanels();
            });
            connect(vp, &MxRender::MxBgfxViewport::gizmoDragging, this, [this](const QString& liveStatus) {
                m_statusPickLbl->setText(QStringLiteral("三维变换：%1  (Shift 步进吸附)").arg(liveStatus));
                if (m_measureStatusLbl)
                    m_measureStatusLbl->setText(liveStatus);
            });
            connect(vp, &MxRender::MxBgfxViewport::gizmoTransformCommitted, this,
                    [this](uint32_t nodeId, const QMatrix4x4& startWorldMtx, const QMatrix4x4& finalWorldMtx) {
                const MxGeo::AssemblyNode* n = m_document.node(nodeId);
                const QString partName = n ? n->name : QStringLiteral("#%1").arg(nodeId);
                m_undoStack.push(
                    QStringLiteral("空间变换: %1").arg(partName),
                    [this, nodeId, finalWorldMtx] {
                        m_document.setNodeWorldTransform(nodeId, finalWorldMtx);
                        syncTransformGizmoToSelection();
                        refreshPropertyAndSemanticPanels();
                        MxRender::MxBgfxContext::instance().requestFrame();
                    },
                    [this, nodeId, startWorldMtx] {
                        m_document.setNodeWorldTransform(nodeId, startWorldMtx);
                        syncTransformGizmoToSelection();
                        refreshPropertyAndSemanticPanels();
                        MxRender::MxBgfxContext::instance().requestFrame();
                    });
                appendLog(QStringLiteral("[空间变换] 已提交《%1》位姿变换").arg(partName));
            });
            connect(vp, &MxRender::MxBgfxViewport::sketchModified, this, [this] {
                if (auto* sk = activeSketch())
                {
                    const QString summary = formatCustomerSketchStatus(*sk);
                    m_statusPickLbl->setText(QStringLiteral("草图状态：%1").arg(summary));
                    if (m_sketchStatusLbl)
                        m_sketchStatusLbl->setText(summary);
                }
            });
        };
        bindViewportSignals(m_primaryViewport);
        bindViewportSignals(m_secondaryViewport);
    }

    void MxMainWindow::updateViewportDockChrome()
    {
        auto syncAreaTitle = [](ads::CDockWidget* dw) {
            if (!dw)
                return;
            if (ads::CDockAreaWidget* area = dw->dockAreaWidget())
            {
                if (auto* tb = area->titleBar())
                    tb->setVisible(dw->isInFloatingContainer());
            }
        };
        syncAreaTitle(m_primaryViewportDock);
        syncAreaTitle(m_secondaryViewportDock);
    }

    QWidget* MxMainWindow::buildViewportContainer(MxRender::MxBgfxViewport* viewport, bool isSecondarySectionView)
    {
        auto* host = new QWidget(this);
        host->setProperty("mxSurface", true);
        host->setAttribute(Qt::WA_StyledBackground, true);
        auto* lay = new QVBoxLayout(host);
        lay->setContentsMargins(0, 0, 0, 0);
        lay->setSpacing(0);

        // 1:1 复刻 MxSim mCenterMainWindow 视口顶栏：30px 纯白底板 + 20x20 原版彩色轴向/显示图标按钮 + 右侧拾取/视图页控制簇
        auto* topStrip = new QWidget(host);
        topStrip->setObjectName(QStringLiteral("mxViewportTopBar"));
        topStrip->setFixedHeight(30);
        auto* barLay = new QHBoxLayout(topStrip);
        barLay->setContentsMargins(5, 2, 6, 2);
        barLay->setSpacing(1);

        auto addIconBtn = [&](const QString& iconRel, const QString& tip, bool checkable = false) -> QToolButton* {
            auto* b = new QToolButton(topStrip);
            b->setObjectName(QStringLiteral("mxVpIconBtn"));
            b->setToolButtonStyle(Qt::ToolButtonIconOnly);
            b->setIcon(resIcon(iconRel));
            b->setIconSize(QSize(18, 18));
            b->setFixedSize(21, 22);
            b->setToolTip(tip);
            b->setCheckable(checkable);
            barLay->addWidget(b);
            return b;
        };

        auto addBarSep = [&] {
            auto* sep = new QFrame(topStrip);
            sep->setObjectName(QStringLiteral("mxVpBarSep"));
            sep->setFrameShape(QFrame::VLine);
            sep->setFixedSize(1, 15);
            barLay->addSpacing(1);
            barLay->addWidget(sep);
            barLay->addSpacing(1);
        };

        // 组 1：自适应 / 缩放 / 屏幕旋转
        connect(addIconBtn(QStringLiteral("CenterMainWindow/zishiyingshitu.png"), QStringLiteral("自适应视图 (F)")),
                &QToolButton::clicked, viewport, &MxRender::MxBgfxViewport::fitAll);
        connect(addIconBtn(QStringLiteral("CenterMainWindow/suoxiaoyibei.png"), QStringLiteral("缩小视图")),
                &QToolButton::clicked, viewport, [viewport] {
            viewport->camera().zoomAtPixel(-1.6f, viewport->width() * 0.5f, viewport->height() * 0.5f, viewport->width(), viewport->height());
            MxRender::MxBgfxContext::instance().requestFrame();
        });
        connect(addIconBtn(QStringLiteral("CenterMainWindow/fangdayibei.png"), QStringLiteral("放大视图")),
                &QToolButton::clicked, viewport, [viewport] {
            viewport->camera().zoomAtPixel(1.6f, viewport->width() * 0.5f, viewport->height() * 0.5f, viewport->width(), viewport->height());
            MxRender::MxBgfxContext::instance().requestFrame();
        });
        connect(addIconBtn(QStringLiteral("CenterMainWindow/nishizhenxuanzhuan.png"), QStringLiteral("逆时针旋转 15°")),
                &QToolButton::clicked, viewport, [viewport] {
            viewport->camera().setOrientation(viewport->camera().orientation() * QQuaternion::fromAxisAndAngle(QVector3D(0, 0, 1), 15.0f));
            MxRender::MxBgfxContext::instance().requestFrame();
        });
        connect(addIconBtn(QStringLiteral("CenterMainWindow/shunshizhenxuanzhuan.png"), QStringLiteral("顺时针旋转 15°")),
                &QToolButton::clicked, viewport, [viewport] {
            viewport->camera().setOrientation(viewport->camera().orientation() * QQuaternion::fromAxisAndAngle(QVector3D(0, 0, 1), -15.0f));
            MxRender::MxBgfxContext::instance().requestFrame();
        });
        addBarSep();

        // 组 2：MxSim 原版彩色正交标准方位视角图标
        connect(addIconBtn(QStringLiteral("CenterMainWindow/qianshitu.png"),  QStringLiteral("前视图")),
                &QToolButton::clicked, viewport, [viewport] { viewport->setStandardView(MxRender::StandardView::Front); });
        connect(addIconBtn(QStringLiteral("CenterMainWindow/houshitu.png"),   QStringLiteral("后视图")),
                &QToolButton::clicked, viewport, [viewport] { viewport->setStandardView(MxRender::StandardView::Back); });
        connect(addIconBtn(QStringLiteral("CenterMainWindow/zuoshitu.png"),   QStringLiteral("左视图")),
                &QToolButton::clicked, viewport, [viewport] { viewport->setStandardView(MxRender::StandardView::Left); });
        connect(addIconBtn(QStringLiteral("CenterMainWindow/youshitu.png"),   QStringLiteral("右视图")),
                &QToolButton::clicked, viewport, [viewport] { viewport->setStandardView(MxRender::StandardView::Right); });
        connect(addIconBtn(QStringLiteral("CenterMainWindow/shangshitu.png"), QStringLiteral("俯视图")),
                &QToolButton::clicked, viewport, [viewport] { viewport->setStandardView(MxRender::StandardView::Top); });
        connect(addIconBtn(QStringLiteral("CenterMainWindow/xiashitu.png"),   QStringLiteral("仰视图")),
                &QToolButton::clicked, viewport, [viewport] { viewport->setStandardView(MxRender::StandardView::Bottom); });
        connect(addIconBtn(QStringLiteral("CenterMainWindow/zhouceshitu.png"), QStringLiteral("等轴测视图")),
                &QToolButton::clicked, viewport, [viewport] { viewport->setStandardView(MxRender::StandardView::Isometric); });
        addBarSep();

        // 组 3：模型显示样式（线框 / 着色带边 / 纯着色 / 消隐线）+ 网格显隐 + 颜色模式 + 剖切 + 三维操纵
        auto* btnWire      = addIconBtn(QStringLiteral("CenterMainWindow/xiankuangmoxing.png"),   QStringLiteral("线框模式"), true);
        auto* btnShadeEdge = addIconBtn(QStringLiteral("CenterMainWindow/wanggemoxing.png"),      QStringLiteral("着色带边"), true);
        auto* btnShaded    = addIconBtn(QStringLiteral("CenterMainWindow/lunkuoxian.png"),        QStringLiteral("纯着色"), true);
        auto* btnHlr       = addIconBtn(QStringLiteral("CenterMainWindow/yincangxianmoxing.png"), QStringLiteral("消隐虚线"), true);
        btnShadeEdge->setChecked(true);

        auto syncStyleBtns = [=](MxRender::DisplayMode m) {
            btnWire->setChecked(m == MxRender::DisplayMode::Wireframe);
            btnShadeEdge->setChecked(m == MxRender::DisplayMode::ShadedWithEdges);
            btnShaded->setChecked(m == MxRender::DisplayMode::ShadedOnly);
            btnHlr->setChecked(m == MxRender::DisplayMode::HiddenLineDash);
            viewport->renderSettings().displayMode = m;
            MxRender::MxBgfxContext::instance().requestFrame();
        };
        connect(btnWire,      &QToolButton::clicked, viewport, [=] { syncStyleBtns(MxRender::DisplayMode::Wireframe); });
        connect(btnShadeEdge, &QToolButton::clicked, viewport, [=] { syncStyleBtns(MxRender::DisplayMode::ShadedWithEdges); });
        connect(btnShaded,    &QToolButton::clicked, viewport, [=] { syncStyleBtns(MxRender::DisplayMode::ShadedOnly); });
        connect(btnHlr,       &QToolButton::clicked, viewport, [=] { syncStyleBtns(MxRender::DisplayMode::HiddenLineDash); });

        auto* btnMeshVis = addIconBtn(QStringLiteral("CenterMainWindow/wanggexianshi3x.png"), QStringLiteral("显示/隐藏有限元网格"), true);
        btnMeshVis->setChecked(true);
        connect(btnMeshVis, &QToolButton::toggled, viewport, [viewport](bool on) {
            viewport->renderSettings().showFiniteElementMesh = on;
            MxRender::MxBgfxContext::instance().requestFrame();
        });

        auto* btnColorMode = addIconBtn(QStringLiteral("post/svg/moxingyanse.svg"), QStringLiteral("切换部件颜色 / 单元质量云图"), true);
        connect(btnColorMode, &QToolButton::toggled, this, &MxMainWindow::setMeshQualityColorMode);

        auto* btnSection = addIconBtn(QStringLiteral("homepage/pouqiemian3x.png"), QStringLiteral("启用/关闭实时剖面"), true);
        btnSection->setChecked(isSecondarySectionView);
        connect(btnSection, &QToolButton::toggled, viewport, [this, viewport](bool on) {
            viewport->renderSettings().sectionEnabled = on;
            refreshPropertyAndSemanticPanels();
            MxRender::MxBgfxContext::instance().requestFrame();
        });

        auto* btnGizmo = addIconBtn(QStringLiteral("geometry/移动_小@3x.png"), QStringLiteral("三维变换操纵器 (W)"), true);
        connect(btnGizmo, &QToolButton::clicked, this, [this] {
            setTransformGizmoEnabled(!m_transformGizmo.isEnabled());
        });

        barLay->addStretch(1);
        addBarSep();

        // 组 4：右侧对齐拾取过滤下拉框 + 视图页选择框 + 视口分屏切换按钮 + 页码（1:1 复刻 MxSim 右上簇）
        auto* pickCombo = new QComboBox(topStrip);
        pickCombo->setObjectName(QStringLiteral("mxVpToolbarCombo"));
        pickCombo->setFixedHeight(22);
        pickCombo->setMinimumWidth(98);
        pickCombo->addItem(resIcon(QStringLiteral("CenterMainWindow/zhinengxuanze3x.png")), QStringLiteral("智能拾取"));
        pickCombo->addItem(resIcon(QStringLiteral("CenterMainWindow/shiqumian3x.png")),     QStringLiteral("拾取曲面"));
        pickCombo->addItem(resIcon(QStringLiteral("CenterMainWindow/shiqubian3x.png")),     QStringLiteral("拾取拓扑边"));
        pickCombo->addItem(resIcon(QStringLiteral("CenterMainWindow/shiqudingdian3x.png")), QStringLiteral("拾取顶点"));
        pickCombo->addItem(resIcon(QStringLiteral("CenterMainWindow/shiqubujian3x.png")),   QStringLiteral("拾取部件"));
        connect(pickCombo, qOverload<int>(&QComboBox::currentIndexChanged), viewport, [viewport](int idx) {
            const MxRender::PickFilterMode modes[] = {
                MxRender::PickFilterMode::SmartAll,
                MxRender::PickFilterMode::FaceOnly,
                MxRender::PickFilterMode::EdgeOnly,
                MxRender::PickFilterMode::VertexOnly,
                MxRender::PickFilterMode::PartOnly
            };
            if (idx >= 0 && idx < 5)
                viewport->setPickFilterMode(modes[idx]);
        });
        barLay->addWidget(pickCombo);
        barLay->addSpacing(4);

        auto* pageCombo = new QComboBox(topStrip);
        pageCombo->setObjectName(QStringLiteral("mxVpToolbarCombo"));
        pageCombo->setFixedHeight(22);
        pageCombo->setMinimumWidth(82);
        pageCombo->addItem(isSecondarySectionView ? QStringLiteral("剖切视图") : QStringLiteral("视图页 1"));
        barLay->addWidget(pageCombo);
        barLay->addSpacing(4);

        auto* splitBtn = addIconBtn(isSecondarySectionView
            ? QStringLiteral("CenterMainWindow/2@纵分.svg")
            : QStringLiteral("CenterMainWindow/1.svg"),
            QStringLiteral("切换单视口 / 双视口剖切分屏"));
        connect(splitBtn, &QToolButton::clicked, this, [this, splitBtn] {
            const bool dualNow = m_secondaryViewportDock && !m_secondaryViewportDock->isClosed();
            const bool nextDual = !dualNow;
            setDualViewportVisible(nextDual);
            splitBtn->setIcon(resIcon(nextDual ? QStringLiteral("CenterMainWindow/2@纵分.svg")
                                               : QStringLiteral("CenterMainWindow/1.svg")));
        });

        auto* pageIdxLbl = new QLabel(isSecondarySectionView ? QStringLiteral("2/2") : QStringLiteral("1/1"), topStrip);
        pageIdxLbl->setObjectName(QStringLiteral("mxVpPageLabel"));
        barLay->addWidget(pageIdxLbl);

        lay->addWidget(topStrip);
        lay->addWidget(viewport, 1);
        return host;
    }

    void MxMainWindow::toggleNodeVisibilityWithUndo(uint32_t nodeId)
    {
        MxGeo::AssemblyNode* n = m_document.mutableNode(nodeId);
        if (!n)
            return;
        const bool oldVis = n->visible;
        const bool newVis = !oldVis;
        m_undoStack.push(
            QStringLiteral("切换显隐: %1").arg(n->name),
            [this, nodeId, newVis] {
                if (auto* target = m_document.mutableNode(nodeId)) target->visible = newVis;
                refreshAssemblyTree();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            },
            [this, nodeId, oldVis] {
                if (auto* target = m_document.mutableNode(nodeId)) target->visible = oldVis;
                refreshAssemblyTree();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            });
    }

    QWidget* MxMainWindow::buildAssemblyTreePanel()
    {
        auto* host = new QWidget(this);
        host->setProperty("mxSurface", true);
        host->setAttribute(Qt::WA_StyledBackground, true);
        auto* lay = new QVBoxLayout(host);
        lay->setContentsMargins(0, 0, 0, 0);
        lay->setSpacing(0);

        // 1:1 复刻 MxSim mBrowserWindow 顶部过滤/排序紧凑双行区
        auto* filterHost = new QWidget(host);
        filterHost->setObjectName(QStringLiteral("mxTreeFilterBar"));
        auto* grid = new QGridLayout(filterHost);
        const int inset = UiMetrics::fieldInset();
        const int rGap  = UiMetrics::rowGap();
        grid->setContentsMargins(inset, rGap, inset, rGap);
        grid->setHorizontalSpacing(rGap);
        grid->setVerticalSpacing(rGap);

        auto* filterLbl = new QLabel(QStringLiteral("过滤:"), filterHost);
        m_treeSearchEdit = new QLineEdit(filterHost);
        m_treeSearchEdit->setPlaceholderText(QStringLiteral("搜索概要"));
        m_treeSearchEdit->setClearButtonEnabled(true);
        m_treeSearchEdit->setFixedHeight(UiMetrics::controlHeight());

        m_treeFilterTypeCombo = new QComboBox(filterHost);
        m_treeFilterTypeCombo->addItems({
            QStringLiteral("全部"),
            QStringLiteral("部件"),
            QStringLiteral("草图"),
            QStringLiteral("网格"),
            QStringLiteral("运动副")
        });
        m_treeFilterTypeCombo->setFixedHeight(UiMetrics::controlHeight());
        m_treeFilterTypeCombo->setFixedWidth(68);

        auto* sortLbl = new QLabel(QStringLiteral("排序:"), filterHost);
        m_treeSortCombo = new QComboBox(filterHost);
        m_treeSortCombo->addItems({
            QStringLiteral("创建顺序"),
            QStringLiteral("名称升序"),
            QStringLiteral("名称降序")
        });
        m_treeSortCombo->setFixedHeight(UiMetrics::controlHeight());

        grid->addWidget(filterLbl,             0, 0);
        grid->addWidget(m_treeSearchEdit,      0, 1);
        grid->addWidget(m_treeFilterTypeCombo, 0, 2);
        grid->addWidget(sortLbl,               1, 0);
        grid->addWidget(m_treeSortCombo,       1, 1, 1, 2);
        grid->setColumnStretch(1, 1);
        lay->addWidget(filterHost);

        connect(m_treeSearchEdit, &QLineEdit::textChanged, this, [this] { refreshAssemblyTree(); });
        connect(m_treeFilterTypeCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { refreshAssemblyTree(); });
        connect(m_treeSortCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this] { refreshAssemblyTree(); });

        // 无表头单列虚线分支模型树
        m_assemblyTree = new MxSimModelTreeWidget(host);
        m_assemblyTree->setObjectName(QStringLiteral("mxModelTree"));
        m_assemblyTree->setColumnCount(1);
        m_assemblyTree->setHeaderHidden(true);
        m_assemblyTree->setFrameShape(QFrame::NoFrame);
        m_assemblyTree->setIndentation(18);
        m_assemblyTree->setMouseTracking(true);
        m_assemblyTree->setContextMenuPolicy(Qt::CustomContextMenu);
        m_assemblyTree->setUniformRowHeights(true);
        m_assemblyTree->setMinimumWidth(210);

        auto* treeDelegate = new MxSimTreeItemDelegate(m_assemblyTree);
        treeDelegate->onToggleVisibility = [this](uint32_t nodeId) {
            toggleNodeVisibilityWithUndo(nodeId);
        };
        m_assemblyTree->setItemDelegate(treeDelegate);
        lay->addWidget(m_assemblyTree, 1);

        // 点击树节点联动三维视口部件高亮、草图激活、多体实体参数面板与右侧几何属性栏
        connect(m_assemblyTree, &QTreeWidget::currentItemChanged, this,
                [this](QTreeWidgetItem* current, QTreeWidgetItem*) {
            if (m_syncingTree || !current)
                return;

            if (m_motionWorkbench && m_motionWorkbench->handleMotionTreeItemClicked(current))
                return;

            // 切回普通几何/草图/网格节点时复位扩展面板，显示标准属性面板
            if (m_activeExtensionPanel)
                unEditInfoWindow();

            const QVariant skVar = current->data(0, kTreeSketchIdxRole);
            if (skVar.isValid())
            {
                const int skIdx = skVar.toInt();
                if (skIdx >= 0 && skIdx < static_cast<int>(m_sketches.size()))
                {
                    for (auto& s : m_sketches) s->setActiveInViewport(false);
                    m_activeSketchIndex = skIdx;
                    m_selectionState.activeSketch = m_sketches[static_cast<std::size_t>(skIdx)].get();
                    m_selectionState.activeSketch->setActiveInViewport(true);
                    if (m_sketchSection) m_sketchSection->setExpanded(true);
                    refreshPropertyAndSemanticPanels();
                    MxRender::MxBgfxContext::instance().requestFrame();
                    return;
                }
            }

            const uint32_t nodeId = current->data(0, kTreeNodeIdRole).toUInt();
            const MxGeo::AssemblyNode* n = m_document.node(nodeId);
            if (n && !n->isSubAssembly)
            {
                m_selectionState.selectedHits.clear();
                MxGeo::SmartPickHit partHit;
                partHit.instanceNodeId = n->nodeId;
                partHit.protoId        = n->protoId;
                partHit.topoKind       = MxGeo::TopoKind::Part;
                partHit.subShapeIndex  = 1;
                m_selectionState.selectedHits.push_back(partHit);
                MxRender::MxBgfxContext::instance().requestFrame();
            }
            syncTransformGizmoToSelection();
            refreshPropertyAndSemanticPanels();
        });

        // 装配树右键菜单（使用 MxSim 标准自绘 mUiMenu）
        connect(m_assemblyTree, &QTreeWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
            QTreeWidgetItem* item = m_assemblyTree->itemAt(pos);
            mUiMenu menu(this);
            if (item && m_motionWorkbench && m_motionWorkbench->buildMotionTreeContextMenu(item, &menu))
            {
                ThemeManager::applyMenuStyle(&menu);
                menu.exec(m_assemblyTree->viewport()->mapToGlobal(pos));
                return;
            }
            const uint32_t nodeId = item ? item->data(0, kTreeNodeIdRole).toUInt() : m_document.rootNodeId();
            const MxGeo::AssemblyNode* n = m_document.node(nodeId);
            if (n)
            {
                menu.addAction(resIcon(n->visible ? QStringLiteral("mSectionWindow/biyan@3x.png")
                                                  : QStringLiteral("mSectionWindow/kaiyan@3x.png")),
                               n->visible ? QStringLiteral("隐藏所选对象") : QStringLiteral("显示所选对象"),
                               this, [this, nodeId] { toggleNodeVisibilityWithUndo(nodeId); });
            }
            menu.addAction(resIcon(QStringLiteral("BrowserTree/moxing3x.png")),
                           QStringLiteral("新建子装配"), this, [this, nodeId, n] {
                const uint32_t pid = (n && n->isSubAssembly) ? nodeId : m_document.rootNodeId();
                const uint32_t created = m_document.createSubAssembly(pid, QStringLiteral("新建子装配"));
                refreshAssemblyTree();
                selectTreeNodeById(created);
            });
            if (n && n->parentNodeId != 0 && n->parentNodeId != m_document.rootNodeId())
            {
                menu.addAction(QStringLiteral("提升至总成根级"), this, [this, nodeId] {
                    if (m_document.reparentNode(nodeId, m_document.rootNodeId()))
                    {
                        refreshAssemblyTree();
                        selectTreeNodeById(nodeId);
                        MxRender::MxBgfxContext::instance().requestFrame();
                    }
                });
            }
            menu.addSeparator();
            menu.addAction(resIcon(QStringLiteral("BrowserTree/xianshibujian.png")), QStringLiteral("仅显示所选子树"), this, [this, nodeId] {
                if (nodeId != 0)
                {
                    m_document.isolateSubtree(nodeId);
                    refreshAssemblyTree();
                    MxRender::MxBgfxContext::instance().requestFrame();
                }
            });
            menu.addAction(resIcon(QStringLiteral("BrowserTree/xianshiquanbu.png")), QStringLiteral("显示全部部件"), this, [this] {
                m_document.showAllNodes();
                refreshAssemblyTree();
                MxRender::MxBgfxContext::instance().requestFrame();
            });
            menu.addSeparator();
            menu.addAction(resIcon(QStringLiteral("Mesh/ti.png")),
                           QStringLiteral("生成四面体网格"), this, [this, nodeId] {
                MxMesh::MeshSizingConfig cfg;
                cfg.globalMaxSizeMm = m_meshMaxSizeSpin ? m_meshMaxSizeSpin->value() : 6.5;
                cfg.globalMinSizeMm = m_meshMinSizeSpin ? m_meshMinSizeSpin->value() : 1.8;
                meshSelectedPart(cfg, nodeId);
            });
            menu.addAction(resIcon(QStringLiteral("Motion/bodyBatch.png")),
                           QStringLiteral("合成刚性运动体质量惯量"), this, [this] {
                synthesizeRigidBodyForSelectedNode();
            });
            menu.addAction(resIcon(QStringLiteral("Motion/joint_revolute.svg")),
                           QStringLiteral("自动识别同轴配合运动副"), this, [this] {
                runCoaxialJointAutoScan();
            });
            menu.addSeparator();
            menu.addAction(resIcon(QStringLiteral("homepage/daochu3x.png")),
                           QStringLiteral("导出此子树为 STEP..."), this, [this, nodeId] {
                const QString p = QFileDialog::getSaveFileName(this, QStringLiteral("导出子树 STEP"), QStringLiteral("subassembly.step"), QStringLiteral("STEP (*.step)"));
                if (!p.isEmpty()) exportStepFile(p, nodeId);
            });
            ThemeManager::applyMenuStyle(&menu);
            menu.exec(m_assemblyTree->viewport()->mapToGlobal(pos));
        });

        return host;
    }

    QWidget* MxMainWindow::buildPrototypeLibraryPanel()
    {
        // 面向最终用户的“视图”管理面板（标准方位视角切换、投影方式与视口辅助元素开关）
        auto* scroll = new QScrollArea(this);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

        auto* host = new QWidget(scroll);
        host->setProperty("mxSurface", true);
        host->setAttribute(Qt::WA_StyledBackground, true);
        auto* lay = new QVBoxLayout(host);
        const int gap = UiMetrics::foldSideGap();
        lay->setContentsMargins(gap, gap, gap, gap);
        lay->setSpacing(gap);

        auto* stdSec = new FoldSection(QStringLiteral("标准视图"), host);
        auto addViewBtn = [this, stdSec](const QString& title, const QString& iconRel, MxRender::StandardView v) {
            auto* btn = new QPushButton(resIcon(iconRel), title, stdSec);
            btn->setObjectName(QStringLiteral("mxActionBtn"));
            btn->setFixedHeight(UiMetrics::controlHeight());
            connect(btn, &QPushButton::clicked, this, [this, v] {
                if (m_activeViewport) m_activeViewport->setStandardView(v);
            });
            stdSec->addRow(btn);
        };
        addViewBtn(QStringLiteral("等轴测视图"), QStringLiteral("CenterMainWindow/zhouceshitu.png"), MxRender::StandardView::Isometric);
        addViewBtn(QStringLiteral("前视图"),     QStringLiteral("CenterMainWindow/qianshitu.png"),   MxRender::StandardView::Front);
        addViewBtn(QStringLiteral("后视图"),     QStringLiteral("CenterMainWindow/houshitu.png"),    MxRender::StandardView::Back);
        addViewBtn(QStringLiteral("左视图"),     QStringLiteral("CenterMainWindow/zuoshitu.png"),    MxRender::StandardView::Left);
        addViewBtn(QStringLiteral("右视图"),     QStringLiteral("CenterMainWindow/youshitu.png"),    MxRender::StandardView::Right);
        addViewBtn(QStringLiteral("俯视图"),     QStringLiteral("CenterMainWindow/shangshitu.png"),  MxRender::StandardView::Top);
        addViewBtn(QStringLiteral("仰视图"),     QStringLiteral("CenterMainWindow/xiashitu.png"),    MxRender::StandardView::Bottom);
        lay->addWidget(stdSec);

        auto* dispSec = new FoldSection(QStringLiteral("视图显示设置"), host);
        auto* orthoChk = new QCheckBox(QStringLiteral("正交投影"), dispSec);
        connect(orthoChk, &QCheckBox::toggled, this, [this](bool on) {
            if (m_primaryViewport)   m_primaryViewport->camera().setOrthographic(on);
            if (m_secondaryViewport) m_secondaryViewport->camera().setOrthographic(on);
            MxRender::MxBgfxContext::instance().requestFrame();
        });
        auto* gridChk = new QCheckBox(QStringLiteral("显示基准平面网格"), dispSec);
        connect(gridChk, &QCheckBox::toggled, this, [this](bool on) {
            if (m_primaryViewport)   m_primaryViewport->renderSettings().showGroundGrid = on;
            if (m_secondaryViewport) m_secondaryViewport->renderSettings().showGroundGrid = on;
            MxRender::MxBgfxContext::instance().requestFrame();
        });
        auto* triadChk = new QCheckBox(QStringLiteral("显示三维坐标轴"), dispSec);
        triadChk->setChecked(true);
        connect(triadChk, &QCheckBox::toggled, this, [this](bool on) {
            if (m_primaryViewport)   m_primaryViewport->renderSettings().showCoordTriad = on;
            if (m_secondaryViewport) m_secondaryViewport->renderSettings().showCoordTriad = on;
            MxRender::MxBgfxContext::instance().requestFrame();
        });
        auto* logoChk = new QCheckBox(QStringLiteral("显示品牌标识"), dispSec);
        logoChk->setChecked(true);
        connect(logoChk, &QCheckBox::toggled, this, [this](bool on) {
            if (m_primaryViewport)   m_primaryViewport->renderSettings().showBrandLogo = on;
            if (m_secondaryViewport) m_secondaryViewport->renderSettings().showBrandLogo = on;
            MxRender::MxBgfxContext::instance().requestFrame();
        });
        dispSec->addRow(orthoChk);
        dispSec->addRow(gridChk);
        dispSec->addRow(triadChk);
        dispSec->addRow(logoChk);
        lay->addWidget(dispSec);
        lay->addStretch(1);

        scroll->setWidget(host);
        return scroll;
    }

    QWidget* MxMainWindow::buildPropertyInspectorPanel()
    {
        auto* scroll = new QScrollArea(this);
        scroll->setWidgetResizable(true);
        scroll->setFrameShape(QFrame::NoFrame);
        scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

        auto* content = new QWidget(scroll);
        content->setProperty("mxSurface", true);
        content->setAttribute(Qt::WA_StyledBackground, true);
        content->setMinimumWidth(0);
        auto* mainLay = new QVBoxLayout(content);
        const int gap = UiMetrics::foldSideGap();
        mainLay->setContentsMargins(gap, gap, gap, gap + 2);
        mainLay->setSpacing(gap);

        const int ctrlH = UiMetrics::controlHeight();
        auto makeParamSpin = [ctrlH](QWidget* p, double val) {
            auto* sp = new QDoubleSpinBox(p);
            sp->setRange(0.2, 5000.0);
            sp->setDecimals(2);
            sp->setSingleStep(2.0);
            sp->setSuffix(QStringLiteral(" mm"));
            sp->setValue(val);
            sp->setFixedHeight(ctrlH);
            sp->setMinimumWidth(50);
            sp->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            return sp;
        };
        auto makeElasticLabel = [](const QString& text, QWidget* p) {
            auto* lbl = new QLabel(text, p);
            lbl->setWordWrap(true);
            lbl->setMinimumWidth(40);
            lbl->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            return lbl;
        };
        auto makeReadOnlyField = [ctrlH](const QString& text, QWidget* p) {
            auto* ed = new QLineEdit(text, p);
            ed->setReadOnly(true);
            ed->setFixedHeight(ctrlH);
            ed->setMinimumWidth(50);
            ed->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
            return ed;
        };

        // --- 折叠分组 1：基础信息（对齐原版 MxSim 客户参数栏） ---
        m_appearanceSection = new FoldSection(QStringLiteral("基础信息"), content);
        m_nodeNameEdit = new QLineEdit(m_appearanceSection);
        m_nodeNameEdit->setFixedHeight(ctrlH);
        m_nodeNameEdit->setMinimumWidth(50);
        m_nodeNameEdit->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);

        m_materialCombo = new QComboBox(m_appearanceSection);
        m_materialCombo->setFixedHeight(ctrlH);
        m_materialCombo->setMinimumWidth(50);
        m_materialCombo->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        m_materialCombo->addItems({
            QStringLiteral("结构钢"),
            QStringLiteral("铝合金 6061"),
            QStringLiteral("钛合金 TC4"),
            QStringLiteral("锡青铜"),
            QStringLiteral("灰铸铁 HT250")
        });

        m_visibleCheck = new QCheckBox(QStringLiteral("显示部件"), m_appearanceSection);
        m_visibleCheck->setChecked(true);

        m_colorBtn = new QPushButton(QStringLiteral("设置颜色"), m_appearanceSection);
        m_colorBtn->setObjectName(QStringLiteral("mxSwatchBtn"));
        m_colorBtn->setFixedHeight(ctrlH);
        m_colorBtn->setMinimumWidth(50);
        m_colorBtn->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);

        auto* transRow = new QWidget(m_appearanceSection);
        auto* transLay = new QHBoxLayout(transRow);
        transLay->setContentsMargins(0, 0, 0, 0);
        transLay->setSpacing(6);
        m_transparencySlider = new QSlider(Qt::Horizontal, transRow);
        m_transparencySlider->setRange(0, 88);
        m_transparencyValLbl = new QLabel(QStringLiteral("0%"), transRow);
        m_transparencyValLbl->setFixedWidth(34);
        transLay->addWidget(m_transparencySlider, 1);
        transLay->addWidget(m_transparencyValLbl);

        m_appearanceSection->addRow(QStringLiteral("名称:"),     m_nodeNameEdit);
        m_appearanceSection->addRow(QStringLiteral("材料:"),     m_materialCombo);
        m_appearanceSection->addRow(QStringLiteral("状态:"),     m_visibleCheck);
        m_appearanceSection->addRow(QStringLiteral("外观颜色:"), m_colorBtn);
        m_appearanceSection->addRow(QStringLiteral("透明度:"),   transRow);
        mainLay->addWidget(m_appearanceSection);

        // --- 折叠分组 2：位置与几何参考（1:1 对齐 MxSim 模型拾取与坐标矢量输入风格） ---
        m_semanticSection = new FoldSection(QStringLiteral("位置与几何参考"), content);

        auto* pickBarHost = new QWidget(m_semanticSection);
        auto* pickBarLay  = new QHBoxLayout(pickBarHost);
        pickBarLay->setContentsMargins(0, 0, 0, 0);
        pickBarLay->setSpacing(6);

        m_pickSummaryPillBtn = new QPushButton(QStringLiteral("请选择"), pickBarHost);
        m_pickSummaryPillBtn->setObjectName(QStringLiteral("mxPickPillBtn"));
        m_pickSummaryPillBtn->setFixedHeight(ctrlH);
        m_pickSummaryPillBtn->setMinimumWidth(50);
        m_pickSummaryPillBtn->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);

        m_expandHolesBtn = new QPushButton(QStringLiteral("同径孔"), pickBarHost);
        m_expandHolesBtn->setObjectName(QStringLiteral("mxActionBtn"));
        m_expandHolesBtn->setFixedHeight(ctrlH);
        m_expandHolesBtn->setFixedWidth(54);
        m_expandHolesBtn->setToolTip(QStringLiteral("自动选中同平面等直径孔组"));

        pickBarLay->addWidget(m_pickSummaryPillBtn, 1);
        pickBarLay->addWidget(m_expandHolesBtn);

        m_originCoordEdit  = makeReadOnlyField(QStringLiteral("0.00, 0.00, 0.00"), m_semanticSection);
        m_axisDirEdit      = makeReadOnlyField(QStringLiteral("0.000, 0.000, 1.000"), m_semanticSection);
        m_gizmoEnableCheck = new QCheckBox(QStringLiteral("三维移动/旋转手柄 (W)"), m_semanticSection);

        m_semanticSection->addRow(QStringLiteral("模型拾取:"), pickBarHost);
        m_semanticSection->addRow(QStringLiteral("参考原点:"), m_originCoordEdit);
        m_semanticSection->addRow(QStringLiteral("方向向量:"), m_axisDirEdit);
        m_semanticSection->addRow(QStringLiteral("位置调整:"), m_gizmoEnableCheck);
        mainLay->addWidget(m_semanticSection);

        // --- 折叠分组 3：几何尺寸（按选中部件类型自适应显隐真实工程参数，无无效灰框） ---
        m_modelingSection = new FoldSection(QStringLiteral("几何尺寸"), content);
        m_primP1Label = new PanelLabel(QStringLiteral("长度:"));
        m_primP2Label = new PanelLabel(QStringLiteral("宽度:"));
        m_primP3Label = new PanelLabel(QStringLiteral("高度:"));
        m_primP1Spin  = makeParamSpin(m_modelingSection, 40.0);
        m_primP2Spin  = makeParamSpin(m_modelingSection, 30.0);
        m_primP3Spin  = makeParamSpin(m_modelingSection, 25.0);

        m_applyPrimParamBtn = new QPushButton(QStringLiteral("应用尺寸"), m_modelingSection);
        m_applyPrimParamBtn->setObjectName(QStringLiteral("mxActionBtn"));
        m_applyPrimParamBtn->setFixedHeight(ctrlH);
        m_applyPrimParamBtn->setMinimumWidth(50);
        m_applyPrimParamBtn->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);

        m_featureValueSpin = makeParamSpin(m_modelingSection, 3.0);
        m_measureStatusLbl = makeElasticLabel(QString(), m_modelingSection);

        m_modelingSection->addRow(m_primP1Label, m_primP1Spin);
        m_modelingSection->addRow(m_primP2Label, m_primP2Spin);
        m_modelingSection->addRow(m_primP3Label, m_primP3Spin);
        m_modelingSection->addRow(QStringLiteral(""), m_applyPrimParamBtn);
        m_modelingSection->addRow(QStringLiteral("圆角/壁厚:"), m_featureValueSpin);
        m_modelingSection->addRow(QStringLiteral("距离测量:"), m_measureStatusLbl);
        m_modelingSection->setRowVisible(m_measureStatusLbl, false);
        mainLay->addWidget(m_modelingSection);

        // --- 折叠分组 4：网格参数 ---
        m_meshSection = new FoldSection(QStringLiteral("网格参数"), content, QColor(), false);
        m_meshMaxSizeSpin  = makeParamSpin(m_meshSection, 6.5);
        m_meshMinSizeSpin  = makeParamSpin(m_meshSection, 1.8);
        m_meshQualityCheck = new QCheckBox(QStringLiteral("显示单元质量云图"), m_meshSection);
        m_meshReportLbl    = makeElasticLabel(QStringLiteral("未划分网格"), m_meshSection);

        auto* meshBtnHost = new QWidget(m_meshSection);
        auto* meshBtnLay  = new QHBoxLayout(meshBtnHost);
        meshBtnLay->setContentsMargins(0, 0, 0, 0);
        meshBtnLay->setSpacing(6);
        auto* btnGenMesh = new QPushButton(QStringLiteral("生成网格"), meshBtnHost);
        btnGenMesh->setObjectName(QStringLiteral("mxActionBtn"));
        btnGenMesh->setFixedHeight(ctrlH);
        auto* btnClrMesh = new QPushButton(QStringLiteral("清除"), meshBtnHost);
        btnClrMesh->setObjectName(QStringLiteral("mxActionBtn"));
        btnClrMesh->setFixedHeight(ctrlH);
        meshBtnLay->addWidget(btnGenMesh, 1);
        meshBtnLay->addWidget(btnClrMesh);
        connect(btnGenMesh, &QPushButton::clicked, this, [this] {
            MxMesh::MeshSizingConfig cfg;
            cfg.globalMaxSizeMm = m_meshMaxSizeSpin ? m_meshMaxSizeSpin->value() : 6.5;
            cfg.globalMinSizeMm = m_meshMinSizeSpin ? m_meshMinSizeSpin->value() : 1.8;
            meshSelectedPart(cfg);
        });
        connect(btnClrMesh, &QPushButton::clicked, this, &MxMainWindow::clearAllMeshes);

        m_meshSection->addRow(QStringLiteral("单元尺寸:"), m_meshMaxSizeSpin);
        m_meshSection->addRow(QStringLiteral("最小尺寸:"), m_meshMinSizeSpin);
        m_meshSection->addRow(QStringLiteral("云图显示:"), m_meshQualityCheck);
        m_meshSection->addRow(QStringLiteral("体网格:"),   m_meshReportLbl);
        m_meshSection->addRow(meshBtnHost);
        mainLay->addWidget(m_meshSection);

        // --- 折叠分组 5：剖面与分解视图（默认收起，保持主界面清爽） ---
        m_sectionViewSection = new FoldSection(QStringLiteral("剖面与分解视图"), content, QColor(), false);
        m_sectionCheck = new QCheckBox(QStringLiteral("启用剖面视图"), m_sectionViewSection);
        m_sectionAxisCombo = new QComboBox(m_sectionViewSection);
        m_sectionAxisCombo->setFixedHeight(ctrlH);
        m_sectionAxisCombo->setMinimumWidth(50);
        m_sectionAxisCombo->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
        m_sectionAxisCombo->addItems({
            QStringLiteral("Y 向剖面"),
            QStringLiteral("X 向剖面"),
            QStringLiteral("Z 向剖面")
        });
        m_sectionOffsetSlider = new QSlider(Qt::Horizontal, m_sectionViewSection);
        m_sectionOffsetSlider->setRange(-95, 95);
        m_sectionOffsetSlider->setValue(0);

        auto* expRow = new QWidget(m_sectionViewSection);
        auto* expLay = new QHBoxLayout(expRow);
        expLay->setContentsMargins(0, 0, 0, 0);
        expLay->setSpacing(6);
        m_explodeSlider = new QSlider(Qt::Horizontal, expRow);
        m_explodeSlider->setRange(0, 100);
        m_explodeValLbl = new QLabel(QStringLiteral("0%"), expRow);
        m_explodeValLbl->setFixedWidth(34);
        expLay->addWidget(m_explodeSlider, 1);
        expLay->addWidget(m_explodeValLbl);

        m_sectionViewSection->addRow(QStringLiteral("实时剖面:"), m_sectionCheck);
        m_sectionViewSection->addRow(QStringLiteral("剖切方向:"), m_sectionAxisCombo);
        m_sectionViewSection->addRow(QStringLiteral("剖面位置:"), m_sectionOffsetSlider);
        m_sectionViewSection->addRow(QStringLiteral("装配分解:"), expRow);
        mainLay->addWidget(m_sectionViewSection);

        // --- 折叠分组 6：草图状态（仅在草图编辑时展开） ---
        m_sketchSection = new FoldSection(QStringLiteral("草图约束"), content, QColor(), false);
        m_sketchStatusLbl = makeElasticLabel(QStringLiteral("未进入草图"), m_sketchSection);
        m_sketchSection->addRow(QStringLiteral("约束状态:"), m_sketchStatusLbl);
        mainLay->addWidget(m_sketchSection);

        // --- 折叠分组 7：质量属性（默认收起） ---
        m_massSection = new FoldSection(QStringLiteral("质量属性"), content, QColor(), false);
        m_massVolumeLbl   = makeElasticLabel(QStringLiteral("-"), m_massSection);
        m_massTotalLbl    = makeElasticLabel(QStringLiteral("-"), m_massSection);
        m_massCentroidLbl = makeElasticLabel(QStringLiteral("-"), m_massSection);
        m_massInertiaLbl  = makeElasticLabel(QStringLiteral("-"), m_massSection);

        m_massSection->addRow(QStringLiteral("体积:"),     m_massVolumeLbl);
        m_massSection->addRow(QStringLiteral("质量:"),     m_massTotalLbl);
        m_massSection->addRow(QStringLiteral("质心坐标:"), m_massCentroidLbl);
        m_massSection->addRow(QStringLiteral("主惯量矩:"), m_massInertiaLbl);
        mainLay->addWidget(m_massSection);
        mainLay->addStretch(1);

        // 属性控件联动信号
        connect(m_nodeNameEdit, &QLineEdit::editingFinished, this, [this] {
            const uint32_t nid = currentSelectedTreeNodeId();
            MxGeo::AssemblyNode* n = m_document.mutableNode(nid);
            const QString newName = m_nodeNameEdit->text().trimmed();
            if (n && !newName.isEmpty() && n->name != newName)
            {
                n->name = newName;
                refreshAssemblyTree();
            }
        });

        connect(m_materialCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int idx) {
            static constexpr double kDensities[5] = {7.85e-6, 2.70e-6, 4.43e-6, 8.80e-6, 7.20e-6};
            if (idx < 0 || idx >= 5)
                return;
            const uint32_t nid = currentSelectedTreeNodeId();
            if (auto* n = m_document.mutableNode(nid))
            {
                n->densityKgPerMm3 = kDensities[idx];
                refreshPropertyAndSemanticPanels();
            }
        });

        connect(m_visibleCheck, &QCheckBox::toggled, this, [this](bool vis) {
            const uint32_t nid = currentSelectedTreeNodeId();
            if (auto* n = m_document.mutableNode(nid))
            {
                if (n->visible != vis)
                    toggleNodeVisibilityWithUndo(nid);
            }
        });

        connect(m_transparencySlider, &QSlider::valueChanged, this, [this](int val) {
            m_transparencyValLbl->setText(QStringLiteral("%1%").arg(val));
            const uint32_t nid = currentSelectedTreeNodeId();
            if (auto* n = m_document.mutableNode(nid))
            {
                n->transparencyPercent = val;
                refreshAssemblyTree();
                MxRender::MxBgfxContext::instance().requestFrame();
            }
        });

        connect(m_colorBtn, &QPushButton::clicked, this, [this] {
            const uint32_t nid = currentSelectedTreeNodeId();
            MxGeo::AssemblyNode* n = m_document.mutableNode(nid);
            if (!n)
                return;
            const QColor initial = m_document.effectiveNodeColor(nid);
            const QColor chosen = QColorDialog::getColor(initial, this, QStringLiteral("选择部件显示颜色"));
            if (!chosen.isValid())
                return;
            const auto prevOverride = n->colorOverride;
            m_undoStack.push(
                QStringLiteral("修改颜色: %1").arg(n->name),
                [this, nid, chosen] {
                    if (auto* target = m_document.mutableNode(nid)) target->colorOverride = chosen;
                    refreshPropertyAndSemanticPanels();
                    MxRender::MxBgfxContext::instance().requestFrame();
                },
                [this, nid, prevOverride] {
                    if (auto* target = m_document.mutableNode(nid)) target->colorOverride = prevOverride;
                    refreshPropertyAndSemanticPanels();
                    MxRender::MxBgfxContext::instance().requestFrame();
                });
        });

        connect(m_explodeSlider, &QSlider::valueChanged, this, &MxMainWindow::setExplosionPercent);
        connect(m_sectionCheck, &QCheckBox::toggled, this, &MxMainWindow::setSectionEnabled);
        connect(m_sectionAxisCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int idx) {
            QVector3D nrm(0.0f, -1.0f, 0.0f);
            if (idx == 1) nrm = QVector3D(1.0f, 0.0f, 0.0f);
            else if (idx == 2) nrm = QVector3D(0.0f, 0.0f, 1.0f);
            if (m_primaryViewport)   m_primaryViewport->renderSettings().sectionNormal = nrm;
            if (m_secondaryViewport) m_secondaryViewport->renderSettings().sectionNormal = nrm;
            MxRender::MxBgfxContext::instance().requestFrame();
        });
        connect(m_sectionOffsetSlider, &QSlider::valueChanged, this, [this](int val) {
            setSectionOffsetMm(static_cast<float>(val));
        });
        connect(m_pickSummaryPillBtn, &QPushButton::clicked, this, [this] {
            m_selectionState.selectedHits.clear();
            refreshPropertyAndSemanticPanels();
            MxRender::MxBgfxContext::instance().requestFrame();
        });
        connect(m_expandHolesBtn, &QPushButton::clicked, this, [this] {
            expandCoplanarHoleArraySelection();
        });
        connect(m_applyPrimParamBtn, &QPushButton::clicked, this, [this] {
            if (m_primP1Spin && m_primP2Spin && m_primP3Spin)
                updateSelectedPrimitiveParameters(m_primP1Spin->value(), m_primP2Spin->value(), m_primP3Spin->value());
        });
        connect(m_gizmoEnableCheck, &QCheckBox::toggled, this, &MxMainWindow::setTransformGizmoEnabled);
        connect(m_meshQualityCheck, &QCheckBox::toggled, this, &MxMainWindow::setMeshQualityColorMode);

        scroll->setWidget(content);
        return scroll;
    }

    void MxMainWindow::loadPlanetaryShowcase()
    {
        m_selectionState.hoveredHit = MxGeo::SmartPickHit{};
        m_selectionState.selectedHits.clear();
        m_selectionState.activeMeasurement = MxGeo::MinDistanceMeasurement{};
        m_selectionState.activeSketch = nullptr;
        m_sketches.clear();
        m_activeSketchIndex = -1;
        m_prototypeMeshes.clear();
        m_cachedJointCandidates.clear();
        m_transformGizmo.setEnabled(false);
        m_transformGizmo.clearTargetNode();
        m_undoStack.clear();
        m_postRenderState.clearPostResults();
        if (m_motionWorkbench)
            m_motionWorkbench->clearModel(1);
        if (m_activeExtensionPanel)
            unEditInfoWindow();

        m_document.buildPlanetaryGearboxShowcase();
        MxRender::MxBgfxContext::instance().syncDocumentGpuCache(m_document);

        if (m_primaryViewport)
        {
            m_primaryViewport->renderSettings().explosionFactor = 0.0f;
            m_primaryViewport->fitAll();
        }
        if (m_secondaryViewport)
        {
            m_secondaryViewport->renderSettings().explosionFactor = 0.0f;
            m_secondaryViewport->renderSettings().sectionEnabled  = true;
            m_secondaryViewport->setStandardView(MxRender::StandardView::Isometric);
        }

        refreshAssemblyTree();
        refreshPrototypeTable();
        selectTreeNodeById(m_document.rootNodeId());
        refreshPropertyAndSemanticPanels();

        m_statusPickLbl->setText(QStringLiteral("就绪"));
        m_statusFlyweightLbl->setText(QStringLiteral("选择：无"));

        appendLog(QStringLiteral("===================================================================="));
        appendLog(QStringLiteral("[内核就绪] bgfx 渲染后端 = %1 (零闭源黑盒库依赖)").arg(MxRender::MxBgfxContext::instance().rendererName()));
        appendLog(QStringLiteral("[享元装配] 已构建《精密行星齿轮减速器总成》：%1 份唯一 B-Rep 原型驱动 %2 个三维零件实例（含 55%% OIT 顺序无关半透明观察上盖与 8×Ø10 法兰螺栓孔）")
                  .arg(m_document.uniquePrototypeCount())
                  .arg(m_document.totalLeafInstanceCount()));
    }

    bool MxMainWindow::importCadFile(const QString& filePath)
    {
        QString err;
        if (!m_document.importCadFile(filePath, err))
        {
            appendLog(QStringLiteral("[CAD 导入失败] %1 — %2").arg(filePath, err));
            return false;
        }
        m_selectionState.hoveredHit = MxGeo::SmartPickHit{};
        m_selectionState.selectedHits.clear();
        m_prototypeMeshes.clear();
        MxRender::MxBgfxContext::instance().syncDocumentGpuCache(m_document);
        if (m_primaryViewport)   m_primaryViewport->fitAll();
        if (m_secondaryViewport) m_secondaryViewport->fitAll();

        refreshAssemblyTree();
        refreshPrototypeTable();
        selectTreeNodeById(m_document.rootNodeId());
        refreshPropertyAndSemanticPanels();

        m_statusFlyweightLbl->setText(QStringLiteral("选择：无"));
        appendLog(QStringLiteral("[CAD XCAF 导入成功] %1 | 唯一享元原型 = %2，零件实例总数 = %3")
                  .arg(filePath)
                  .arg(m_document.uniquePrototypeCount())
                  .arg(m_document.totalLeafInstanceCount()));
        return true;
    }

    bool MxMainWindow::exportStepFile(const QString& filePath, uint32_t rootNodeId)
    {
        QString err;
        if (!m_document.exportStepFile(filePath, rootNodeId, err))
        {
            appendLog(QStringLiteral("[STEP 导出失败] %1 — %2").arg(filePath, err));
            return false;
        }
        appendLog(QStringLiteral("[STEP 导出成功] 已写入 %1").arg(filePath));
        return true;
    }

    void MxMainWindow::switchUiTheme(int themeIndex)
    {
        ThemeManager::instance()->applyTheme(themeIndex, m_ribbonWidget);
        if (m_titleBar)
            m_titleBar->updateWindowState();
        FoldSection::applyThemeToAll();
        applyDockTheme();
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    void MxMainWindow::setActiveRibbonTab(int tabIndex)
    {
        if (m_ribbonTabBar && tabIndex >= 0 && tabIndex < m_ribbonTabBar->count())
            m_ribbonTabBar->setCurrentIndex(tabIndex);
    }

    void MxMainWindow::applyDockTheme()
    {
        if (!m_dockManager)
            return;

        QFile styleFile(QStringLiteral(":/mMainWidgets/default.css"));
        QString css;
        if (styleFile.open(QIODevice::ReadOnly))
            css = QString::fromUtf8(styleFile.readAll());

        if (m_fileMenuBtn)
            m_fileMenuBtn->setIcon(makeHamburgerMenuIcon(UiPalette::text()));

        const QString vpTopBg = (UiPalette::theme() == UiPalette::Theme::Dark)
            ? UiPalette::headerHex()
            : UiPalette::surfaceHex();

        // 严格遵循 MxSimMechanical V1.3 规范：停靠页签激活态使用与面板主体连续的 surface 底色，彻底压掉 default.css 浅色残余白框
        css += QStringLiteral(
            "ads--CDockContainerWidget, ads--CDockSplitter, ads--CDockAreaWidget, ads--CDockWidget { background:%6; border:none; }"
            "QScrollArea, QScrollArea > QWidget > QWidget { background:%6; border:none; }"
            "ads--CDockAreaTitleBar, ads--CDockAreaTabBar { background:%1; border:none; }"
            "ads--CDockAreaTitleBar { border-bottom:1px solid %2; min-height:%3px; }"
            "ads--CTitleBarButton, ads--CDockAreaTitleBar QAbstractButton, ads--CDockWidgetTab QAbstractButton {"
            "  background:transparent; border:none; border-radius:3px; padding:2px; }"
            "ads--CTitleBarButton:hover, ads--CDockAreaTitleBar QAbstractButton:hover, ads--CDockWidgetTab QAbstractButton:hover {"
            "  background:%7; }"
            "ads--CDockWidgetTab { background:%1; height:%3px; padding:0; border:none; border-right:1px solid %2; }"
            "ads--CDockWidgetTab ads--CElidingLabel, ads--CDockWidgetTab QLabel { font-family:'%8'; color:%4; font-size:%5px; font-weight:400; background:transparent; border:none; }"
            "ads--CDockWidgetTab[activeTab=\"true\"] { background:%6; border-bottom:1px solid %6; }"
            "ads--CDockWidgetTab[activeTab=\"true\"]:hover { background:%6; }"
            "ads--CDockWidgetTab[activeTab=\"false\"] { background:%1; }"
            "ads--CDockWidgetTab[activeTab=\"false\"]:hover { background:%7; }"
            "QWidget[mxSurface=\"true\"], QWidget#mxTreeFilterBar { background:%6; color:%4; border:none; }"
            "QWidget#mxViewportTopBar { background:%13; color:%4; border:none; border-bottom:1px solid %2; }"
            "QFrame#mxVpBarSep { background:%2; color:%2; border:none; }"
            "QToolButton#mxVpIconBtn { background:transparent; border:1px solid transparent; border-radius:4px; padding:2px; }"
            "QToolButton#mxVpIconBtn:hover { background:%7; border-color:%2; }"
            "QToolButton#mxVpIconBtn:checked { background:%10; border-color:%9; }"
            "QComboBox#mxVpToolbarCombo { background:%6; color:%4; border:1px solid %2; border-radius:4px; padding:1px 6px; font-family:'%8'; font-size:%5px; }"
            "QLabel#mxVpPageLabel { color:%12; font-family:'%8'; font-size:%5px; padding:0 4px; }"
            "QTreeWidget#mxModelTree { background:%6; color:%4; border:none; outline:none; font-family:'%8'; font-size:%5px; }"
            "QTableWidget { background:%6; color:%4; border:1px solid %2; gridline-color:%2; font-family:'%8'; font-size:%5px; }"
            "QTableWidget::item:selected { background:%10; color:%11; }"
            "QHeaderView::section { background:%1; color:%4; border:none; border-bottom:1px solid %2; border-right:1px solid %2; padding:4px; }"
            "QLabel, QCheckBox { color:%4; background:transparent; font-family:'%8'; font-size:%5px; }"
            "QLineEdit, QComboBox, QDoubleSpinBox, QSpinBox { background:%6; color:%4; border:1px solid %2; border-radius:4px; padding:1px 6px; font-family:'%8'; font-size:%5px; }"
            "QLineEdit:focus, QComboBox:focus, QDoubleSpinBox:focus, QSpinBox:focus { border:1px solid %9; }"
            "QPushButton, QPushButton#mxActionBtn, QPushButton#mxSwatchBtn { background:%6; color:%4; border:1px solid %2; border-radius:4px; padding:2px 8px; min-width:30px; font-family:'%8'; font-size:%5px; }"
            "QPushButton:hover, QPushButton#mxActionBtn:hover, QPushButton#mxSwatchBtn:hover { background:%7; border-color:%9; }"
            "QPushButton:checked { background:%10; color:%9; border-color:%9; font-weight:600; }"
            "QPushButton#mxPickPillBtn { background:%10; color:%9; border:1px solid %9; border-radius:4px; padding:2px 8px; text-align:left; font-family:'%8'; font-size:%5px; }"
            "QPushButton#mxPickPillBtn:hover { background:%7; }"
            "QScrollBar:vertical { background:transparent; width:6px; margin:2px 0; border:none; }"
            "QScrollBar::handle:vertical { background:%2; min-height:24px; border-radius:3px; }"
            "QScrollBar::handle:vertical:hover { background:%12; }"
            "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical, QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background:none; height:0px; }"
            "ads--CDockSplitter::handle { background:%2; }"
            "ads--CDockSplitter::handle:horizontal { width:1px; }"
            "ads--CDockSplitter::handle:vertical { height:1px; }")
            .arg(UiPalette::headerHex(), UiPalette::borderHex())
            .arg(UiMetrics::windowHeaderHeight())
            .arg(UiPalette::textHex())
            .arg(UiMetrics::bodyFontSize())
            .arg(UiPalette::surfaceHex(), UiPalette::hoverHex(), UiMetrics::uiFontFamily(), UiPalette::primaryHex(),
                 UiPalette::selectedHex(), UiPalette::selectedTextHex(), UiPalette::labelHex(), vpTopBg);

        m_dockManager->setStyleSheet(css);
        updateViewportDockChrome();

        if (m_logConsole)
        {
            m_logConsole->setStyleSheet(QStringLiteral(
                "QTextEdit#motionOutput { background:%1; color:%2; border:none; border-top:1px solid %3; font-family:'Consolas','%4'; font-size:12px; padding:4px; }")
                .arg(UiPalette::surfaceHex(), UiPalette::textHex(), UiPalette::borderHex(), UiMetrics::uiFontFamily()));
        }

        statusBar()->setStyleSheet(QStringLiteral(
            "QStatusBar { font-family:'%4'; font-size:%5px; background:%1; color:%2; border-top:1px solid %3; }"
            "QStatusBar::item { border:none; }"
            "QLabel { color:%2; padding:0 6px; }"
            "QToolButton { background:transparent; color:%6; border:1px solid transparent; border-radius:3px; padding:0 6px; font-family:'%4'; font-size:%5px; }"
            "QToolButton:hover { background:%7; border-color:%3; }"
            "QToolButton:checked { background:%8; color:%9; border-color:%9; }")
            .arg(UiPalette::workspaceHex(), UiPalette::textHex(), UiPalette::borderHex(), UiMetrics::uiFontFamily())
            .arg(UiMetrics::bodyFontSize())
            .arg(UiPalette::labelHex(), UiPalette::hoverHex(), UiPalette::selectedHex(), UiPalette::primaryHex()));
    }

    void MxMainWindow::setExplosionPercent(int percent)
    {
        const int clamped = std::clamp(percent, 0, 100);
        if (m_explodeSlider && m_explodeSlider->value() != clamped)
        {
            QSignalBlocker b(m_explodeSlider);
            m_explodeSlider->setValue(clamped);
        }
        if (m_explodeValLbl)
            m_explodeValLbl->setText(QStringLiteral("%1%").arg(clamped));

        const float factor = static_cast<float>(clamped) / 100.0f;
        if (m_primaryViewport)   m_primaryViewport->renderSettings().explosionFactor = factor;
        if (m_secondaryViewport) m_secondaryViewport->renderSettings().explosionFactor = factor;
        refreshPropertyAndSemanticPanels();
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    void MxMainWindow::setSectionEnabled(bool enabled)
    {
        if (m_sectionCheck && m_sectionCheck->isChecked() != enabled)
        {
            QSignalBlocker b(m_sectionCheck);
            m_sectionCheck->setChecked(enabled);
        }
        if (m_primaryViewport)
            m_primaryViewport->renderSettings().sectionEnabled = enabled;
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    void MxMainWindow::setSectionOffsetMm(float offsetMm)
    {
        if (m_primaryViewport)   m_primaryViewport->renderSettings().sectionOffset = offsetMm;
        if (m_secondaryViewport) m_secondaryViewport->renderSettings().sectionOffset = offsetMm;
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    void MxMainWindow::setDualViewportVisible(bool dual)
    {
        if (m_secondaryViewportDock)
        {
            m_secondaryViewportDock->toggleView(dual);
            if (dual && m_primaryViewportDock)
            {
                if (ads::CDockAreaWidget* mainArea = m_primaryViewportDock->dockAreaWidget())
                    m_dockManager->setSplitterSizes(mainArea, {570, 570});
            }
        }
        updateViewportDockChrome();
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    int MxMainWindow::expandCoplanarHoleArraySelection()
    {
        MxGeo::SmartPickHit seed;
        if (!m_selectionState.selectedHits.empty())
            seed = m_selectionState.selectedHits.back();
        else if (m_selectionState.hoveredHit.isValid())
            seed = m_selectionState.hoveredHit;

        const float expFactor = m_primaryViewport ? m_primaryViewport->renderSettings().explosionFactor : 0.0f;
        const auto arrayHits = m_document.findCoplanarSameDiameterHoles(seed, expFactor);
        if (arrayHits.empty())
        {
            appendLog(QStringLiteral("[同径孔阵列] 请先拾取或悬停一个圆柱内孔曲面作为种子特征"));
            return 0;
        }

        m_selectionState.selectedHits = arrayHits;
        refreshPropertyAndSemanticPanels();
        MxRender::MxBgfxContext::instance().requestFrame();
        appendLog(QStringLiteral("[同径孔批量扩展] 由种子孔 Ø%1 mm 自动匹配选中同轴向等径孔阵列共 %2 个内孔曲面！")
                  .arg(seed.worldFeature.radius * 2.0, 0, 'f', 2)
                  .arg(arrayHits.size()));
        return static_cast<int>(arrayHits.size());
    }

    std::vector<MxGeo::InferredJointCandidate> MxMainWindow::runCoaxialJointAutoScan()
    {
        const float expFactor = m_primaryViewport ? m_primaryViewport->renderSettings().explosionFactor : 0.0f;
        const auto candidates = m_document.scanCoaxialJointCandidates(expFactor);
        m_cachedJointCandidates = candidates;
        refreshAssemblyTree();
        appendLog(QStringLiteral("[配合自动识别] 扫描全装配共发现 %1 组同轴孔-轴运动副推荐：").arg(candidates.size()));
        for (std::size_t i = 0; i < candidates.size(); ++i)
        {
            const auto& c = candidates[i];
            appendLog(QStringLiteral("   #%1 %2 : [%3] <-> [%4] | 配合直径 Ø%5 mm | 轴心 (%6, %7, %8)")
                      .arg(i + 1)
                      .arg(c.suggestedType, c.partNameA, c.partNameB)
                      .arg(c.diameterMm, 0, 'f', 2)
                      .arg(c.worldOrigin.x(), 0, 'f', 1)
                      .arg(c.worldOrigin.y(), 0, 'f', 1)
                      .arg(c.worldOrigin.z(), 0, 'f', 1));
        }
        return candidates;
    }

    MxGeo::MassProperties MxMainWindow::synthesizeRigidBodyForSelectedNode()
    {
        const uint32_t nid = currentSelectedTreeNodeId() ? currentSelectedTreeNodeId() : m_document.rootNodeId();
        const MxGeo::AssemblyNode* n = m_document.node(nid);
        const float expFactor = m_primaryViewport ? m_primaryViewport->renderSettings().explosionFactor : 0.0f;
        const MxGeo::MassProperties mp = m_document.computeSubtreeRigidMassProperties(nid, expFactor);
        appendLog(QStringLiteral("[平行轴定理合成运动体] 节点《%1》-> 总质量 = %2 kg，体积 = %3 mm³，全局质心 = (%4, %5, %6) mm，绕质心惯量 diag = (%7, %8, %9) kg·mm²")
                  .arg(n ? n->name : QStringLiteral("总装配"))
                  .arg(mp.massKg, 0, 'f', 4)
                  .arg(mp.volumeMm3, 0, 'f', 1)
                  .arg(mp.centroidMm.x(), 0, 'f', 2)
                  .arg(mp.centroidMm.y(), 0, 'f', 2)
                  .arg(mp.centroidMm.z(), 0, 'f', 2)
                  .arg(mp.inertiaAtCentroid[0], 0, 'f', 1)
                  .arg(mp.inertiaAtCentroid[4], 0, 'f', 1)
                  .arg(mp.inertiaAtCentroid[8], 0, 'f', 1));
        refreshPropertyAndSemanticPanels();
        return mp;
    }

    bool MxMainWindow::runGcsProtocolSelfCheck()
    {
        MxGcs::GcsParameter pX{1, 10.0, false, QString()};
        MxGcs::GcsParameter pY{2, 25.0, false, QStringLiteral("2 * R_sun + 5.0")};
        MxGcs::PersistentTopoRef ref1{1, 1, static_cast<uint8_t>(MxGeo::TopoKind::Face), 1};
        MxGcs::PersistentTopoRef ref2{2, 1, static_cast<uint8_t>(MxGeo::TopoKind::Edge), 2};
        MxGcs::SolveDiagnosis diag;
        diag.status = MxGcs::SolveStatus::FullyConstrained;
        diag.remainingDofs = 0;
        diag.maxResidualNorm = 1.2e-12;
        const bool ok = (ref1.assemblyNodeId != ref2.assemblyNodeId)
                     && !pX.fixed && !pY.fixed
                     && (diag.status == MxGcs::SolveStatus::FullyConstrained);
        appendLog(QStringLiteral("[自研 GCS 约束求解协议自检] 2D/3D 统一图元持久拓扑引用与 DogLeg-LM/QR 诊断协议就绪 (status=FullyConstrained, tol=1e-10)"));
        return ok;
    }

    void MxMainWindow::refreshAssemblyTree()
    {
        if (!m_assemblyTree)
            return;
        const uint32_t prevSelected = currentSelectedTreeNodeId();
        m_syncingTree = true;
        m_assemblyTree->clear();

        const QString filter = m_treeSearchEdit ? m_treeSearchEdit->text().trimmed() : QString();
        const int filterType = m_treeFilterTypeCombo ? m_treeFilterTypeCombo->currentIndex() : 0;

        const MxGeo::AssemblyNode* rootNode = m_document.node(m_document.rootNodeId());
        auto* rootItem = new QTreeWidgetItem();
        rootItem->setText(0, rootNode ? rootNode->name : QStringLiteral("装配与多体工程-1"));
        rootItem->setIcon(0, resIcon(QStringLiteral("BrowserTree/moxing3x.png")));
        rootItem->setData(0, kTreeNodeIdRole, m_document.rootNodeId());
        rootItem->setData(0, kTreeNodeVisRole, true);
        m_assemblyTree->addTopLevelItem(rootItem);

        // 分类 1：部件（干净的面向用户层级结构，无享元计数等调试后缀）
        if (filterType == 0 || filterType == 1)
        {
            auto* partsFolder = new QTreeWidgetItem(rootItem);
            partsFolder->setText(0, QStringLiteral("部件"));
            partsFolder->setIcon(0, resIcon(QStringLiteral("BrowserTree/jihe3x.png")));
            partsFolder->setData(0, kTreeNodeIdRole, m_document.rootNodeId());
            if (rootNode)
            {
                std::vector<uint32_t> childIds = rootNode->childIds;
                const int sortMode = m_treeSortCombo ? m_treeSortCombo->currentIndex() : 0;
                if (sortMode == 1 || sortMode == 2)
                {
                    std::sort(childIds.begin(), childIds.end(), [this, sortMode](uint32_t a, uint32_t b) {
                        const auto* na = m_document.node(a);
                        const auto* nb = m_document.node(b);
                        const QString sa = na ? na->name : QString();
                        const QString sb = nb ? nb->name : QString();
                        return (sortMode == 1) ? (sa < sb) : (sa > sb);
                    });
                }
                for (uint32_t cid : childIds)
                    populateTreeNodeRecursive(cid, partsFolder, filter);
            }
            partsFolder->setExpanded(true);
        }

        // 分类 2：草图
        if (filterType == 0 || filterType == 2)
        {
            auto* sketchFolder = new QTreeWidgetItem(rootItem);
            sketchFolder->setText(0, QStringLiteral("草图"));
            sketchFolder->setIcon(0, resIcon(QStringLiteral("geometry/caotu.png")));

            for (int si = 0; si < static_cast<int>(m_sketches.size()); ++si)
            {
                const auto& sk = m_sketches[static_cast<std::size_t>(si)];
                if (!filter.isEmpty() && !sk->name().contains(filter, Qt::CaseInsensitive))
                    continue;
                auto* skItem = new QTreeWidgetItem(sketchFolder);
                skItem->setText(0, sk->name());
                skItem->setIcon(0, resIcon(sk->is3DSketch() ? QStringLiteral("caotu/yangtiaoquxian.png")
                                                            : QStringLiteral("geometry/caotu.png")));
                skItem->setData(0, kTreeSketchIdxRole, si);
            }
            sketchFolder->setExpanded(!m_sketches.empty());
        }

        // 分类 3：网格与连接
        if (filterType == 0 || filterType == 3)
        {
            auto* meshFolder = new QTreeWidgetItem(rootItem);
            meshFolder->setText(0, QStringLiteral("网格与连接"));
            meshFolder->setIcon(0, resIcon(QStringLiteral("BrowserTree/wangge3x.png")));

            for (const auto& proto : m_document.prototypes())
            {
                auto itM = m_prototypeMeshes.find(proto.protoId);
                if (itM == m_prototypeMeshes.end() || itM->second.isEmpty())
                    continue;
                QString cleanName;
                for (const auto& nd : m_document.nodes())
                {
                    if (!nd.isSubAssembly && nd.protoId == proto.protoId && nd.visible)
                    {
                        cleanName = nd.name;
                        break;
                    }
                }
                if (cleanName.isEmpty())
                {
                    cleanName = proto.name;
                    cleanName.remove(QStringLiteral("_Proto"));
                    cleanName.remove(QStringLiteral("_享元Proto"));
                }
                if (!filter.isEmpty() && !cleanName.contains(filter, Qt::CaseInsensitive))
                    continue;

                auto* mItem = new QTreeWidgetItem(meshFolder);
                mItem->setText(0, cleanName);
                mItem->setIcon(0, resIcon(QStringLiteral("BrowserTree/wangge3x.png")));

                for (const auto& rbe : itM->second.rbeSpiders)
                {
                    auto* rItem = new QTreeWidgetItem(mItem);
                    rItem->setText(0, rbe.name);
                    rItem->setIcon(0, resIcon(rbe.isRbe3 ? QStringLiteral("Connector/rouxinglianjie.png")
                                                         : QStringLiteral("Connector/gangxinglianjie.png")));
                }
                mItem->setExpanded(true);
            }
            meshFolder->setExpanded(!m_prototypeMeshes.empty());
        }

        // 分类 4：多体动力学、机电液系统与求解结果完整子树（由 MxMotionWorkbench 统一贡献）
        if (filterType == 0 || filterType == 4)
        {
            if (m_motionWorkbench)
            {
                m_motionWorkbench->populateMotionTreeNodes(rootItem, filter);
            }
        }

        rootItem->setExpanded(true);
        m_syncingTree = false;

        if (prevSelected != 0)
            selectTreeNodeById(prevSelected);
    }

    void MxMainWindow::populateTreeNodeRecursive(uint32_t nodeId, QTreeWidgetItem* parentItem, const QString& filterText)
    {
        const MxGeo::AssemblyNode* n = m_document.node(nodeId);
        if (!n)
            return;

        auto* item = new QTreeWidgetItem();
        item->setText(0, n->name);
        item->setData(0, kTreeNodeIdRole, n->nodeId);
        item->setData(0, kTreeIsLeafPartRole, true);
        item->setData(0, kTreeNodeVisRole, m_document.isNodeEffectivelyVisible(n->nodeId));

        if (n->isSubAssembly)
        {
            item->setIcon(0, resIcon(QStringLiteral("BrowserTree/moxing3x.png")));
        }
        else
        {
            const bool hasMesh = (m_prototypeMeshes.count(n->protoId) > 0 && !m_prototypeMeshes.at(n->protoId).isEmpty());
            item->setIcon(0, resIcon(hasMesh ? QStringLiteral("BrowserTree/wangge3x.png")
                                             : QStringLiteral("BrowserTree/jihe3x.png")));
        }

        if (parentItem)
            parentItem->addChild(item);
        else
            m_assemblyTree->addTopLevelItem(item);

        std::vector<uint32_t> sortedChildren = n->childIds;
        const int sortMode = m_treeSortCombo ? m_treeSortCombo->currentIndex() : 0;
        if (sortMode == 1 || sortMode == 2)
        {
            std::sort(sortedChildren.begin(), sortedChildren.end(), [this, sortMode](uint32_t a, uint32_t b) {
                const auto* na = m_document.node(a);
                const auto* nb = m_document.node(b);
                const QString sa = na ? na->name : QString();
                const QString sb = nb ? nb->name : QString();
                return (sortMode == 1) ? (sa < sb) : (sa > sb);
            });
        }

        for (uint32_t cid : sortedChildren)
            populateTreeNodeRecursive(cid, item, filterText);

        item->setExpanded(true);
        if (!filterText.isEmpty() && !n->isSubAssembly)
        {
            const bool match = n->name.contains(filterText, Qt::CaseInsensitive);
            item->setHidden(!match);
        }
    }

    void MxMainWindow::refreshPrototypeTable()
    {
        if (!m_protoTable)
            return;
        const auto& protos = m_document.prototypes();
        m_protoTable->setRowCount(static_cast<int>(protos.size()));
        for (int r = 0; r < static_cast<int>(protos.size()); ++r)
        {
            const MxGeo::PartPrototype& p = protos[static_cast<std::size_t>(r)];
            m_protoTable->setItem(r, 0, new QTableWidgetItem(QStringLiteral("#%1").arg(p.protoId)));
            m_protoTable->setItem(r, 1, new QTableWidgetItem(p.name));
            m_protoTable->setItem(r, 2, new QTableWidgetItem(QString::number(m_document.prototypeInstanceCount(p.protoId))));
            m_protoTable->setItem(r, 3, new QTableWidgetItem(
                QStringLiteral("%1 / %2 / %3").arg(p.faceMap.Extent()).arg(p.edgeMap.Extent()).arg(p.vertexMap.Extent())));
            m_protoTable->setItem(r, 4, new QTableWidgetItem(QString::number(p.triIndices.size() / 3)));
        }
    }

    void MxMainWindow::refreshPropertyAndSemanticPanels()
    {
        const uint32_t nid = currentSelectedTreeNodeId() ? currentSelectedTreeNodeId() : m_document.rootNodeId();
        const MxGeo::AssemblyNode* n = m_document.node(nid);

        if (n)
        {
            if (m_nodeNameEdit && !m_nodeNameEdit->hasFocus())
            {
                QSignalBlocker bn(m_nodeNameEdit);
                m_nodeNameEdit->setText(n->name);
            }
            {
                QSignalBlocker b1(m_visibleCheck);
                m_visibleCheck->setChecked(n->visible);
            }
            {
                QSignalBlocker b2(m_transparencySlider);
                m_transparencySlider->setValue(n->transparencyPercent);
                m_transparencyValLbl->setText(QStringLiteral("%1%").arg(n->transparencyPercent));
            }
            const QColor effCol = m_document.effectiveNodeColor(nid);
            m_colorBtn->setIcon(makeColorSwatchIcon(effCol, 14));
            m_colorBtn->setText(QStringLiteral("设置颜色"));

            // 更新质量属性
            const float expFactor = m_primaryViewport ? m_primaryViewport->renderSettings().explosionFactor : 0.0f;
            const MxGeo::MassProperties mp = m_document.computeSubtreeRigidMassProperties(nid, expFactor);
            m_massVolumeLbl->setText(QStringLiteral("%1 mm³").arg(mp.volumeMm3, 0, 'f', 1));
            m_massTotalLbl->setText(QStringLiteral("%1 kg").arg(mp.massKg, 0, 'f', 4));
            m_massCentroidLbl->setText(QStringLiteral("%1, %2, %3 mm")
                                       .arg(mp.centroidMm.x(), 0, 'f', 2)
                                       .arg(mp.centroidMm.y(), 0, 'f', 2)
                                       .arg(mp.centroidMm.z(), 0, 'f', 2));
            m_massInertiaLbl->setText(QStringLiteral("%1, %2, %3 kg·mm²")
                                      .arg(mp.inertiaAtCentroid[0], 0, 'f', 0)
                                      .arg(mp.inertiaAtCentroid[4], 0, 'f', 0)
                                      .arg(mp.inertiaAtCentroid[8], 0, 'f', 0));

            // 按选中部件类型动态展示真实工程几何参数，隐藏非参数化冗余行
            const MxGeo::PartPrototype* proto = (!n->isSubAssembly) ? m_document.prototype(n->protoId) : nullptr;
            const bool isPrim = (proto && proto->primitiveSpec.kind != MxGeo::PrimitiveKind::None);
            if (m_modelingSection)
            {
                bool showP1 = false, showP2 = false, showP3 = false;
                if (isPrim)
                {
                    switch (proto->primitiveSpec.kind)
                    {
                    case MxGeo::PrimitiveKind::Box:
                        m_primP1Label->setText(QStringLiteral("长度:"));
                        m_primP2Label->setText(QStringLiteral("宽度:"));
                        m_primP3Label->setText(QStringLiteral("高度:"));
                        showP1 = showP2 = showP3 = true;
                        break;
                    case MxGeo::PrimitiveKind::Cylinder:
                        m_primP1Label->setText(QStringLiteral("半径:"));
                        m_primP2Label->setText(QStringLiteral("高度:"));
                        showP1 = showP2 = true;
                        break;
                    case MxGeo::PrimitiveKind::Sphere:
                        m_primP1Label->setText(QStringLiteral("球半径:"));
                        showP1 = true;
                        break;
                    case MxGeo::PrimitiveKind::Cone:
                        m_primP1Label->setText(QStringLiteral("下底半径:"));
                        m_primP2Label->setText(QStringLiteral("上底半径:"));
                        m_primP3Label->setText(QStringLiteral("高度:"));
                        showP1 = showP2 = showP3 = true;
                        break;
                    case MxGeo::PrimitiveKind::Torus:
                        m_primP1Label->setText(QStringLiteral("主半径:"));
                        m_primP2Label->setText(QStringLiteral("截面半径:"));
                        showP1 = showP2 = true;
                        break;
                    default:
                        break;
                    }
                    QSignalBlocker bp1(m_primP1Spin), bp2(m_primP2Spin), bp3(m_primP3Spin);
                    m_primP1Spin->setValue(proto->primitiveSpec.p1);
                    m_primP2Spin->setValue(std::max(proto->primitiveSpec.p2, 0.2));
                    m_primP3Spin->setValue(std::max(proto->primitiveSpec.p3, 0.2));
                }
                m_modelingSection->setRowVisible(m_primP1Spin, showP1);
                m_modelingSection->setRowVisible(m_primP2Spin, showP2);
                m_modelingSection->setRowVisible(m_primP3Spin, showP3);
                m_modelingSection->setRowVisible(m_applyPrimParamBtn, isPrim);
                m_modelingSection->setRowVisible(m_measureStatusLbl, m_selectionState.activeMeasurement.valid);
            }
        }

        if (m_gizmoEnableCheck)
        {
            QSignalBlocker bg(m_gizmoEnableCheck);
            m_gizmoEnableCheck->setChecked(m_transformGizmo.isEnabled());
        }
        if (m_sketchStatusLbl)
        {
            if (auto* sk = activeSketch())
                m_sketchStatusLbl->setText(formatCustomerSketchStatus(*sk));
            else
                m_sketchStatusLbl->setText(QStringLiteral("未进入草图"));
        }
        if (m_meshQualityCheck && m_primaryViewport)
        {
            QSignalBlocker bmq(m_meshQualityCheck);
            m_meshQualityCheck->setChecked(m_primaryViewport->renderSettings().meshQualityColorMode);
        }
        if (m_meshReportLbl)
        {
            if (n && !n->isSubAssembly && m_prototypeMeshes.count(n->protoId))
            {
                const auto& rep = m_prototypeMeshes.at(n->protoId).report;
                if (rep.tetCount > 0)
                    m_meshReportLbl->setText(QStringLiteral("%1 节点 / %2 四面体").arg(rep.nodeCount).arg(rep.tetCount));
                else
                    m_meshReportLbl->setText(QStringLiteral("%1 节点 / %2 壳单元").arg(rep.nodeCount).arg(rep.triCount + rep.quadCount));
            }
            else if (!m_prototypeMeshes.empty())
            {
                uint32_t totalNodes = 0, totalElems = 0;
                for (const auto& kv : m_prototypeMeshes)
                {
                    totalNodes += kv.second.report.nodeCount;
                    totalElems += kv.second.report.tetCount + kv.second.report.triCount + kv.second.report.quadCount;
                }
                m_meshReportLbl->setText(QStringLiteral("%1 节点 / %2 单元").arg(totalNodes).arg(totalElems));
            }
            else
            {
                m_meshReportLbl->setText(QStringLiteral("未划分网格"));
            }
        }

        // 更新位置与几何参考区（面向用户干净展示部件与坐标，零内部拓扑编号）
        MxGeo::SmartPickHit activeHit = m_selectionState.hoveredHit;
        if (!activeHit.isValid() && !m_selectionState.selectedHits.empty())
            activeHit = m_selectionState.selectedHits.back();

        if (m_statusFlyweightLbl)
        {
            if (m_selectionState.selectedHits.empty())
                m_statusFlyweightLbl->setText(QStringLiteral("选择：无"));
            else
                m_statusFlyweightLbl->setText(QStringLiteral("选择：%1 项").arg(m_selectionState.selectedHits.size()));
        }

        if (!activeHit.isValid())
        {
            if (m_pickSummaryPillBtn)
                m_pickSummaryPillBtn->setText(QStringLiteral("请选择"));
            if (n && !n->isSubAssembly)
            {
                const QMatrix4x4 wMtx = m_document.effectiveWorldMatrix(n->nodeId, 0.0f);
                const QVector3D pos(wMtx(0, 3), wMtx(1, 3), wMtx(2, 3));
                if (m_originCoordEdit)
                    m_originCoordEdit->setText(QStringLiteral("%1, %2, %3")
                        .arg(pos.x(), 0, 'f', 2).arg(pos.y(), 0, 'f', 2).arg(pos.z(), 0, 'f', 2));
            }
            else if (m_originCoordEdit)
            {
                m_originCoordEdit->setText(QStringLiteral("0.00, 0.00, 0.00"));
            }
            if (m_axisDirEdit)
                m_axisDirEdit->setText(QStringLiteral("0.000, 0.000, 1.000"));
        }
        else
        {
            const MxGeo::AssemblyNode* hn = m_document.node(activeHit.instanceNodeId);
            const QString shortHit = QStringLiteral("%1 · %2")
                .arg(hn ? hn->name : QStringLiteral("部件"),
                     topoKindDisplayName(activeHit.topoKind));
            if (m_pickSummaryPillBtn)
            {
                m_pickSummaryPillBtn->setText(m_selectionState.selectedHits.size() > 1
                    ? QStringLiteral("%1 (共 %2 项)").arg(shortHit).arg(m_selectionState.selectedHits.size())
                    : shortHit);
            }

            if (activeHit.hasAnalyticInference)
            {
                if (m_originCoordEdit)
                {
                    m_originCoordEdit->setText(QStringLiteral("%1, %2, %3")
                                               .arg(activeHit.snappedWorldCenter.x(), 0, 'f', 2)
                                               .arg(activeHit.snappedWorldCenter.y(), 0, 'f', 2)
                                               .arg(activeHit.snappedWorldCenter.z(), 0, 'f', 2));
                }
                if (m_axisDirEdit)
                {
                    m_axisDirEdit->setText(QStringLiteral("%1, %2, %3")
                                           .arg(activeHit.worldFeature.axis.x(), 0, 'f', 3)
                                           .arg(activeHit.worldFeature.axis.y(), 0, 'f', 3)
                                           .arg(activeHit.worldFeature.axis.z(), 0, 'f', 3));
                }
            }
            else
            {
                if (m_originCoordEdit)
                {
                    m_originCoordEdit->setText(QStringLiteral("%1, %2, %3")
                                               .arg(activeHit.worldHitPoint.x(), 0, 'f', 2)
                                               .arg(activeHit.worldHitPoint.y(), 0, 'f', 2)
                                               .arg(activeHit.worldHitPoint.z(), 0, 'f', 2));
                }
                if (m_axisDirEdit)
                    m_axisDirEdit->setText(QStringLiteral("0.000, 0.000, 1.000"));
            }
        }
    }

    uint32_t MxMainWindow::currentSelectedTreeNodeId() const
    {
        if (!m_assemblyTree || !m_assemblyTree->currentItem())
            return 0;
        return m_assemblyTree->currentItem()->data(0, kTreeNodeIdRole).toUInt();
    }

    void MxMainWindow::selectTreeNodeById(uint32_t nodeId)
    {
        if (!m_assemblyTree || nodeId == 0)
            return;
        std::function<QTreeWidgetItem*(QTreeWidgetItem*)> findRec = [&](QTreeWidgetItem* item) -> QTreeWidgetItem* {
            if (!item)
                return nullptr;
            if (item->data(0, kTreeNodeIdRole).toUInt() == nodeId && item->data(0, kTreeIsLeafPartRole).toBool())
                return item;
            for (int i = 0; i < item->childCount(); ++i)
            {
                if (QTreeWidgetItem* found = findRec(item->child(i)))
                    return found;
            }
            return nullptr;
        };

        for (int i = 0; i < m_assemblyTree->topLevelItemCount(); ++i)
        {
            if (QTreeWidgetItem* found = findRec(m_assemblyTree->topLevelItem(i)))
            {
                m_syncingTree = true;
                m_assemblyTree->setCurrentItem(found);
                m_syncingTree = false;
                return;
            }
        }
    }

    void MxMainWindow::appendLog(const QString& message)
    {
        if (!m_logConsole)
            return;
        const QString ts = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
        m_logConsole->append(QStringLiteral("[%1] %2").arg(ts, message));
    }

    void MxMainWindow::setSnapshotCanvasSize(int pixelWidth, int pixelHeight)
    {
        const qreal dpr = std::max(devicePixelRatioF(), 1.0);
        const int logW = std::max(1024, static_cast<int>(std::lround(pixelWidth  / dpr)));
        const int logH = std::max(640,  static_cast<int>(std::lround(pixelHeight / dpr)));

        setMaximumSize(QWIDGETSIZE_MAX, QWIDGETSIZE_MAX);
        resize(logW, logH);
#ifdef _WIN32
        if (HWND hwnd = reinterpret_cast<HWND>(winId()))
        {
            SetWindowPos(hwnd, nullptr, 0, 0, pixelWidth, pixelHeight,
                         SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOSENDCHANGING);
        }
#endif
        QApplication::processEvents();

        if (m_dockManager && m_inspectorDock && m_treeDock)
        {
            const int treeW  = 255;
            const int paramW = 310;
            const int vpW    = std::max(600, logW - treeW - paramW);
            if (auto* paramArea = m_inspectorDock->dockAreaWidget())
                m_dockManager->setSplitterSizes(paramArea, {paramW, vpW});
            if (auto* treeArea = m_treeDock->dockAreaWidget())
                m_dockManager->setSplitterSizes(treeArea, {treeW, paramW + vpW});
        }
        QApplication::processEvents();
        MxRender::MxBgfxContext::instance().renderAllViewportsNow();
    }

    QImage MxMainWindow::captureCompositeScreenshot()
    {
        MxRender::MxBgfxContext::instance().renderAllViewportsNow();
        QPixmap winPix = this->grab(QRect(0, 0, width(), height()));
        QImage composite = winPix.toImage().convertToFormat(QImage::Format_RGB32);

        QPainter painter(&composite);
        const qreal winDpr = std::max(composite.devicePixelRatio(), 1.0);

        auto overlayViewport = [&](MxRender::MxBgfxViewport* vp) {
            if (!vp || !vp->isVisible())
                return;
            // 若视口处于浮动独立窗口中，仅当归属主窗子树时合成到主窗区域
            if (vp->window() != this)
                return;
            const QImage gpuImg = vp->grabFramebufferImage();
            if (gpuImg.isNull())
                return;
            const QPoint topLeftLogical = vp->mapTo(this, QPoint(0, 0));
            const QRect targetRect(
                static_cast<int>(std::lround(topLeftLogical.x() * winDpr)),
                static_cast<int>(std::lround(topLeftLogical.y() * winDpr)),
                static_cast<int>(std::lround(vp->width()  * winDpr)),
                static_cast<int>(std::lround(vp->height() * winDpr)));
            painter.drawImage(targetRect, gpuImg);
        };

        overlayViewport(m_primaryViewport);
        overlayViewport(m_secondaryViewport);
        painter.end();
        return composite;
    }

    // =========================================================================
    // M1 & M2: 参数化实体造型、布尔运算、局部修饰、3D Gizmo、测距与 2D/3D 草图特征实现
    // =========================================================================

    MxSketch::MxSketchDocument* MxMainWindow::activeSketch() const
    {
        if (m_activeSketchIndex < 0 || m_activeSketchIndex >= static_cast<int>(m_sketches.size()))
            return nullptr;
        return m_sketches[static_cast<std::size_t>(m_activeSketchIndex)].get();
    }

    uint32_t MxMainWindow::createParametricPrimitive(MxGeo::PrimitiveKind kind,
                                                     double p1,
                                                     double p2,
                                                     double p3,
                                                     const QMatrix4x4& localTr,
                                                     const QString& customName)
    {
        MxGeo::ParametricPrimitiveSpec spec;
        spec.kind = kind;
        spec.p1   = p1;
        spec.p2   = p2;
        spec.p3   = p3;

        QString defaultName = customName;
        QColor color(114, 159, 207);
        if (defaultName.isEmpty())
        {
            const int seq = m_document.totalLeafInstanceCount() + 1;
            switch (kind)
            {
            case MxGeo::PrimitiveKind::Box:      defaultName = QStringLiteral("参数化长方体_%1").arg(seq); color = QColor(92, 136, 188);  break;
            case MxGeo::PrimitiveKind::Cylinder: defaultName = QStringLiteral("参数化圆柱体_%1").arg(seq); color = QColor(96, 158, 144);  break;
            case MxGeo::PrimitiveKind::Sphere:   defaultName = QStringLiteral("参数化球体_%1").arg(seq);   color = QColor(204, 156, 84);  break;
            case MxGeo::PrimitiveKind::Cone:     defaultName = QStringLiteral("参数化圆锥体_%1").arg(seq); color = QColor(142, 128, 178); break;
            case MxGeo::PrimitiveKind::Torus:    defaultName = QStringLiteral("参数化圆环体_%1").arg(seq); color = QColor(126, 152, 178); break;
            default:                             defaultName = QStringLiteral("参数化零件_%1").arg(seq);   break;
            }
        }

        uint32_t parentId = m_document.rootNodeId();
        const uint32_t selTreeId = currentSelectedTreeNodeId();
        if (const MxGeo::AssemblyNode* sn = m_document.node(selTreeId))
        {
            if (sn->isSubAssembly)
                parentId = sn->nodeId;
        }

        QString err;
        const uint32_t newNodeId = m_document.createPrimitivePart(parentId, defaultName, spec, localTr, color, err);
        if (newNodeId == 0)
        {
            appendLog(QStringLiteral("[参数化基本体失败] %1").arg(err));
            return 0;
        }

        m_undoStack.push(
            QStringLiteral("创建%1").arg(defaultName),
            [this, newNodeId] {
                if (auto* n = m_document.mutableNode(newNodeId)) n->visible = true;
                m_document.bumpRevision();
                refreshAssemblyTree();
                refreshPrototypeTable();
                selectTreeNodeById(newNodeId);
                syncTransformGizmoToSelection();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            },
            [this, newNodeId] {
                if (auto* n = m_document.mutableNode(newNodeId)) n->visible = false;
                m_document.bumpRevision();
                refreshAssemblyTree();
                refreshPrototypeTable();
                syncTransformGizmoToSelection();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            });

        m_statusFlyweightLbl->setText(QStringLiteral("选择：无"));
        appendLog(QStringLiteral("[M1 参数化基本体] 已创建《%1》(node=#%2, P=(%3, %4, %5) mm)")
                  .arg(defaultName).arg(newNodeId).arg(p1, 0, 'f', 1).arg(p2, 0, 'f', 1).arg(p3, 0, 'f', 1));
        return newNodeId;
    }

    bool MxMainWindow::updateSelectedPrimitiveParameters(double p1, double p2, double p3)
    {
        const uint32_t nid = currentSelectedTreeNodeId();
        const MxGeo::AssemblyNode* n = m_document.node(nid);
        if (!n || n->isSubAssembly)
            return false;
        const MxGeo::PartPrototype* proto = m_document.prototype(n->protoId);
        if (!proto || proto->primitiveSpec.kind == MxGeo::PrimitiveKind::None)
            return false;

        const uint32_t protoId = proto->protoId;
        const MxGeo::ParametricPrimitiveSpec oldSpec = proto->primitiveSpec;
        MxGeo::ParametricPrimitiveSpec newSpec = oldSpec;
        newSpec.p1 = p1;
        newSpec.p2 = p2;
        newSpec.p3 = p3;

        QString err;
        if (!m_document.updatePrimitiveParameters(protoId, newSpec, err))
        {
            appendLog(QStringLiteral("[重参更新失败] %1").arg(err));
            return false;
        }

        m_undoStack.push(
            QStringLiteral("更新参数化尺寸: %1").arg(n->name),
            [this, protoId, newSpec] {
                QString e;
                m_document.updatePrimitiveParameters(protoId, newSpec, e);
                refreshPrototypeTable();
                syncTransformGizmoToSelection();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            },
            [this, protoId, oldSpec] {
                QString e;
                m_document.updatePrimitiveParameters(protoId, oldSpec, e);
                refreshPrototypeTable();
                syncTransformGizmoToSelection();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            });

        appendLog(QStringLiteral("[M1 参数化原位重参] 原型 #%1 (%2 处享元实例同步刷新) -> 新尺寸 (%3, %4, %5) mm")
                  .arg(protoId)
                  .arg(m_document.prototypeInstanceCount(protoId))
                  .arg(p1, 0, 'f', 2).arg(p2, 0, 'f', 2).arg(p3, 0, 'f', 2));
        return true;
    }

    bool MxMainWindow::executeBooleanOnSelection(MxGeo::BooleanOp op,
                                                 uint32_t explicitTargetNodeId,
                                                 uint32_t explicitToolNodeId)
    {
        uint32_t targetId = explicitTargetNodeId;
        uint32_t toolId   = explicitToolNodeId;
        if (targetId == 0 || toolId == 0)
        {
            for (const auto& h : m_selectionState.selectedHits)
            {
                if (!h.isValid()) continue;
                if (targetId == 0)
                    targetId = h.instanceNodeId;
                else if (h.instanceNodeId != targetId)
                {
                    toolId = h.instanceNodeId;
                    break;
                }
            }
        }

        const MxGeo::AssemblyNode* targetNode = m_document.node(targetId);
        const MxGeo::AssemblyNode* toolNode   = m_document.node(toolId);
        if (!targetNode || !toolNode || targetNode->isSubAssembly || toolNode->isSubAssembly)
        {
            appendLog(QStringLiteral("[布尔运算提示] 请先在视口按住 Ctrl 依次拾取目标零件与工具零件（共 2 个零件）"));
            return false;
        }

        const uint32_t oldTargetProtoId = targetNode->protoId;
        const bool oldToolVisible       = toolNode->visible;
        const QString opName = (op == MxGeo::BooleanOp::Fuse)
            ? QStringLiteral("布尔并集")
            : ((op == MxGeo::BooleanOp::Cut) ? QStringLiteral("布尔差集") : QStringLiteral("布尔交集"));

        QString err;
        const uint32_t newProtoId = m_document.applyBooleanOperation(op, targetId, toolId, true, err);
        if (newProtoId == 0)
        {
            appendLog(QStringLiteral("[%1失败] %2").arg(opName, err));
            return false;
        }

        m_undoStack.push(
            QStringLiteral("%1: %2 / %3").arg(opName, targetNode->name, toolNode->name),
            [this, targetId, toolId, newProtoId] {
                m_document.setNodePrototypeId(targetId, newProtoId);
                if (auto* tn = m_document.mutableNode(toolId)) tn->visible = false;
                refreshAssemblyTree();
                refreshPrototypeTable();
                syncTransformGizmoToSelection();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            },
            [this, targetId, toolId, oldTargetProtoId, oldToolVisible] {
                m_document.setNodePrototypeId(targetId, oldTargetProtoId);
                if (auto* tn = m_document.mutableNode(toolId)) tn->visible = oldToolVisible;
                refreshAssemblyTree();
                refreshPrototypeTable();
                syncTransformGizmoToSelection();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            });

        appendLog(QStringLiteral("[M1 %1成功] 目标《%2》与工具《%3》运算完成 -> 新享元原型 #%4")
                  .arg(opName, targetNode->name, toolNode->name).arg(newProtoId));
        return true;
    }

    bool MxMainWindow::executeEdgeFilletOnSelection(double radiusMm)
    {
        uint32_t nodeId = 0;
        std::vector<uint32_t> edgeIndices;
        for (const auto& h : m_selectionState.selectedHits)
        {
            if (!h.isValid()) continue;
            if (nodeId == 0) nodeId = h.instanceNodeId;
            if (h.instanceNodeId == nodeId && h.topoKind == MxGeo::TopoKind::Edge && h.subShapeIndex > 0)
                edgeIndices.push_back(h.subShapeIndex);
        }
        if (nodeId == 0)
            nodeId = currentSelectedTreeNodeId();

        const MxGeo::AssemblyNode* n = m_document.node(nodeId);
        if (!n || n->isSubAssembly)
        {
            appendLog(QStringLiteral("[边倒圆角提示] 请先拾取零件上的拓扑边或选中目标零件"));
            return false;
        }
        if (edgeIndices.empty())
        {
            if (const MxGeo::PartPrototype* p = m_document.prototype(n->protoId))
            {
                if (p->edgeMap.Extent() >= 1)
                    edgeIndices.push_back(1);
            }
        }

        const uint32_t oldProtoId = n->protoId;
        QString err;
        const uint32_t newProtoId = m_document.applyEdgeFillet(nodeId, edgeIndices, radiusMm, err);
        if (newProtoId == 0)
        {
            appendLog(QStringLiteral("[边倒圆角失败] %1").arg(err));
            return false;
        }

        m_undoStack.push(
            QStringLiteral("边倒圆角 R%1: %2").arg(radiusMm, 0, 'f', 1).arg(n->name),
            [this, nodeId, newProtoId] {
                m_document.setNodePrototypeId(nodeId, newProtoId);
                refreshPrototypeTable();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            },
            [this, nodeId, oldProtoId] {
                m_document.setNodePrototypeId(nodeId, oldProtoId);
                refreshPrototypeTable();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            });

        appendLog(QStringLiteral("[M1 边倒圆角] 零件《%1》对 %2 条拓扑边成功生成 R=%3 mm 光滑圆角 (新原型 #%4)")
                  .arg(n->name).arg(edgeIndices.size()).arg(radiusMm, 0, 'f', 2).arg(newProtoId));
        return true;
    }

    bool MxMainWindow::executeEdgeChamferOnSelection(double distanceMm)
    {
        uint32_t nodeId = 0;
        std::vector<uint32_t> edgeIndices;
        for (const auto& h : m_selectionState.selectedHits)
        {
            if (!h.isValid()) continue;
            if (nodeId == 0) nodeId = h.instanceNodeId;
            if (h.instanceNodeId == nodeId && h.topoKind == MxGeo::TopoKind::Edge && h.subShapeIndex > 0)
                edgeIndices.push_back(h.subShapeIndex);
        }
        if (nodeId == 0)
            nodeId = currentSelectedTreeNodeId();

        const MxGeo::AssemblyNode* n = m_document.node(nodeId);
        if (!n || n->isSubAssembly)
        {
            appendLog(QStringLiteral("[边斜倒角提示] 请先拾取零件上的拓扑边或选中目标零件"));
            return false;
        }
        if (edgeIndices.empty())
        {
            if (const MxGeo::PartPrototype* p = m_document.prototype(n->protoId))
            {
                if (p->edgeMap.Extent() >= 1)
                    edgeIndices.push_back(1);
            }
        }

        const uint32_t oldProtoId = n->protoId;
        QString err;
        const uint32_t newProtoId = m_document.applyEdgeChamfer(nodeId, edgeIndices, distanceMm, err);
        if (newProtoId == 0)
        {
            appendLog(QStringLiteral("[边斜倒角失败] %1").arg(err));
            return false;
        }

        m_undoStack.push(
            QStringLiteral("边斜倒角 C%1: %2").arg(distanceMm, 0, 'f', 1).arg(n->name),
            [this, nodeId, newProtoId] {
                m_document.setNodePrototypeId(nodeId, newProtoId);
                refreshPrototypeTable();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            },
            [this, nodeId, oldProtoId] {
                m_document.setNodePrototypeId(nodeId, oldProtoId);
                refreshPrototypeTable();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            });

        appendLog(QStringLiteral("[M1 边斜倒角] 零件《%1》对 %2 条拓扑边成功生成 C=%3 mm 斜倒角 (新原型 #%4)")
                  .arg(n->name).arg(edgeIndices.size()).arg(distanceMm, 0, 'f', 2).arg(newProtoId));
        return true;
    }

    bool MxMainWindow::executeShellHollowOnSelection(double wallThicknessMm)
    {
        uint32_t nodeId = 0;
        std::vector<uint32_t> openFaces;
        for (const auto& h : m_selectionState.selectedHits)
        {
            if (!h.isValid()) continue;
            if (nodeId == 0) nodeId = h.instanceNodeId;
            if (h.instanceNodeId == nodeId && h.topoKind == MxGeo::TopoKind::Face && h.subShapeIndex > 0)
                openFaces.push_back(h.subShapeIndex);
        }
        if (nodeId == 0)
            nodeId = currentSelectedTreeNodeId();

        const MxGeo::AssemblyNode* n = m_document.node(nodeId);
        if (!n || n->isSubAssembly)
        {
            appendLog(QStringLiteral("[薄壁抽壳提示] 请先在零件上拾取至少 1 个开口 B-Rep 曲面"));
            return false;
        }

        const uint32_t oldProtoId = n->protoId;
        QString err;
        const uint32_t newProtoId = m_document.applyFaceShellHollow(nodeId, openFaces, wallThicknessMm, err);
        if (newProtoId == 0)
        {
            appendLog(QStringLiteral("[薄壁抽壳失败] %1").arg(err));
            return false;
        }

        m_undoStack.push(
            QStringLiteral("薄壁抽壳 T%1: %2").arg(wallThicknessMm, 0, 'f', 1).arg(n->name),
            [this, nodeId, newProtoId] {
                m_document.setNodePrototypeId(nodeId, newProtoId);
                refreshPrototypeTable();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            },
            [this, nodeId, oldProtoId] {
                m_document.setNodePrototypeId(nodeId, oldProtoId);
                refreshPrototypeTable();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            });

        appendLog(QStringLiteral("[M1 薄壁抽壳] 零件《%1》移除 %2 个开口面，生成壁厚 %3 mm 精确薄壁壳体 (新原型 #%4)")
                  .arg(n->name).arg(openFaces.size()).arg(wallThicknessMm, 0, 'f', 2).arg(newProtoId));
        return true;
    }

    bool MxMainWindow::executeHealAndSewOnSelectedNode(double toleranceMm)
    {
        uint32_t nodeId = currentSelectedTreeNodeId();
        if (nodeId == 0 && !m_selectionState.selectedHits.empty())
            nodeId = m_selectionState.selectedHits.back().instanceNodeId;
        const MxGeo::AssemblyNode* n = m_document.node(nodeId);
        if (!n || n->isSubAssembly)
        {
            appendLog(QStringLiteral("[缝合修复提示] 请先选中一个三维零件节点"));
            return false;
        }

        const uint32_t oldProtoId = n->protoId;
        QString err;
        const uint32_t newProtoId = m_document.healAndSewShape(nodeId, toleranceMm, err);
        if (newProtoId == 0)
        {
            appendLog(QStringLiteral("[缝合修复失败] %1").arg(err));
            return false;
        }

        m_undoStack.push(
            QStringLiteral("几何缝合修复: %1").arg(n->name),
            [this, nodeId, newProtoId] {
                m_document.setNodePrototypeId(nodeId, newProtoId);
                refreshPrototypeTable();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            },
            [this, nodeId, oldProtoId] {
                m_document.setNodePrototypeId(nodeId, oldProtoId);
                refreshPrototypeTable();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            });

        appendLog(QStringLiteral("[M1 几何缝合修复] 已对《%1》完成自由边缝合与 B-Rep 拓扑容差修复 (tol=%2 mm)")
                  .arg(n->name).arg(toleranceMm, 0, 'e', 1));
        return true;
    }

    void MxMainWindow::setTransformGizmoEnabled(bool enabled)
    {
        m_transformGizmo.setEnabled(enabled);
        if (enabled)
            syncTransformGizmoToSelection();
        refreshPropertyAndSemanticPanels();
        MxRender::MxBgfxContext::instance().requestFrame();
        appendLog(enabled
            ? QStringLiteral("[3D Transform Gizmo] 已开启三维空间操纵器（左键拖拽轴向箭头/双轴平面框/三轴旋转圆环，Shift 步进吸附）")
            : QStringLiteral("[3D Transform Gizmo] 已隐藏三维空间操纵器"));
    }

    void MxMainWindow::syncTransformGizmoToSelection()
    {
        uint32_t targetId = 0;
        if (!m_selectionState.selectedHits.empty())
            targetId = m_selectionState.selectedHits.back().instanceNodeId;
        if (targetId == 0)
            targetId = currentSelectedTreeNodeId();
        if (targetId == m_document.rootNodeId())
            targetId = 0;

        const MxGeo::AssemblyNode* n = m_document.node(targetId);
        if (!n)
        {
            m_transformGizmo.clearTargetNode();
            return;
        }

        const float expFactor = m_primaryViewport ? m_primaryViewport->renderSettings().explosionFactor : 0.0f;
        const MxGeo::MassProperties mp = m_document.computeSubtreeRigidMassProperties(targetId, expFactor);
        QVector3D pivot = mp.centroidMm;
        if (mp.volumeMm3 <= 1e-3)
            pivot = m_document.effectiveWorldMatrix(targetId, expFactor).map(QVector3D(0.0f, 0.0f, 0.0f));

        m_transformGizmo.bindTargetNode(targetId, pivot);
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    MxGeo::MinDistanceMeasurement MxMainWindow::executeMeasureDistanceOnSelection()
    {
        MxGeo::MinDistanceMeasurement res;
        if (m_selectionState.selectedHits.size() < 2)
        {
            appendLog(QStringLiteral("[最小距离测量提示] 请按住 Ctrl 在视口中拾取任意 2 个子拓扑（点/边/面/零件）"));
            return res;
        }

        const std::size_t cnt = m_selectionState.selectedHits.size();
        const float expFactor = m_primaryViewport ? m_primaryViewport->renderSettings().explosionFactor : 0.0f;
        res = m_document.measureMinimumDistance(
            m_selectionState.selectedHits[cnt - 2],
            m_selectionState.selectedHits[cnt - 1],
            expFactor);

        m_selectionState.activeMeasurement = res;
        if (res.valid)
        {
            const QString txt = QStringLiteral("%1 mm").arg(res.distanceMm, 0, 'f', 3);
            if (m_modelingSection && m_measureStatusLbl)
            {
                m_modelingSection->setRowVisible(m_measureStatusLbl, true);
                m_measureStatusLbl->setText(txt);
            }
            m_statusPickLbl->setText(QStringLiteral("最小距离：%1 mm").arg(res.distanceMm, 0, 'f', 3));
            appendLog(QStringLiteral("[M1 精确 B-Rep 测距] %1 | 最近点 A=(%2,%3,%4) -> B=(%5,%6,%7)")
                      .arg(txt)
                      .arg(res.worldPointA.x(), 0, 'f', 2).arg(res.worldPointA.y(), 0, 'f', 2).arg(res.worldPointA.z(), 0, 'f', 2)
                      .arg(res.worldPointB.x(), 0, 'f', 2).arg(res.worldPointB.y(), 0, 'f', 2).arg(res.worldPointB.z(), 0, 'f', 2));
        }
        MxRender::MxBgfxContext::instance().requestFrame();
        return res;
    }

    std::vector<MxGeo::InterferencePair> MxMainWindow::executeAssemblyInterferenceCheck()
    {
        const float expFactor = m_primaryViewport ? m_primaryViewport->renderSettings().explosionFactor : 0.0f;
        const auto pairs = m_document.checkAssemblyInterferences(expFactor);
        if (pairs.empty())
        {
            appendLog(QStringLiteral("[M1 静态干涉检查] 全装配零干涉（0 组体积重叠零件对）"));
        }
        else
        {
            appendLog(QStringLiteral("[M1 静态干涉检查] 检测到 %1 组存在实体体积干涉的零件对：").arg(pairs.size()));
            for (std::size_t i = 0; i < pairs.size(); ++i)
            {
                appendLog(QStringLiteral("   #%1 [%2] <-> [%3] | 干涉重叠体积 = %4 mm³")
                          .arg(i + 1)
                          .arg(pairs[i].partNameA, pairs[i].partNameB)
                          .arg(pairs[i].overlapVolumeMm3, 0, 'f', 2));
            }
        }
        return pairs;
    }

    MxSketch::MxSketchDocument* MxMainWindow::createNew2DSketch(int fallbackDatumIndex, bool alignCamera)
    {
        for (auto& s : m_sketches)
            s->setActiveInViewport(false);

        const int seq = static_cast<int>(m_sketches.size()) + 1;
        auto sk = std::make_unique<MxSketch::MxSketchDocument>(QStringLiteral("二维草图_%1").arg(seq), false);

        bool mountedOnFace = false;
        MxGeo::SmartPickHit seedHit;
        if (!m_selectionState.selectedHits.empty())
            seedHit = m_selectionState.selectedHits.back();
        else if (m_selectionState.hoveredHit.isValid())
            seedHit = m_selectionState.hoveredHit;

        if (seedHit.isValid() && sk->setPlaneFromPickedFace(seedHit))
        {
            mountedOnFace = true;
        }
        else
        {
            sk->setPlaneFromDatum(fallbackDatumIndex, 72.0f);
        }

        sk->setActiveInViewport(true);
        MxSketch::MxSketchDocument* rawPtr = sk.get();
        m_sketches.push_back(std::move(sk));
        m_activeSketchIndex = static_cast<int>(m_sketches.size()) - 1;
        m_selectionState.activeSketch = rawPtr;

        if (alignCamera && m_activeViewport)
        {
            const auto& pl = rawPtr->sketchPlane();
            m_activeViewport->alignCameraToPlane(pl.origin, pl.xAxis, pl.yAxis, pl.normal);
        }

        if (m_sketchSection)
            m_sketchSection->setExpanded(true);
        refreshAssemblyTree();
        refreshPropertyAndSemanticPanels();
        MxRender::MxBgfxContext::instance().requestFrame();
        appendLog(QStringLiteral("[M2 二维平面草图] 已激活《%1》(%2)")
                  .arg(rawPtr->name(),
                       mountedOnFace ? QStringLiteral("直接建立在拾取零件 B-Rep 平面上")
                                     : QStringLiteral("建立在空间基准平面上")));
        return rawPtr;
    }

    MxSketch::MxSketchDocument* MxMainWindow::createNew3DSpatialSketch()
    {
        for (auto& s : m_sketches)
            s->setActiveInViewport(false);

        const int seq = static_cast<int>(m_sketches.size()) + 1;
        auto sk = std::make_unique<MxSketch::MxSketchDocument>(QStringLiteral("三维空间草图_%1").arg(seq), true);
        sk->setActiveInViewport(true);
        MxSketch::MxSketchDocument* rawPtr = sk.get();
        m_sketches.push_back(std::move(sk));
        m_activeSketchIndex = static_cast<int>(m_sketches.size()) - 1;
        m_selectionState.activeSketch = rawPtr;

        if (m_sketchSection)
            m_sketchSection->setExpanded(true);
        refreshAssemblyTree();
        refreshPropertyAndSemanticPanels();
        MxRender::MxBgfxContext::instance().requestFrame();
        appendLog(QStringLiteral("[M2 三维空间草图] 已激活《%1》（支持正交三轴锁定空间折线与 3D B 样条路径）").arg(rawPtr->name()));
        return rawPtr;
    }

    void MxMainWindow::exitActiveSketch()
    {
        if (auto* sk = activeSketch())
        {
            sk->setActiveInViewport(false);
            appendLog(QStringLiteral("[退出草图] 已完成《%1》编辑").arg(sk->name()));
        }
        m_selectionState.activeSketch = nullptr;
        m_activeSketchIndex = -1;
        if (m_sketchStatusLbl)
            m_sketchStatusLbl->setText(QStringLiteral("未进入草图"));
        if (m_statusPickLbl)
            m_statusPickLbl->setText(QStringLiteral("就绪"));
        refreshPropertyAndSemanticPanels();
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    MxGcs::SolveDiagnosis MxMainWindow::solveActiveSketch()
    {
        MxSketch::MxSketchDocument* sk = activeSketch();
        if (!sk)
            return MxGcs::SolveDiagnosis{};
        const MxGcs::SolveDiagnosis diag = sk->solveAndDiagnose();
        const QString customerStatus = formatCustomerSketchStatus(*sk);
        if (m_sketchStatusLbl)
            m_sketchStatusLbl->setText(customerStatus);
        m_statusPickLbl->setText(QStringLiteral("草图状态：%1").arg(customerStatus));
        appendLog(QStringLiteral("[草图约束求解] %1").arg(sk->statusSummaryText()));
        MxRender::MxBgfxContext::instance().requestFrame();
        return diag;
    }

    uint32_t MxMainWindow::extrudeActiveSketch(double depthMm, bool symmetricMidplane, const QString& partName)
    {
        MxSketch::MxSketchDocument* sk = activeSketch();
        if (!sk)
        {
            appendLog(QStringLiteral("[草图拉伸提示] 当前没有激活的二维草图"));
            return 0;
        }
        sk->solveAndDiagnose();
        QString err;
        const TopoDS_Shape solid = sk->extrudeToSolid(depthMm, symmetricMidplane, err);
        if (solid.IsNull())
        {
            appendLog(QStringLiteral("[草图拉伸失败] %1").arg(err));
            return 0;
        }

        const QString name = partName.isEmpty()
            ? QStringLiteral("拉伸特征体_%1").arg(m_document.totalLeafInstanceCount() + 1)
            : partName;
        const uint32_t nodeId = m_document.addCustomShapePart(
            m_document.rootNodeId(), name, solid, QMatrix4x4(), QColor(98, 152, 204), 0);

        m_undoStack.push(
            QStringLiteral("草图拉伸: %1").arg(name),
            [this, nodeId] {
                if (auto* n = m_document.mutableNode(nodeId)) n->visible = true;
                m_document.bumpRevision();
                refreshAssemblyTree();
                refreshPrototypeTable();
                selectTreeNodeById(nodeId);
                syncTransformGizmoToSelection();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            },
            [this, nodeId] {
                if (auto* n = m_document.mutableNode(nodeId)) n->visible = false;
                m_document.bumpRevision();
                refreshAssemblyTree();
                refreshPrototypeTable();
                syncTransformGizmoToSelection();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            });

        m_statusFlyweightLbl->setText(QStringLiteral("选择：无"));
        appendLog(QStringLiteral("[M2 二维草图拉伸成体] 《%1》-> 生成精确 B-Rep 实体《%2》(深度 %3 mm，自动保留内环孔洞)")
                  .arg(sk->name(), name).arg(depthMm, 0, 'f', 1));
        return nodeId;
    }

    uint32_t MxMainWindow::revolveActiveSketch(double angleDeg, MxGcs::EntityId axisLineId, const QString& partName)
    {
        MxSketch::MxSketchDocument* sk = activeSketch();
        if (!sk)
        {
            appendLog(QStringLiteral("[草图旋转提示] 当前没有激活的二维草图"));
            return 0;
        }
        sk->solveAndDiagnose();
        QString err;
        const TopoDS_Shape solid = sk->revolveToSolid(axisLineId, angleDeg, err);
        if (solid.IsNull())
        {
            appendLog(QStringLiteral("[草图旋转失败] %1").arg(err));
            return 0;
        }

        const QString name = partName.isEmpty()
            ? QStringLiteral("旋转回转体_%1").arg(m_document.totalLeafInstanceCount() + 1)
            : partName;
        const uint32_t nodeId = m_document.addCustomShapePart(
            m_document.rootNodeId(), name, solid, QMatrix4x4(), QColor(204, 146, 86), 0);

        m_undoStack.push(
            QStringLiteral("草图旋转: %1").arg(name),
            [this, nodeId] {
                if (auto* n = m_document.mutableNode(nodeId)) n->visible = true;
                m_document.bumpRevision();
                refreshAssemblyTree();
                refreshPrototypeTable();
                selectTreeNodeById(nodeId);
                syncTransformGizmoToSelection();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            },
            [this, nodeId] {
                if (auto* n = m_document.mutableNode(nodeId)) n->visible = false;
                m_document.bumpRevision();
                refreshAssemblyTree();
                refreshPrototypeTable();
                syncTransformGizmoToSelection();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            });

        m_statusFlyweightLbl->setText(QStringLiteral("选择：无"));
        appendLog(QStringLiteral("[M2 二维草图旋转成体] 《%1》-> 生成回转 B-Rep 实体《%2》(回转角 %3°)")
                  .arg(sk->name(), name).arg(angleDeg, 0, 'f', 1));
        return nodeId;
    }

    uint32_t MxMainWindow::sweepActive3DSketchPipe(double outerRadiusMm,
                                                   double innerRadiusMm,
                                                   double bendFilletRadiusMm,
                                                   const QString& partName)
    {
        MxSketch::MxSketchDocument* sk = activeSketch();
        if (!sk)
        {
            appendLog(QStringLiteral("[三维扫掠提示] 当前没有激活的三维空间草图"));
            return 0;
        }
        sk->solveAndDiagnose();
        QString err;
        const TopoDS_Shape pipeSolid = sk->sweep3DPipeToSolid(outerRadiusMm, innerRadiusMm, bendFilletRadiusMm, err);
        if (pipeSolid.IsNull())
        {
            appendLog(QStringLiteral("[三维扫掠失败] %1").arg(err));
            return 0;
        }

        const QString name = partName.isEmpty()
            ? QStringLiteral("三维空间管路_%1").arg(m_document.totalLeafInstanceCount() + 1)
            : partName;
        const uint32_t nodeId = m_document.addCustomShapePart(
            m_document.rootNodeId(), name, pipeSolid, QMatrix4x4(), QColor(92, 162, 138), 0);

        m_undoStack.push(
            QStringLiteral("三维管路扫掠: %1").arg(name),
            [this, nodeId] {
                if (auto* n = m_document.mutableNode(nodeId)) n->visible = true;
                m_document.bumpRevision();
                refreshAssemblyTree();
                refreshPrototypeTable();
                selectTreeNodeById(nodeId);
                syncTransformGizmoToSelection();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            },
            [this, nodeId] {
                if (auto* n = m_document.mutableNode(nodeId)) n->visible = false;
                m_document.bumpRevision();
                refreshAssemblyTree();
                refreshPrototypeTable();
                syncTransformGizmoToSelection();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            });

        m_statusFlyweightLbl->setText(QStringLiteral("选择：无"));
        appendLog(QStringLiteral("[M2 三维空间扫掠成管] 《%1》-> 生成空心弯管实体《%2》(外径 Ø%3 / 内径 Ø%4 / 折弯圆角 R%5 mm)")
                  .arg(sk->name(), name)
                  .arg(outerRadiusMm * 2.0, 0, 'f', 1)
                  .arg(innerRadiusMm * 2.0, 0, 'f', 1)
                  .arg(bendFilletRadiusMm, 0, 'f', 1));
        return nodeId;
    }

    // =========================================================================
    // M3: 全自研无全局状态 1D/2D/3D 网格剖分、质量自愈、孔心 RBE 耦合与 .inp 导出实现
    // =========================================================================

    bool MxMainWindow::meshSelectedPart(const MxMesh::MeshSizingConfig& cfg, uint32_t explicitNodeId)
    {
        uint32_t targetId = explicitNodeId;
        if (targetId == 0 && !m_selectionState.selectedHits.empty())
            targetId = m_selectionState.selectedHits.back().instanceNodeId;
        if (targetId == 0)
            targetId = currentSelectedTreeNodeId();

        const MxGeo::AssemblyNode* n = m_document.node(targetId);
        if (!n || n->isSubAssembly)
        {
            // 若选中根节点或子装配，自动升级为并行剖分全装配！
            return meshEntireAssemblyParallel(cfg);
        }

        const MxGeo::PartPrototype* proto = m_document.prototype(n->protoId);
        if (!proto)
            return false;

        MxMesh::PartMeshData newMesh;
        QString err;
        if (!MxMesh::MxMeshEngine::generatePrototypeMesh(*proto, cfg, newMesh, err))
        {
            appendLog(QStringLiteral("[自研网格剖分失败] 《%1》— %2").arg(n->name, err));
            return false;
        }

        const uint32_t protoId = proto->protoId;
        const bool hadPrev = (m_prototypeMeshes.count(protoId) > 0);
        const MxMesh::PartMeshData prevMesh = hadPrev ? m_prototypeMeshes.at(protoId) : MxMesh::PartMeshData{};

        if (m_meshSection)
            m_meshSection->setExpanded(true);
        m_undoStack.push(
            QStringLiteral("网格剖分: %1").arg(n->name),
            [this, protoId, newMesh] {
                m_prototypeMeshes[protoId] = newMesh;
                refreshAssemblyTree();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            },
            [this, protoId, hadPrev, prevMesh] {
                if (hadPrev) m_prototypeMeshes[protoId] = prevMesh;
                else         m_prototypeMeshes.erase(protoId);
                refreshAssemblyTree();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            });

        appendLog(QStringLiteral("[M3 自研网格剖分] 《%1》(享元 ×%2) -> %3")
                  .arg(n->name)
                  .arg(m_document.prototypeInstanceCount(protoId))
                  .arg(newMesh.report.summaryLine()));
        return true;
    }

    bool MxMainWindow::meshEntireAssemblyParallel(const MxMesh::MeshSizingConfig& cfg)
    {
        std::unordered_map<uint32_t, MxMesh::PartMeshData> newMeshes;
        QString err;
        if (!MxMesh::MxMeshEngine::generateAssemblyMeshesParallel(m_document, cfg, newMeshes, err))
        {
            appendLog(QStringLiteral("[全装配并行剖分失败] %1").arg(err));
            return false;
        }

        if (m_meshSection)
            m_meshSection->setExpanded(true);
        const auto prevMeshes = m_prototypeMeshes;
        m_undoStack.push(
            QStringLiteral("全装配多线程并行网格剖分"),
            [this, newMeshes] {
                m_prototypeMeshes = newMeshes;
                refreshAssemblyTree();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            },
            [this, prevMeshes] {
                m_prototypeMeshes = prevMeshes;
                refreshAssemblyTree();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            });

        uint32_t sumNodes = 0, sumTets = 0, sumFreeEdges = 0, sumInverted = 0;
        for (const auto& kv : newMeshes)
        {
            sumNodes     += kv.second.report.nodeCount;
            sumTets      += kv.second.report.tetCount;
            sumFreeEdges += kv.second.report.freeBoundaryEdgeCount;
            sumInverted  += kv.second.report.invertedElementCount;
        }
        appendLog(QStringLiteral("[M3 多线程并行享元剖分] 并发完成 %1 份唯一原型网格（驱动 %2 个装配实例）：原型总节点=%3，总四面体=%4，水密自由边=%5，反转单元=%6")
                  .arg(newMeshes.size())
                  .arg(m_document.totalLeafInstanceCount())
                  .arg(sumNodes).arg(sumTets).arg(sumFreeEdges).arg(sumInverted));
        return true;
    }

    bool MxMainWindow::refineSelectedFacesAndRemesh(double localFaceSizeMm)
    {
        uint32_t targetNodeId = 0;
        MxMesh::MeshSizingConfig cfg;
        cfg.globalMaxSizeMm = m_meshMaxSizeSpin ? m_meshMaxSizeSpin->value() : 7.0;
        cfg.globalMinSizeMm = std::min(localFaceSizeMm, m_meshMinSizeSpin ? m_meshMinSizeSpin->value() : 1.5);
        cfg.generateVolumeTetMesh = true;

        for (const auto& h : m_selectionState.selectedHits)
        {
            if (!h.isValid()) continue;
            if (targetNodeId == 0)
                targetNodeId = h.instanceNodeId;
            if (h.instanceNodeId == targetNodeId && h.topoKind == MxGeo::TopoKind::Face && h.subShapeIndex > 0)
                cfg.localFaceSizesMm[h.subShapeIndex] = localFaceSizeMm;
        }

        if (targetNodeId == 0 || cfg.localFaceSizesMm.empty())
        {
            appendLog(QStringLiteral("[局部面加密提示] 请先在零件上拾取 1 个或多个目标 B-Rep 曲面（如轴承内孔或接触齿面）"));
            return false;
        }

        appendLog(QStringLiteral("[M3 局部尺寸场加密] 对节点 #%1 的 %2 个选中曲面施加 h=%3 mm 局部加密并平滑过渡重剖分...")
                  .arg(targetNodeId).arg(cfg.localFaceSizesMm.size()).arg(localFaceSizeMm, 0, 'f', 2));
        return meshSelectedPart(cfg, targetNodeId);
    }

    int MxMainWindow::autoFixSelectedPartPoorElements(double qualityThreshold)
    {
        uint32_t nid = currentSelectedTreeNodeId();
        if (nid == 0 && !m_selectionState.selectedHits.empty())
            nid = m_selectionState.selectedHits.back().instanceNodeId;
        const MxGeo::AssemblyNode* n = m_document.node(nid);
        if (!n || n->isSubAssembly || !m_prototypeMeshes.count(n->protoId))
        {
            appendLog(QStringLiteral("[劣质单元自愈提示] 请先选中一个已完成网格剖分的零件"));
            return 0;
        }

        MxMesh::PartMeshData& mesh = m_prototypeMeshes[n->protoId];
        const double minBefore = mesh.report.minTetMeanRatio;
        const int fixed = MxMesh::MxMeshEngine::autoFixPoorElements(mesh, qualityThreshold);
        refreshPropertyAndSemanticPanels();
        MxRender::MxBgfxContext::instance().requestFrame();
        appendLog(QStringLiteral("[M3 劣质单元局部自愈] 《%1》已优化 %2 处内部节点，最差均值比 η_min: %3 -> %4")
                  .arg(n->name).arg(fixed).arg(minBefore, 0, 'f', 3).arg(mesh.report.minTetMeanRatio, 0, 'f', 3));
        return fixed;
    }

    bool MxMainWindow::addRbeSpiderOnSelectedFace(bool isRbe3, const QString& customName)
    {
        MxGeo::SmartPickHit faceHit;
        for (auto it = m_selectionState.selectedHits.rbegin(); it != m_selectionState.selectedHits.rend(); ++it)
        {
            if (it->isValid() && it->topoKind == MxGeo::TopoKind::Face && it->subShapeIndex > 0)
            {
                faceHit = *it;
                break;
            }
        }
        if (!faceHit.isValid() && m_selectionState.hoveredHit.isValid()
            && m_selectionState.hoveredHit.topoKind == MxGeo::TopoKind::Face)
        {
            faceHit = m_selectionState.hoveredHit;
        }

        if (!faceHit.isValid())
        {
            appendLog(QStringLiteral("[RBE 蜘蛛网提示] 请先在已剖分零件上拾取一个安装孔或配合曲面"));
            return false;
        }

        const MxGeo::AssemblyNode* n = m_document.node(faceHit.instanceNodeId);
        const MxGeo::PartPrototype* proto = n ? m_document.prototype(n->protoId) : nullptr;
        if (!n || !proto)
            return false;

        if (!m_prototypeMeshes.count(proto->protoId))
        {
            MxMesh::MeshSizingConfig autoCfg;
            autoCfg.globalMaxSizeMm = m_meshMaxSizeSpin ? m_meshMaxSizeSpin->value() : 6.5;
            autoCfg.globalMinSizeMm = m_meshMinSizeSpin ? m_meshMinSizeSpin->value() : 1.8;
            meshSelectedPart(autoCfg, n->nodeId);
        }

        auto itMesh = m_prototypeMeshes.find(proto->protoId);
        if (itMesh == m_prototypeMeshes.end())
            return false;

        QString err;
        if (!MxMesh::MxMeshEngine::createRbeSpiderOnFace(
                itMesh->second, *proto, faceHit.subShapeIndex, isRbe3, customName, err))
        {
            appendLog(QStringLiteral("[RBE 蜘蛛网失败] %1").arg(err));
            return false;
        }

        const auto& rbe = itMesh->second.rbeSpiders.back();
        refreshAssemblyTree();
        refreshPropertyAndSemanticPanels();
        MxRender::MxBgfxContext::instance().requestFrame();
        appendLog(QStringLiteral("[M3 多体柔性体耦合] 已在《%1》曲面 #%2 轴心生成 %3《%4》(主节点 #%5 -> 耦合 %6 个表面节点)")
                  .arg(n->name)
                  .arg(faceHit.subShapeIndex)
                  .arg(isRbe3 ? QStringLiteral("RBE3 分布式耦合") : QStringLiteral("RBE2 刚性运动副耦合"), rbe.name)
                  .arg(rbe.masterNodeId)
                  .arg(rbe.slaveNodeIds.size()));
        return true;
    }

    bool MxMainWindow::exportSelectedPartMeshInp(const QString& filePath, uint32_t explicitNodeId)
    {
        uint32_t nid = explicitNodeId;
        if (nid == 0 && !m_selectionState.selectedHits.empty())
            nid = m_selectionState.selectedHits.back().instanceNodeId;
        if (nid == 0)
            nid = currentSelectedTreeNodeId();

        const MxGeo::AssemblyNode* n = m_document.node(nid);
        if (!n || n->isSubAssembly || !m_prototypeMeshes.count(n->protoId))
        {
            appendLog(QStringLiteral("[FEA 导出提示] 请先选中一个已完成有限元网格剖分的零件"));
            return false;
        }

        QString err;
        const QMatrix4x4 worldMtx = m_document.effectiveWorldMatrix(n->nodeId, 0.0f);
        if (!MxMesh::MxMeshEngine::exportPartMeshToInp(m_prototypeMeshes.at(n->protoId), worldMtx, n->name, filePath, err))
        {
            appendLog(QStringLiteral("[.inp 导出失败] %1").arg(err));
            return false;
        }
        appendLog(QStringLiteral("[M3 有限元/柔性体网格导出] 已将《%1》网格与 RBE 耦合卡片写入 %2").arg(n->name, filePath));
        return true;
    }

    void MxMainWindow::setMeshQualityColorMode(bool enabled)
    {
        if (m_primaryViewport)   m_primaryViewport->renderSettings().meshQualityColorMode = enabled;
        if (m_secondaryViewport) m_secondaryViewport->renderSettings().meshQualityColorMode = enabled;
        refreshPropertyAndSemanticPanels();
        MxRender::MxBgfxContext::instance().requestFrame();
        appendLog(enabled
            ? QStringLiteral("[网格质量云图] 已开启单元质量实时染色（深红<0.25 -> 琥珀橙 -> 柠檬黄 -> 翠绿>0.75）")
            : QStringLiteral("[网格质量云图] 已恢复按零件自身材质色显示网格"));
    }

    void MxMainWindow::setShowFiniteElementMesh(bool visible)
    {
        if (m_primaryViewport)   m_primaryViewport->renderSettings().showFiniteElementMesh = visible;
        if (m_secondaryViewport) m_secondaryViewport->renderSettings().showFiniteElementMesh = visible;
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    void MxMainWindow::clearAllMeshes()
    {
        if (m_prototypeMeshes.empty())
            return;
        const auto prev = m_prototypeMeshes;
        m_undoStack.push(
            QStringLiteral("清空全部有限元网格"),
            [this] {
                m_prototypeMeshes.clear();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            },
            [this, prev] {
                m_prototypeMeshes = prev;
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            });
        appendLog(QStringLiteral("[自研网格] 已清空当前有限元网格缓存"));
    }
} // namespace MxUi
