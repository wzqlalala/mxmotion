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

#include "GeometryWorkbench/MxComponentPlacement.h"
#include "Foundation/MxDomesticCompliance.h"
#include "Foundation/MxLicenseManager.h"
#include "MotionCore/MxNextMotionBridge.h"
#include "PluginBridge/MxPluginHostImpl.h"
#include "UiShell/MxAsyncTaskRunner.h"
#include "UiShell/MxDomesticComplianceDialog.h"
#include "UiShell/MxCaseLibraryDialog.h"
#include "UiShell/MxLicenseDialog.h"
#include "UiShell/MxMainWindow.h"
#include "UiShell/MxMaterialManagerPanel.h"
#include "UiShell/MxOutputInfoWindow.h"
#include "UiShell/MxParamWidgets.h"
#include "UiShell/MxSelectInfoWindow.h"

#include <QProgressBar>

#include "MyTabBar.h"
#include "ThemeManager.h"
#include "UiMetrics.h"
#include "MxKeyboardPreferences.h"
#include "mPreferencesUi.h"
#include "MxViewportToolStrip.h"
#include "../Foundation/Chrome/Common/mCommandIcon.h"
#include <QScopedValueRollback>
#include "UiPalette.h"
#include "mFloatingDockFrameless.h"
#include "mFoldSection.h"
#include "mFramelessDialog.h"
#include "mFramelessMessageBox.h"
#include "mFramelessWindowHelper.h"
#include "mRibbonButton.h"
#include "mRibbonWidget.h"
#include "mUiMenu.h"
#include "mWindowTitleBar.h"

#include <DockAreaTitleBar.h>
#include <DockAreaWidget.h>
#include <DockManager.h>
#include <DockWidget.h>

#include <QAbstractSpinBox>
#include <QActionGroup>
#include <QMenu>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDateTime>
#include <QDesktopServices>
#include <QDialog>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QScreen>
#include <QSettings>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QSplitter>
#include <QStackedWidget>
#include <QStatusBar>
#include <QTableWidget>
#include <QTextEdit>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QTreeWidgetItem>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

using MechMainWindow::FoldSection;
using MechMainWindow::MyTabBar;
using MechMainWindow::RibbonPage;
using MechMainWindow::ThemeManager;
using MechMainWindow::mGroupWidget;
using MechMainWindow::mWindowTitleBar;
using MxFunctions::UiMetrics;
using MxFunctions::UiPalette;
using MxFunctions::mRibbonButton;
using MxFunctions::mUiMenu;

namespace MxUi
{
    namespace
    {
        QIcon resIcon(const QString& relPath)
        {
            return QIcon(QStringLiteral(":/mMainWidgets/Icon/") + relPath);
        }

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
                                        const std::function<void()>& callback,
                                        const QString& tip = QString())
        {
            QToolButton* btn = grp->addToolBtn(
                text, QString(), row, col, rowSpan, 1, largeBtn ? QSize(28, 28) : QSize(18, 18));
            btn->setIcon(resIcon(iconRelPath));
            btn->setText(text);
            btn->setToolTip(tip.isEmpty() ? text : tip);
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
        , m_session(this)
    {
        setObjectName(QStringLiteral("mMechMainWindow"));
        setWindowTitle(QStringLiteral("MxSim.Motion V1.0"));
        {
            QIcon appIcon;
            const QPixmap pmHi(QStringLiteral(":/mMainWidgets/Icon/logo1.png"));
            const QPixmap pmLo(QStringLiteral(":/mMainWidgets/Icon/logo.png"));
            if (!pmHi.isNull()) appIcon.addPixmap(pmHi);
            if (!pmLo.isNull()) appIcon.addPixmap(pmLo);
            if (appIcon.isNull()) appIcon = resIcon(QStringLiteral("logo.png"));
            setWindowIcon(appIcon);
        }

        QSize initSize(1660, 940);
        if (const QScreen* scr = QApplication::primaryScreen())
            initSize = initSize.boundedTo(scr->availableGeometry().size() - QSize(40, 40));
        resize(initSize);
        setMinimumSize(1024, 640);
        setAcceptDrops(true);

        MechMainWindow::FramelessWindowHelper::installFrameless(this);
        MxRender::MxBgfxContext::instance().initialize();

        MechMainWindow::ribbonHostRef() = this;
        MechCommon::panelHostRef()      = this;

        // 1. 构造解耦的子模块（模型树浏览器、默认属性检视器，以及几何/草图/网格/多体四大独立工作台模块）
        m_modelBrowser      = std::make_unique<MxModelBrowserDock>(m_session, this, this);
        m_defaultInspector  = std::make_unique<MxDefaultInspectorPanel>(m_session, this, this);
        m_geometryWorkbench = std::make_unique<MxGeometryWorkbench>(m_session, this, this);
        MxPickTargetHub::instance().bindSceneSelection(&m_session.selectionState);
        m_sketchWorkbench   = std::make_unique<MxSketchWorkbench>(m_session, this, this);
        m_meshWorkbench     = std::make_unique<MxMeshWorkbench>(m_session, this, this);
        m_motionWorkbench   = std::make_unique<MxMotionUi::MxMotionWorkbench>(this);
        m_xiaoMaiWorkbench  = std::make_unique<MxXiaoMai::MxXiaoMaiWorkbench>(this, this);

        m_geometryWorkbench->setEnter2DSketchCallback([this] {
            bool preSelectedFace = false;
            for (const auto& h : m_session.selectionState.selectedHits)
                if (h.isValid() && h.topoKind == MxGeo::TopoKind::Face)
                    preSelectedFace = true;
            if (preSelectedFace)
            {
                switchToPage(QStringLiteral("草图"));
                m_sketchWorkbench->createNew2DSketch(0, true);
                m_sketchWorkbench->activateInteractiveSketchTool(MxRender::SketchDrawTool::DrawProfile, false);
                m_sketchWorkbench->openSketchToolPanel(MxRender::SketchDrawTool::DrawProfile);
            }
            else if (m_session.activeSketch())
            {
                switchToPage(QStringLiteral("草图"));
                m_sketchWorkbench->orientCameraToActiveSketch();
                m_sketchWorkbench->openSketchToolPanel(m_primaryViewport ? m_primaryViewport->sketchDrawTool() : MxRender::SketchDrawTool::SelectAndDrag);
            }
            else
            {
                m_sketchWorkbench->openCreateSketchWizardPanel(false);
            }
        });
        m_modelBrowser->bindWorkbenches(
            m_geometryWorkbench.get(), m_sketchWorkbench.get(), m_meshWorkbench.get(), m_motionWorkbench.get());
        m_defaultInspector->bindCollaborators(
            m_modelBrowser.get(), m_geometryWorkbench.get(), m_meshWorkbench.get());

        connect(&m_session, &MxWorkspaceSession::logMessageEmitted, this, &MxMainWindow::appendLog);
        connect(&m_session, &MxWorkspaceSession::treeRefreshRequested, this, &MxMainWindow::syncDynamicOutputDiagnostics);
        connect(&m_session, &MxWorkspaceSession::prototypeRefreshRequested, this, &MxMainWindow::syncDynamicOutputDiagnostics);
        connect(&m_session, &MxWorkspaceSession::statusBannerEmitted, this, [this](const QString& txt) {
            if (m_statusPickLbl) m_statusPickLbl->setText(txt);
        });

        auto* newProjShortcut = new QShortcut(QKeySequence::New, this);
        connect(newProjShortcut, &QShortcut::activated, this, &MxMainWindow::newEmptyProject);
        auto* openProjShortcut = new QShortcut(QKeySequence::Open, this);
        connect(openProjShortcut, &QShortcut::activated, this, &MxMainWindow::promptOpenProjectOrCadFile);
        auto dismissPreview=[this] {
            auto* p=mainWidget();
            if(p && (p->objectName()=="mate_create" || p->objectName()=="mate_edit" ||
                     p->objectName()=="mxComponentPlacement"))unEditInfoWindow();
        };
        auto* undoShortcut = new QShortcut(QKeySequence::Undo, this);
        connect(undoShortcut, &QShortcut::activated, this, [this,dismissPreview] {
            dismissPreview();
            if (m_session.undoStack.canUndo())
                m_session.undoStack.undo();
        });
        auto* redoShortcut = new QShortcut(QKeySequence::Redo, this);
        connect(redoShortcut, &QShortcut::activated, this, [this,dismissPreview] {
            dismissPreview();
            if (m_session.undoStack.canRedo())
                m_session.undoStack.redo();
        });
        // Windows 上 Redo 通常已包含 Ctrl+Y，避免两条窗口快捷键互相遮蔽。
        if (redoShortcut->key()!=QKeySequence(Qt::CTRL | Qt::Key_Y)) {
            auto* redoAltShortcut = new QShortcut(QKeySequence(Qt::CTRL | Qt::Key_Y), this);
            connect(redoAltShortcut,&QShortcut::activated,this,[this,dismissPreview] {
                dismissPreview();
                if (m_session.undoStack.canRedo()) m_session.undoStack.redo();
            });
        }

        // 2. 顶部无边框标题栏与基础壳层 Ribbon（主页 | ...各业务工作台动态挂载... | 显示 | 选择）
        auto* menuWrapper = new QWidget(this);
        m_menuWrapper = menuWrapper;
        menuWrapper->setObjectName(QStringLiteral("menuWrapper"));
        menuWrapper->setAutoFillBackground(true);
        menuWrapper->setAttribute(Qt::WA_StyledBackground, true);
        auto* menuLay = new QVBoxLayout(menuWrapper);
        menuLay->setContentsMargins(0, 0, 0, 0);
        menuLay->setSpacing(0);

        m_titleBar = new mWindowTitleBar(this);
        m_titleBar->setSeparatorVisible(false);
        m_titleBar->setMinimizeButtonVisible(true);
        menuLay->addWidget(m_titleBar);

        m_ribbonWidget = buildShellRibbonBar(menuWrapper);
        menuLay->addWidget(m_ribbonWidget);
        setMenuWidget(menuWrapper);

        // 3. 中央 QtADS 停靠工作空间
        buildDockWorkspace();

        // 4. 底部状态栏
        statusBar()->setFixedHeight(UiMetrics::statusBarHeight());
        statusBar()->setSizeGripEnabled(false);

        m_statusPickLbl = new QLabel(QStringLiteral("就绪"), this);
        m_statusPickLbl->setObjectName(QStringLiteral("selectionStatus"));

        m_statusMessageLbl = new QLabel(QStringLiteral("消息: 空"), this);
        m_statusMessageLbl->setObjectName(QStringLiteral("mxStatusMessageLabel"));
        m_statusMessageLbl->setCursor(Qt::PointingHandCursor);
        m_statusMessageLbl->setToolTip(QStringLiteral("点击展开信息输出窗口并定位右侧结构化诊断信息表"));

        m_statusFlyweightLbl = new QLabel(QStringLiteral("选择: 无"), this);
        m_statusFlyweightLbl->setObjectName(QStringLiteral("mxStatusSelectLabel"));
        m_statusFlyweightLbl->setCursor(Qt::PointingHandCursor);
        m_statusFlyweightLbl->setToolTip(QStringLiteral("点击切换到选择信息窗口查看所选对象精确度量"));

        m_statusProgressBar = new QProgressBar(this);
        m_statusProgressBar->setObjectName(QStringLiteral("mxStatusProgressBar"));
        m_statusProgressBar->setFixedSize(152, 16);
        m_statusProgressBar->setRange(0, 100);
        m_statusProgressBar->setValue(0);
        m_statusProgressBar->setTextVisible(true);
        m_statusProgressBar->setVisible(false);
        m_statusProgressBar->setStyleSheet(QStringLiteral(
            "QProgressBar { border: 1px solid %1; border-radius: 2px; background: %2; "
            "text-align: center; font-size: 12px; color: %3; }"
            "QProgressBar::chunk { background-color: %4; border-radius: 1px; }")
            .arg(UiPalette::borderHex(),
                 UiPalette::panelHex(),
                 UiPalette::textHex(),
                 UiPalette::primary().name()));

        m_statusSelectBtn = new QToolButton(this);
        m_statusSelectBtn->setText(QStringLiteral("选择信息"));
        m_statusSelectBtn->setCheckable(true);
        m_statusSelectBtn->setChecked(true);
        m_statusSelectBtn->setToolTip(QStringLiteral("显示或隐藏底部选择信息停靠窗口"));
        m_statusSelectBtn->setFixedHeight(UiMetrics::statusButtonHeight());
        m_statusSelectBtn->setMinimumWidth(64);
        connect(m_statusSelectBtn, &QToolButton::toggled, this, [this](bool open) {
            if (m_selectInfoDock)
            {
                m_selectInfoDock->toggleView(open);
                if (open)
                {
                    if (auto* area = m_selectInfoDock->dockAreaWidget())
                        area->setCurrentDockWidget(m_selectInfoDock);
                    m_selectInfoDock->raise();
                }
            }
        });
        if (m_selectInfoDock)
        {
            connect(m_selectInfoDock, &ads::CDockWidget::viewToggled, this, [this](bool open) {
                if (m_statusSelectBtn && m_statusSelectBtn->isChecked() != open)
                {
                    QSignalBlocker b(m_statusSelectBtn);
                    m_statusSelectBtn->setChecked(open);
                }
            });
        }

        m_statusLogBtn = new QToolButton(this);
        m_statusLogBtn->setText(QStringLiteral("输出"));
        m_statusLogBtn->setCheckable(true);
        m_statusLogBtn->setChecked(true);
        m_statusLogBtn->setToolTip(QStringLiteral("显示或隐藏底部信息输出停靠窗口"));
        m_statusLogBtn->setFixedHeight(UiMetrics::statusButtonHeight());
        m_statusLogBtn->setMinimumWidth(46);
        connect(m_statusLogBtn, &QToolButton::toggled, this, [this](bool open) {
            if (m_logDock)
            {
                m_logDock->toggleView(open);
                if (open)
                {
                    if (auto* area = m_logDock->dockAreaWidget())
                        area->setCurrentDockWidget(m_logDock);
                    m_logDock->raise();
                }
            }
        });
        if (m_logDock)
        {
            connect(m_logDock, &ads::CDockWidget::viewToggled, this, [this](bool open) {
                if (m_statusLogBtn && m_statusLogBtn->isChecked() != open)
                {
                    QSignalBlocker b(m_statusLogBtn);
                    m_statusLogBtn->setChecked(open);
                }
            });
        }

        if (m_selectInfoWindow)
        {
            connect(m_selectInfoWindow, &MxSelectInfoWindow::updateStatusBarSelectInfo, this,
                    [this](const QString& summaryText) {
                if (m_statusFlyweightLbl)
                {
                    const QString clean = summaryText.trimmed().isEmpty() ? QStringLiteral("无") : summaryText.trimmed();
                    m_statusFlyweightLbl->setText(QStringLiteral("选择: %1").arg(clean));
                }
            });
        }

        if (m_outputInfoWindow)
        {
            connect(m_outputInfoWindow, &MxOutputInfoWindow::statusBarTransientMessageRequested, this,
                    [this](const QString& msg) {
                if (m_statusPickLbl && !msg.trimmed().isEmpty())
                    m_statusPickLbl->setText(msg);
            });
            connect(m_outputInfoWindow, &MxOutputInfoWindow::structuredAlertCountChanged, this,
                    [this](int warnCnt, int errCnt) {
                if (!m_statusMessageLbl)
                    return;
                if (warnCnt <= 0 && errCnt <= 0)
                {
                    m_statusMessageLbl->setText(QStringLiteral("消息: 空"));
                }
                else
                {
                    QStringList parts;
                    if (warnCnt > 0)
                        parts << QStringLiteral("%1 警告").arg(warnCnt);
                    if (errCnt > 0)
                        parts << QStringLiteral("%1 错误").arg(errCnt);
                    m_statusMessageLbl->setText(QStringLiteral("消息: %1").arg(parts.join(QStringLiteral("，"))));
                }
            });
            connect(m_outputInfoWindow, &MxOutputInfoWindow::entityJumpRequested, this,
                    [this](const QString& colKey, const QString& modStr, int entityId) {
                if (!colKey.isEmpty() && entityId >= 0 && m_motionWorkbench)
                {
                    m_motionWorkbench->openEntityEditorPanel(colKey, entityId);
                    activatePanelDock();
                    return;
                }
                if (entityId > 0 &&
                    (modStr == QStringLiteral("网格") || modStr == QStringLiteral("部件") || modStr == QStringLiteral("几何")))
                {
                    const uint32_t nid = static_cast<uint32_t>(entityId);
                    if (const auto* nd = m_session.document.node(nid))
                    {
                        MxGeo::SmartPickHit hit;
                        hit.instanceNodeId = nd->nodeId;
                        hit.protoId = nd->protoId;
                        hit.topoKind = MxGeo::TopoKind::Part;
                        hit.subShapeIndex = 1;
                        m_session.selectionState.selectedHits = {hit};
                        if (m_modelBrowser)
                            m_modelBrowser->selectNodeById(nid);
                        refreshPropertyAndSemanticPanels();
                        MxRender::MxBgfxContext::instance().requestFrame();
                    }
                }
            });
        }

        // 严禁在主窗口构造期自动生成任何占位或试用 license.lic，授权状态完全由启动期门禁或「文件 -> 许可证」真实激活决定

        m_statusXiaoMaiBtn = new QToolButton(this);
        m_statusXiaoMaiBtn->setIcon(QIcon(QStringLiteral(":/Motion/XiaoMai/xiaomai_avatar.png")));
        m_statusXiaoMaiBtn->setIconSize(QSize(14, 14));
        m_statusXiaoMaiBtn->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        m_statusXiaoMaiBtn->setText(QStringLiteral("小迈"));
        m_statusXiaoMaiBtn->setCheckable(true);
        m_statusXiaoMaiBtn->setChecked(false);
        m_statusXiaoMaiBtn->setToolTip(QStringLiteral("呼出或收起小迈工程助手，快捷键 F2"));
        m_statusXiaoMaiBtn->setFixedHeight(UiMetrics::statusButtonHeight());
        m_statusXiaoMaiBtn->setMinimumWidth(68);
        m_statusXiaoMaiBtn->setSizePolicy(QSizePolicy::Minimum, QSizePolicy::Fixed);
        connect(m_statusXiaoMaiBtn, &QToolButton::clicked, this, [this] {
            if (m_xiaoMaiWorkbench)
                m_xiaoMaiWorkbench->toggleVisibility();
        });
        if (m_xiaoMaiWorkbench)
        {
            m_xiaoMaiWorkbench->onActiveStateChanged = [this](bool active) {
                if (m_statusXiaoMaiBtn && m_statusXiaoMaiBtn->isChecked() != active)
                {
                    QSignalBlocker b(m_statusXiaoMaiBtn);
                    m_statusXiaoMaiBtn->setChecked(active);
                }
            };
        }

        m_statusUnitLbl = new QLabel(QStringLiteral("mm"), this);
        statusBar()->addWidget(m_statusPickLbl, 1);
        statusBar()->addPermanentWidget(m_statusProgressBar);
        statusBar()->addPermanentWidget(m_statusMessageLbl);
        statusBar()->addPermanentWidget(m_statusFlyweightLbl);
        statusBar()->addPermanentWidget(m_statusXiaoMaiBtn);
        statusBar()->addPermanentWidget(m_statusSelectBtn);
        statusBar()->addPermanentWidget(m_statusLogBtn);
        statusBar()->addPermanentWidget(m_statusUnitLbl);

        MxAsyncTaskRunner::setGlobalDefaultParent(this);
        MxAsyncTaskRunner::setGlobalLogSink([this](const QString& line) {
            appendLog(line);
        });
        MxAsyncTaskRunner::setGlobalStatusProgressSink(
            [this](bool visible, int percent, bool indeterminate, const QString& stageText) {
                if (m_statusProgressBar)
                {
                    if (visible)
                    {
                        if (indeterminate || percent < 0)
                        {
                            m_statusProgressBar->setRange(0, 0);
                            m_statusProgressBar->setTextVisible(false);
                        }
                        else
                        {
                            m_statusProgressBar->setRange(0, 100);
                            m_statusProgressBar->setValue(std::clamp(percent, 0, 100));
                            m_statusProgressBar->setTextVisible(true);
                        }
                        m_statusProgressBar->setVisible(true);
                    }
                    else
                    {
                        m_statusProgressBar->setVisible(false);
                        m_statusProgressBar->setRange(0, 100);
                        m_statusProgressBar->setValue(0);
                    }
                }
                if (m_statusPickLbl)
                {
                    if (visible && !stageText.trimmed().isEmpty())
                        m_statusPickLbl->setText(stageText);
                    else if (!visible)
                        m_statusPickLbl->setText(QStringLiteral("就绪"));
                }
            });

        // 5. 按标准顺序注册并装配所有 IWorkbenchModule 工作台插件（几何 -> 草图 -> 网格 -> 多体/机电液 -> 外部 DLL）
        MxMotionUi::HostWorkspaceBindings wbHost;
        wbHost.mainWindow             = this;
        wbHost.assemblyDoc            = &m_session.document;
        wbHost.selectionState         = &m_session.selectionState;
        wbHost.instanceMeshes         = &m_session.instanceMeshes;
        wbHost.prototypeMeshes        = &m_session.prototypeMeshes;
        wbHost.protoMeshExcludedNodes = &m_session.protoMeshExcludedNodes;
        wbHost.undoStack              = &m_session.undoStack;
        wbHost.primaryViewport     = m_primaryViewport;
        wbHost.secondaryViewport   = m_secondaryViewport;
        wbHost.postRenderState     = &m_session.postRenderState;
        wbHost.dockManager         = m_dockManager;
        wbHost.centralViewportDock = m_primaryViewportDock;
        wbHost.logDock             = m_logDock;
        wbHost.appendLog           = [this](const QString& msg) { appendLog(msg); };
        wbHost.requestTreeRefresh  = [this] {
            refreshAssemblyTree();
            refreshPropertyAndSemanticPanels();
        };
        wbHost.setStatusBanner     = [this](const QString& msg) {
            if (m_statusPickLbl) m_statusPickLbl->setText(msg);
        };
        m_motionWorkbench->bindHostWorkspace(wbHost);

        MechCommon::registerWorkbenchModule(m_geometryWorkbench.get());
        MechCommon::registerWorkbenchModule(m_sketchWorkbench.get());
        MechCommon::registerWorkbenchModule(m_meshWorkbench.get());
        MechCommon::registerWorkbenchModule(m_motionWorkbench.get());
        MechCommon::registerWorkbenchModule(m_xiaoMaiWorkbench.get());
        MechCommon::registerModelStreamParticipant(m_motionWorkbench.get());

        MxPlugin::MxPluginHostImpl::instance().bindHostWindow(this);
        m_pluginSummary = MxPlugin::initializeAndQueryExtensions();
        for (auto* mod : MechCommon::workbenchModules())
        {
            if (mod)
                mod->onMainWindowCreated(this, this);
        }
        for (auto* page : m_ribbonPagesByName)
        {
            if (!page) continue;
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
        ThemeManager::instance()->applyGlobalQss();
        ThemeManager::instance()->applyAll(m_ribbonWidget);
        applyDockTheme();
        m_syncingPreferences = false;
        loadUserPreferences();

        qApp->installEventFilter(this);

        newEmptyProject();
    }

    MxMainWindow::~MxMainWindow()
    {
        // 必须在各 Workbench unique_ptr 成员销毁前先卸载活动参数面板，防止面板析构时回调已释放的 Workbench
        unEditInfoWindow();
        if (m_xiaoMaiWorkbench)
            m_xiaoMaiWorkbench->teardownUi();
        if (qApp)
            qApp->removeEventFilter(this);
        if (MechMainWindow::ribbonHostRef() == this)
            MechMainWindow::ribbonHostRef() = nullptr;
        if (MechCommon::panelHostRef() == this)
            MechCommon::panelHostRef() = nullptr;
    }

    // ==================== IRibbonHost & IPanelHost 插件门面实现 ====================
    RibbonPage* MxMainWindow::createRibbonPage(const QString& name)
    {
        return createRibbonPageAt(name, QString());
    }

    RibbonPage* MxMainWindow::createRibbonPageAt(const QString& name, const QString& insertBeforeName)
    {
        if (m_ribbonPagesByName.contains(name))
            return m_ribbonPagesByName.value(name);
        if (!m_ribbonStack || !m_ribbonTabBar)
            return nullptr;

        auto* page = new RibbonPage(m_ribbonStack);
        m_ribbonPagesByName.insert(name, page);

        int insertIdx = -1;
        if (!insertBeforeName.trimmed().isEmpty())
        {
            for (int i = 0; i < m_ribbonTabBar->count(); ++i)
            {
                if (m_ribbonTabBar->tabText(i) == insertBeforeName)
                {
                    insertIdx = i;
                    break;
                }
            }
        }
        if (insertIdx < 0)
        {
            insertIdx = m_ribbonTabBar->count();
            for (int i = 0; i < m_ribbonTabBar->count(); ++i)
            {
                if (m_ribbonTabBar->tabText(i) == QLatin1String("显示"))
                {
                    insertIdx = i;
                    break;
                }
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

    mGroupWidget* MxMainWindow::addGroup(QString menuName, QString txtGroupTitle)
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

    void MxMainWindow::installTooltip(QWidget* target, const QString& name, const QString&,
                                      const QString& describe, int)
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
        {
            if (m_ribbonTabBar->isTabVisible(i))
                out.push_back(m_ribbonTabBar->tabText(i));
        }
        return out;
    }

    MechMainWindow::mGroupWidget* MxMainWindow::homeGroup(int index) const
    {
        return (index >= 0 && index < m_homeGroups.size()) ? m_homeGroups[index] : nullptr;
    }

    void MxMainWindow::setAboutBranding(const QString& actionText, const QString& dialogTitle,
                                        const QString& summaryText, const QString& detailText)
    {
        if (m_actAboutProduct && !actionText.trimmed().isEmpty())
            m_actAboutProduct->setText(actionText.trimmed());
        if (!dialogTitle.trimmed().isEmpty())
            m_aboutDialogTitle = dialogTitle.trimmed();
        if (!summaryText.trimmed().isEmpty())
            m_aboutSummaryText = summaryText.trimmed();
        if (!detailText.trimmed().isEmpty())
            m_aboutDetailText = detailText.trimmed();
    }

    void MxMainWindow::registerPlannedRibbonPage(const QString& pageName)
    {
        if (!pageName.isEmpty() && !m_plannedRibbonPages.contains(pageName))
            m_plannedRibbonPages.push_back(pageName);
    }

    void MxMainWindow::registerPlannedRibbonWidget(QWidget* widget, MechMainWindow::mGroupWidget* ownerGroup)
    {
        if (widget)
            m_plannedRibbonWidgets.push_back(qMakePair(widget, ownerGroup));
    }

    void MxMainWindow::setHidePlannedFeatures(bool hide)
    {
        m_hidePlannedFeatures = hide;
        if (m_actHidePlannedFeatures && m_actHidePlannedFeatures->isChecked() != hide)
        {
            QSignalBlocker blk(m_actHidePlannedFeatures);
            m_actHidePlannedFeatures->setChecked(hide);
        }

        if (m_ribbonTabBar)
        {
            const int curIdx = m_ribbonTabBar->currentIndex();
            bool curHidden = false;
            for (int i = 0; i < m_ribbonTabBar->count(); ++i)
            {
                if (m_plannedRibbonPages.contains(m_ribbonTabBar->tabText(i)))
                {
                    m_ribbonTabBar->setTabVisible(i, !hide);
                    if (hide && i == curIdx)
                        curHidden = true;
                }
            }
            if (curHidden)
                switchToPage(QStringLiteral("主页"));
            if (auto* myTabs = dynamic_cast<MyTabBar*>(m_ribbonTabBar))
            {
                myTabs->setResidentTabNames(tabTexts());
                myTabs->refreshGeometry();
            }
        }

        QList<MechMainWindow::mGroupWidget*> touchedGroups;
        for (const auto& pair : m_plannedRibbonWidgets)
        {
            if (pair.first)
                pair.first->setVisible(!hide);
            if (pair.second && !touchedGroups.contains(pair.second))
                touchedGroups.push_back(pair.second);
        }
        for (auto* grp : touchedGroups)
        {
            if (grp)
                grp->updateLayout();
        }
        for (auto* page : m_ribbonPagesByName)
        {
            if (page)
                page->updateMenuGeometry();
        }
    }

    void MxMainWindow::openHelpManualPdf()
    {
        const QString appDir = QCoreApplication::applicationDirPath();
        const QStringList candidates = {
            QDir(appDir + QStringLiteral("/../docs/MxSim_Motion_操作手册.pdf")).absolutePath(),
            QDir(appDir + QStringLiteral("/docs/MxSim_Motion_操作手册.pdf")).absolutePath(),
            QDir(appDir + QStringLiteral("/../../docs/MxSim_Motion_操作手册.pdf")).absolutePath(),
            QDir(appDir + QStringLiteral("/../../../mxmotion/docs/MxSim_Motion_操作手册.pdf")).absolutePath(),
        };
        for (const QString& pdfPath : candidates)
        {
            if (QFileInfo::exists(pdfPath))
            {
                appendLog(QStringLiteral("帮助文档：打开用户操作手册 %1").arg(QDir::toNativeSeparators(pdfPath)));
                if (!(qApp && qApp->property("mxmotion_silent_ui").toBool()))
                    QDesktopServices::openUrl(QUrl::fromLocalFile(pdfPath));
                return;
            }
        }
        appendLog(QStringLiteral("帮助文档：未在本地发布目录找到 MxSim_Motion_操作手册.pdf"));
        if (!(qApp && qApp->property("mxmotion_silent_ui").toBool()))
        {
            MechMainWindow::mFramelessMessageBox::information(
                this, QStringLiteral("帮助文档"),
                QStringLiteral("请查阅随安装包附带的 docs/MxSim_Motion_操作手册.pdf 与 MxSim_Motion_设计手册.pdf。"));
        }
    }

    void MxMainWindow::showAboutProductDialog()
    {
        appendLog(QStringLiteral("关于：%1").arg(m_aboutSummaryText));
        if (qApp && qApp->property("mxmotion_silent_ui").toBool())
            return;

        MechMainWindow::mFramelessDialog dlg(this);
        dlg.setWindowTitle(m_aboutDialogTitle);
        dlg.setWindowIcon(windowIcon());
        dlg.resize(560, 440);

        auto* content = new QWidget(&dlg);
        auto* vLay = new QVBoxLayout(content);
        vLay->setContentsMargins(18, 12, 18, 16);
        vLay->setSpacing(10);

        const QPixmap banner(QStringLiteral(":/mMainWidgets/Icon/关于_Motion.png"));
        if (!banner.isNull())
        {
            auto* bannerLbl = new QLabel(content);
            bannerLbl->setAlignment(Qt::AlignCenter);
            bannerLbl->setPixmap(banner.scaledToWidth(520, Qt::SmoothTransformation));
            vLay->addWidget(bannerLbl);
        }

        auto* summaryLbl = new QLabel(m_aboutSummaryText, content);
        summaryLbl->setWordWrap(true);
        summaryLbl->setTextInteractionFlags(Qt::TextSelectableByMouse);
        summaryLbl->setStyleSheet(QStringLiteral("font-weight:600; line-height:145%; color:%1;").arg(UiPalette::textHex()));
        vLay->addWidget(summaryLbl);

        auto* detailLbl = new QLabel(m_aboutDetailText, content);
        detailLbl->setWordWrap(true);
        detailLbl->setTextInteractionFlags(Qt::TextSelectableByMouse);
        detailLbl->setStyleSheet(QStringLiteral("color:%1;").arg(UiPalette::labelHex()));
        vLay->addWidget(detailLbl, 1);

        auto* btnRow = new QHBoxLayout();
        btnRow->addStretch(1);
        auto* okBtn = new QPushButton(QStringLiteral("确定"), content);
        okBtn->setFixedSize(76, UiMetrics::controlHeight());
        okBtn->setToolTip(QStringLiteral("关闭关于窗口"));
        connect(okBtn, &QPushButton::clicked, &dlg, &QDialog::accept);
        btnRow->addWidget(okBtn);
        vLay->addLayout(btnRow);

        dlg.setTitleBarCloseOnly(true);
        dlg.setContentWidget(content);
        dlg.exec();
    }

    void MxMainWindow::openLicenseManagerDialog()
    {
        MxLicenseDialog dlg(this);
        dlg.setWindowIcon(windowIcon());
        if (qApp && qApp->property("mxmotion_silent_ui").toBool())
            return;
        dlg.exec();
    }

    void MxMainWindow::openDomesticComplianceDialog()
    {
        MxDomesticComplianceDialog dlg(MxRender::MxBgfxContext::instance().adapterSummary(), this);
        dlg.setWindowIcon(windowIcon());
        if (qApp && qApp->property("mxmotion_silent_ui").toBool())
            return;
        dlg.exec();
    }

    void MxMainWindow::clampPanelChildMinWidths(QWidget* panel)
    {
        if (!panel)
            return;
        panel->setMinimumWidth(0);
        auto effectiveMin = [](QWidget* cw) {
            const int explicitMin = cw->minimumWidth();
            const int hintMin     = cw->minimumSizeHint().width();
            return explicitMin > 0 ? explicitMin : (hintMin > 0 ? hintMin : 50);
        };
        for (auto* combo : panel->findChildren<QComboBox*>())
        {
            combo->setMinimumWidth(std::min(50, effectiveMin(combo)));
            if (combo->sizeAdjustPolicy() == QComboBox::AdjustToContents ||
                combo->sizeAdjustPolicy() == QComboBox::AdjustToContentsOnFirstShow)
            {
                combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
                combo->setMinimumContentsLength(4);
            }
        }
        for (auto* btn : panel->findChildren<QPushButton*>())
        {
            if (btn->property("mxBtnNoMinCap").toBool())
                continue;
            if (btn->inherits("MechMainWindow::FoldWidget"))
                continue;
            const int targetCap = std::min(52, effectiveMin(btn));
            btn->setMinimumWidth(std::min(targetCap, btn->maximumWidth()));
        }
        for (auto* spin : panel->findChildren<QSpinBox*>())
            spin->setMinimumWidth(std::min(50, effectiveMin(spin)));
        for (auto* dspin : panel->findChildren<QDoubleSpinBox*>())
            dspin->setMinimumWidth(std::min(50, effectiveMin(dspin)));
        for (auto* edit : panel->findChildren<QLineEdit*>())
            edit->setMinimumWidth(std::min(40, effectiveMin(edit)));
    }

    void MxMainWindow::setMainWidget(QWidget* w)
    {
        if (!m_inspectorStack || !w)
            return;
        clampPanelChildMinWidths(w);
        if (m_activeExtensionPanel && m_activeExtensionPanel != w)
        {
            // 若新面板 w 在调用 setMainWidget(w) 前已提前激活了其子树内的拾取控件、三维预览或部件表面/包围盒高亮，
            // 先将其与旧面板解耦暂存，防止旧面板 notifyTeardown() 误清空新面板的激活拾取器与高亮状态！
            auto savedPickSession = MxPickTargetHub::instance().detachIfOwnedBySubtree(w);
            const bool preserveNewPanelState = savedPickSession.isValid();
            const auto savedPreview    = preserveNewPanelState ? m_session.selectionState.featurePreview : MxRender::FeaturePreviewGhost{};
            const auto savedHighlights = preserveNewPanelState ? m_session.selectionState.partSurfaceHighlights : std::unordered_map<uint32_t, QColor>{};
            const auto savedBoxes      = preserveNewPanelState ? m_session.selectionState.partBoxHighlights : std::unordered_map<uint32_t, QColor>{};
            const auto savedPts        = preserveNewPanelState ? m_session.selectionState.transientPointMarkers : std::vector<MxRender::TransientPointMarker3D>{};
            const auto savedDirs       = preserveNewPanelState ? m_session.selectionState.transientDirectionMarkers : std::vector<MxRender::TransientDirectionMarker3D>{};

            if (auto* actPanel = qobject_cast<MxActionPanelFrame*>(m_activeExtensionPanel))
                actPanel->notifyTeardown();
            m_inspectorStack->removeWidget(m_activeExtensionPanel);
            m_activeExtensionPanel->deleteLater();
            m_activeExtensionPanel = nullptr;

            if (preserveNewPanelState)
            {
                MxPickTargetHub::instance().restoreDetachedSession(std::move(savedPickSession));
                if (savedPreview.active && !m_session.selectionState.featurePreview.active)
                    m_session.selectionState.featurePreview = savedPreview;
                if (!savedHighlights.empty() && m_session.selectionState.partSurfaceHighlights.empty())
                    m_session.selectionState.partSurfaceHighlights = savedHighlights;
                if (!savedBoxes.empty() && m_session.selectionState.partBoxHighlights.empty())
                    m_session.selectionState.partBoxHighlights = savedBoxes;
                if (!savedPts.empty() && m_session.selectionState.transientPointMarkers.empty())
                    m_session.selectionState.transientPointMarkers = savedPts;
                if (!savedDirs.empty() && m_session.selectionState.transientDirectionMarkers.empty())
                    m_session.selectionState.transientDirectionMarkers = savedDirs;
            }
        }
        m_activeExtensionPanel = w;
        if (m_inspectorStack->indexOf(w) < 0)
            m_inspectorStack->addWidget(w);
        m_inspectorStack->setCurrentWidget(w);
        MxPickTargetHub::instance().syncViewportPickerHighlights();
        MechMainWindow::FoldWidget::applyThemeToAll();
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    QWidget* MxMainWindow::mainWidget() const
    {
        return m_inspectorStack ? m_inspectorStack->currentWidget() : nullptr;
    }

    void MxMainWindow::unEditInfoWindow()
    {
        if (m_activeExtensionPanel)
        {
            if (auto* actPanel = qobject_cast<MxActionPanelFrame*>(m_activeExtensionPanel))
                actPanel->notifyTeardown();
            if (m_inspectorStack)
                m_inspectorStack->removeWidget(m_activeExtensionPanel);
            m_activeExtensionPanel->deleteLater();
            m_activeExtensionPanel = nullptr;
        }
        MxPickTargetHub::instance().clearActiveReceiver();
        m_session.selectionState.featurePreview.clear();
        m_session.selectionState.partSurfaceHighlights.clear();
        m_session.selectionState.partBoxHighlights.clear();
        m_session.selectionState.transientPointMarkers.clear();
        m_session.selectionState.transientDirectionMarkers.clear();
        MechCommon::notifyPanelUneditCallbacks(true);
        if (m_inspectorStack && m_defaultInspectorWidget)
            m_inspectorStack->setCurrentWidget(m_defaultInspectorWidget);
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    void MxMainWindow::activatePanelDock()
    {
        if (m_inspectorDock)
        {
            m_inspectorDock->toggleView(true);
            m_inspectorDock->raise();
        }
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    bool MxMainWindow::eventFilter(QObject* watched, QEvent* event)
    {
        if (watched == this && event)
        {
            if (event->type() == QEvent::DragEnter)
            {
                auto* de = static_cast<QDragEnterEvent*>(event);
                if (de->mimeData() && de->mimeData()->hasUrls())
                {
                    for (const QUrl& u : de->mimeData()->urls())
                    {
                        if (u.isLocalFile() && QFileInfo::exists(u.toLocalFile()))
                        {
                            de->acceptProposedAction();
                            return true;
                        }
                    }
                }
            }
            else if (event->type() == QEvent::Drop)
            {
                auto* dropEv = static_cast<QDropEvent*>(event);
                if (dropEv->mimeData() && dropEv->mimeData()->hasUrls())
                {
                    for (const QUrl& u : dropEv->mimeData()->urls())
                    {
                        if (u.isLocalFile() && QFileInfo::exists(u.toLocalFile()))
                        {
                            dropEv->acceptProposedAction();
                            openProjectOrCadFile(u.toLocalFile());
                            return true;
                        }
                    }
                }
            }
        }
        if (event && event->type() == QEvent::MouseButtonRelease)
        {
            auto* me = static_cast<QMouseEvent*>(event);
            if (me->button() == Qt::LeftButton)
            {
                if (watched == m_statusMessageLbl && m_logDock)
                {
                    m_logDock->toggleView(true);
                    if (auto* area = m_logDock->dockAreaWidget())
                        area->setCurrentDockWidget(m_logDock);
                    m_logDock->raise();
                    if (m_outputInfoWindow)
                        m_outputInfoWindow->revealStructuredTablePane();
                    return true;
                }
                if (watched == m_statusFlyweightLbl && m_selectInfoDock)
                {
                    if (m_selectInfoWindow)
                        m_selectInfoWindow->refreshFromCurrentSelection(true);
                    m_selectInfoDock->toggleView(true);
                    if (auto* area = m_selectInfoDock->dockAreaWidget())
                        area->setCurrentDockWidget(m_selectInfoDock);
                    m_selectInfoDock->raise();
                    return true;
                }
            }
        }
        if (event && (event->type()==QEvent::KeyPress || event->type()==QEvent::ShortcutOverride)) {
            auto* target = qobject_cast<QWidget*>(watched);
            if (!target || target->window()!=this || QApplication::activeModalWidget()
                || QApplication::activePopupWidget() || MxInput::inEditor(target)
                || (target!=m_primaryViewport && target!=m_secondaryViewport &&
                    MxInput::inEditor(QApplication::focusWidget())))
                return QMainWindow::eventFilter(watched,event);
            auto* key = static_cast<QKeyEvent*>(event);
            const auto cmd = MxInput::lookup(key);
            const bool inView = target==m_primaryViewport || target==m_secondaryViewport;
            const bool sketch = m_session.activeSketch() && m_session.activeSketch()->isActiveInViewport();
            if (cmd >= MxInput::ToggleTree && (cmd != MxInput::Gizmo || inView)
                && !(sketch && cmd != MxInput::ToggleTree && cmd != MxInput::ToggleMouse)
                && !(qobject_cast<QAbstractItemView*>(target) && !key->modifiers() &&
                     key->key()>=Qt::Key_A && key->key()<=Qt::Key_Z)) {
                event->accept();
                if (event->type()==QEvent::ShortcutOverride || key->isAutoRepeat()) return true;
                using Nav = MxRender::ViewportNavigationPreset;
                switch (cmd) {
                case MxInput::ToggleTree:
                    if (m_treeDock) {
                        m_treeDock->toggleView(m_treeDock->isClosed());
                        if (!m_treeDock->isClosed()) m_treeDock->raise();
                    }
                    break;
                case MxInput::ToggleMouse:
                    setNavigationPreset(navigationPreset()==Nav::MiddleChordStyle ? m_previousNavigation : Nav::MiddleChordStyle);
                    break;
                case MxInput::Place: openComponentPlacement(this); break;
                case MxInput::Mate: openModelingCommandPanel(ModelingCommandKind::AssemblyMate); break;
                case MxInput::NewForce:
                    if (m_motionWorkbench) m_motionWorkbench->createDefaultEntity("scalarForces","CustomForce");
                    break;
                case MxInput::Gizmo:
                    setTransformGizmoEnabled(!m_session.transformGizmo.isEnabled());
                    break;
                default: break;
                }
                return true;
            }
        }
        if (event && event->type() == QEvent::KeyPress && m_primaryViewport)
        {
            MxRender::MxBgfxViewport* targetVp = m_session.activeViewport ? m_session.activeViewport : m_primaryViewport;
            if (targetVp && targetVp->isDynamicInputHudVisible())
            {
                QLineEdit* hudEdit = targetVp->dynamicInputHudEdit();
                if (watched != hudEdit && QApplication::focusWidget() != hudEdit)
                {
                    auto* ke = static_cast<QKeyEvent*>(event);
                    if (targetVp->routeKeyToDynamicInputHud(ke))
                        return true;
                }
            }
            if (m_session.activeSketch() && m_session.activeSketch()->isActiveInViewport())
            {
                QWidget* focusW = QApplication::focusWidget();
                const bool inTextWidget = qobject_cast<QLineEdit*>(focusW) != nullptr
                                       || qobject_cast<QAbstractSpinBox*>(focusW) != nullptr
                                       || qobject_cast<QTextEdit*>(focusW) != nullptr;
                if (!inTextWidget && focusW != m_primaryViewport && focusW != m_secondaryViewport)
                {
                    auto* ke = static_cast<QKeyEvent*>(event);
                    if (targetVp && targetVp->forwardSketchKeyPress(ke))
                        return true;
                }
            }
        }
        return QMainWindow::eventFilter(watched, event);
    }

    void MxMainWindow::showViewportContextMenu(const QPoint& globalPos)
    {
        auto* menu = new mUiMenu(this);
        menu->setAttribute(Qt::WA_DeleteOnClose, true);

        if (auto* sk = m_session.activeSketch(); sk && sk->isActiveInViewport())
        {
            menu->addAction(resIcon(QStringLiteral("caotu/jieshucaotu.png")), QStringLiteral("完成草图"), this, [this] {
                m_sketchWorkbench->activateInteractiveSketchTool(MxRender::SketchDrawTool::SelectAndDrag, false);
                m_sketchWorkbench->exitActiveSketch();
                unEditInfoWindow();
            });
            if (!sk->is3DSketch())
            {
                menu->addAction(resIcon(QStringLiteral("CenterMainWindow/qianshitu.png")), QStringLiteral("正视草图平面"), this, [this] {
                    m_sketchWorkbench->orientCameraToActiveSketch();
                });
                QAction* secAct = menu->addAction(resIcon(QStringLiteral("homepage/pouqiemian3x.png")), QStringLiteral("剖切草图前方实体"), this, [this] {
                    m_sketchWorkbench->toggleSketchPlaneSectionClip();
                });
                secAct->setCheckable(true);
                secAct->setChecked(m_sketchWorkbench->isSketchPlaneSectionClipped());

                menu->addSeparator();
                menu->addAction(resIcon(QStringLiteral("geometry/LineArcAndR.png")), QStringLiteral("连续轮廓"), this, [this] {
                    m_sketchWorkbench->activateInteractiveSketchTool(MxRender::SketchDrawTool::DrawProfile, false);
                    m_sketchWorkbench->openSketchToolPanel(MxRender::SketchDrawTool::DrawProfile);
                });
                menu->addAction(resIcon(QStringLiteral("caotu/yuan.png")), QStringLiteral("圆心直径画圆"), this, [this] {
                    m_sketchWorkbench->activateInteractiveSketchTool(MxRender::SketchDrawTool::DrawCircle, false);
                    m_sketchWorkbench->openSketchToolPanel(MxRender::SketchDrawTool::DrawCircle);
                });
                menu->addAction(resIcon(QStringLiteral("caotu/juxing.png")), QStringLiteral("矩形"), this, [this] {
                    m_sketchWorkbench->activateInteractiveSketchTool(MxRender::SketchDrawTool::DrawRectangle, false);
                    m_sketchWorkbench->openSketchToolPanel(MxRender::SketchDrawTool::DrawRectangle);
                });
                menu->addAction(resIcon(QStringLiteral("caotu/xian.png")), QStringLiteral("直线"), this, [this] {
                    m_sketchWorkbench->activateInteractiveSketchTool(MxRender::SketchDrawTool::DrawLine, false);
                    m_sketchWorkbench->openSketchToolPanel(MxRender::SketchDrawTool::DrawLine);
                });
                menu->addAction(resIcon(QStringLiteral("geometry/daoyuanjiao.png")), QStringLiteral("二维圆角"), this, [this] {
                    m_sketchWorkbench->activateInteractiveSketchTool(MxRender::SketchDrawTool::Fillet2D, false);
                    m_sketchWorkbench->openSketchToolPanel(MxRender::SketchDrawTool::Fillet2D);
                });
                menu->addAction(resIcon(QStringLiteral("geometry/quxiaocaijian.png")), QStringLiteral("快速修剪"), this, [this] {
                    m_sketchWorkbench->activateInteractiveSketchTool(MxRender::SketchDrawTool::QuickTrim, false);
                });
                menu->addAction(resIcon(QStringLiteral("geometry/lineExtend.png")), QStringLiteral("制作拐角"), this, [this] {
                    m_sketchWorkbench->activateInteractiveSketchTool(MxRender::SketchDrawTool::MakeCorner, false);
                });
                menu->addAction(resIcon(QStringLiteral("caotu/chicun.png")), QStringLiteral("快速尺寸"), this, [this] {
                    m_sketchWorkbench->activateInteractiveSketchTool(MxRender::SketchDrawTool::RapidDimension, false);
                    m_sketchWorkbench->openSketchToolPanel(MxRender::SketchDrawTool::RapidDimension);
                });

                QAction* autoDimAct = menu->addAction(QStringLiteral("创建曲线时自动标注尺寸"), this, [sk](bool on) {
                    sk->setAutoDimensionOnCreate(on);
                });
                autoDimAct->setCheckable(true);
                autoDimAct->setChecked(sk->autoDimensionOnCreate());

                if (!m_session.selectionState.sketchPreview.selectedSketchEntities.empty())
                {
                    menu->addSeparator();
                    menu->addAction(resIcon(QStringLiteral("geometry/zhongxian.png")), QStringLiteral("切换轮廓实线 / 参考构造线"), this, [this, sk] {
                        for (uint32_t eid : m_session.selectionState.sketchPreview.selectedSketchEntities)
                            sk->toggleEntityConstruction(eid);
                        MxRender::MxBgfxContext::instance().requestFrame();
                    });
                    menu->addAction(resIcon(QStringLiteral("BrowserTree/shanchu.png")), QStringLiteral("删除选中草图图元"), this, [this, sk] {
                        auto ids = m_session.selectionState.sketchPreview.selectedSketchEntities;
                        m_session.selectionState.sketchPreview.selectedSketchEntities.clear();
                        for (uint32_t eid : ids)
                            sk->solver().removeEntity(eid);
                        m_sketchWorkbench->solveActiveSketch();
                    });
                }

                menu->addSeparator();
                menu->addAction(resIcon(QStringLiteral("geometry/拉伸_大@3x.png")), QStringLiteral("直接拉伸当前草图…"), this, [this] {
                    m_sketchWorkbench->openSketchFeaturePanel(0);
                });
                menu->addAction(resIcon(QStringLiteral("geometry/旋转_大@3x.png")), QStringLiteral("直接旋转当前草图…"), this, [this] {
                    m_sketchWorkbench->openSketchFeaturePanel(1);
                });
            }
        }
        else
        {
            std::vector<uint32_t> targetIds;
            for (const auto& h : m_session.selectionState.selectedHits)
            {
                if (h.isValid() && h.instanceNodeId != 0 &&
                    std::find(targetIds.begin(), targetIds.end(), h.instanceNodeId) == targetIds.end())
                {
                    targetIds.push_back(h.instanceNodeId);
                }
            }
            if (targetIds.empty() && m_session.selectionState.hoveredHit.isValid() &&
                m_session.selectionState.hoveredHit.instanceNodeId != 0)
            {
                targetIds.push_back(m_session.selectionState.hoveredHit.instanceNodeId);
            }
            if (!targetIds.empty())
            {
                const MxGeo::AssemblyNode* firstNode = m_session.document.node(targetIds.front());
                const QString delLabel = (targetIds.size() == 1 && firstNode)
                    ? QStringLiteral("删除部件 %1").arg(firstNode->name)
                    : QStringLiteral("删除所选 %1 个部件").arg(targetIds.size());
                menu->addAction(resIcon(QStringLiteral("BrowserTree/shanchu.png")), delLabel, this, [this, targetIds] {
                    deleteAssemblyNodesWithUndo(targetIds);
                });
                if (targetIds.size() == 1 && firstNode && m_modelBrowser)
                {
                    const uint32_t singleId = targetIds.front();
                    menu->addAction(resIcon(firstNode->visible ? QStringLiteral("mSectionWindow/biyan@3x.png")
                                                               : QStringLiteral("mSectionWindow/kaiyan@3x.png")),
                                    firstNode->visible ? QStringLiteral("隐藏部件 %1").arg(firstNode->name)
                                                       : QStringLiteral("显示部件 %1").arg(firstNode->name),
                                    this, [this, singleId] {
                        m_modelBrowser->toggleNodeVisibilityWithUndo(singleId);
                    });
                }
                menu->addSeparator();
            }

            const int ctxSkIdx = (m_session.selectionState.hoveredFinishedSketchIndex >= 0)
                ? m_session.selectionState.hoveredFinishedSketchIndex
                : m_session.selectionState.selectedFinishedSketchIndex;
            if (ctxSkIdx >= 0 && ctxSkIdx < static_cast<int>(m_session.sketches.size()))
            {
                auto* finSk = m_session.sketches[static_cast<std::size_t>(ctxSkIdx)].get();
                if (finSk)
                {
                    m_session.selectionState.selectedFinishedSketchIndex = ctxSkIdx;
                    menu->addAction(resIcon(QStringLiteral("geometry/caotu.png")),
                                    QStringLiteral("编辑草图 %1…").arg(finSk->name()), this, [this, ctxSkIdx] {
                        m_sketchWorkbench->activateSketchByIndex(ctxSkIdx);
                        switchToPage(QStringLiteral("草图"));
                        m_sketchWorkbench->orientCameraToActiveSketch();
                        m_sketchWorkbench->openInteractiveSketchPanel(false);
                    });
                    if (!finSk->is3DSketch())
                    {
                        menu->addAction(resIcon(QStringLiteral("geometry/拉伸_大@3x.png")),
                                        QStringLiteral("拉伸 %1…").arg(finSk->name()), this, [this, ctxSkIdx] {
                            m_session.selectionState.selectedFinishedSketchIndex = ctxSkIdx;
                            openModelingCommandPanel(ModelingCommandKind::Extrude);
                        });
                        menu->addAction(resIcon(QStringLiteral("geometry/旋转_大@3x.png")),
                                        QStringLiteral("旋转 %1…").arg(finSk->name()), this, [this, ctxSkIdx] {
                            m_session.selectionState.selectedFinishedSketchIndex = ctxSkIdx;
                            openModelingCommandPanel(ModelingCommandKind::Revolve);
                        });
                    }
                    menu->addAction(resIcon(QStringLiteral("mSectionWindow/biyan@3x.png")),
                                    QStringLiteral("隐藏 %1").arg(finSk->name()), this, [this, ctxSkIdx] {
                        if (ctxSkIdx >= 0 && ctxSkIdx < static_cast<int>(m_session.sketches.size()))
                        {
                            m_session.sketches[static_cast<std::size_t>(ctxSkIdx)]->setVisible(false);
                            if (m_session.selectionState.selectedFinishedSketchIndex == ctxSkIdx)
                                m_session.selectionState.selectedFinishedSketchIndex = -1;
                            m_session.selectionState.hoveredFinishedSketchIndex = -1;
                            refreshAssemblyTree();
                            MxRender::MxBgfxContext::instance().requestFrame();
                        }
                    });
                    menu->addAction(resIcon(QStringLiteral("BrowserTree/shanchu.png")),
                                    QStringLiteral("删除草图 %1").arg(finSk->name()), this, [this, ctxSkIdx] {
                        m_sketchWorkbench->deleteSketchByIndex(ctxSkIdx);
                    });
                    menu->addSeparator();
                }
            }

            menu->addAction(resIcon(QStringLiteral("geometry/caotu.png")), QStringLiteral("创建草图…"), this, [this] {
                bool preSelectedFace = false;
                for (const auto& h : m_session.selectionState.selectedHits)
                    if (h.isValid() && h.topoKind == MxGeo::TopoKind::Face)
                        preSelectedFace = true;
                if (preSelectedFace)
                {
                    switchToPage(QStringLiteral("草图"));
                    m_sketchWorkbench->createNew2DSketch(0, true);
                    m_sketchWorkbench->activateInteractiveSketchTool(MxRender::SketchDrawTool::DrawProfile, false);
                    m_sketchWorkbench->openSketchToolPanel(MxRender::SketchDrawTool::DrawProfile);
                }
                else
                {
                    m_sketchWorkbench->openCreateSketchWizardPanel(false);
                }
            });
            menu->addSeparator();
            menu->addAction(resIcon(QStringLiteral("geometry/拉伸_大@3x.png")), QStringLiteral("拉伸…"), this, [this] {
                openModelingCommandPanel(ModelingCommandKind::Extrude);
            });
            menu->addAction(resIcon(QStringLiteral("choice/yuanzhumian3x.png")), QStringLiteral("孔特征…"), this, [this] {
                openModelingCommandPanel(ModelingCommandKind::Hole);
            });
            menu->addAction(resIcon(QStringLiteral("geometry/调整圆角_大@3x.png")), QStringLiteral("边倒圆…"), this, [this] {
                openModelingCommandPanel(ModelingCommandKind::EdgeBlend);
            });
            menu->addAction(resIcon(QStringLiteral("geometry/倒角_大@3x.png")), QStringLiteral("倒斜角…"), this, [this] {
                openModelingCommandPanel(ModelingCommandKind::EdgeChamfer);
            });
            menu->addAction(resIcon(QStringLiteral("geometry/移动面_大@3x.png")), QStringLiteral("移动 / 拉出面…"), this, [this] {
                openModelingCommandPanel(ModelingCommandKind::SyncPullFace);
            });
            menu->addSeparator();
            if (MxRender::MxBgfxViewport* activeVp = m_session.activeViewport ? m_session.activeViewport : m_primaryViewport)
            {
                QVector3D hitSurfPt;
                if (activeVp->pickSurfaceWorldPointAt(activeVp->lastContextMenuLocalPos(), hitSurfPt))
                {
                    menu->addAction(resIcon(QStringLiteral("CenterMainWindow/zidingyixuanzhuanzhongxin.png")),
                                    QStringLiteral("在此处设为旋转中心"), this, [this, hitSurfPt] {
                        setCustomRotationCenter(hitSurfPt, true);
                    });
                }
                menu->addAction(resIcon(QStringLiteral("CenterMainWindow/zidingyixuanzhuanzhongxin.png")),
                                QStringLiteral("拾取自定义旋转中心"), this, [activeVp] {
                    activeVp->beginPickCustomRotationCenter();
                });
                menu->addAction(resIcon(QStringLiteral("CenterMainWindow/moxingxuanzhuanzhongxin.png")),
                                QStringLiteral("恢复模型旋转中心"), this, [this] {
                    setRotationCenterMode(MxRender::RotationCenterMode::ModelCenter, true);
                });
                menu->addAction(resIcon(QStringLiteral("CenterMainWindow/shituxuanzhuanzhongxin.png")),
                                QStringLiteral("设为视图旋转中心"), this, [this] {
                    setRotationCenterMode(MxRender::RotationCenterMode::ViewCenter, true);
                });
                menu->addSeparator();
            }
            menu->addAction(resIcon(QStringLiteral("CenterMainWindow/zishiyingshitu.png")), QStringLiteral("自适应全部视图"), this, [this] {
                if (m_session.activeViewport) m_session.activeViewport->fitAll();
            });
            menu->addAction(resIcon(QStringLiteral("CenterMainWindow/zhouceshitu.png")), QStringLiteral("等轴测视图"), this, [this] {
                if (m_session.activeViewport) m_session.activeViewport->setStandardView(MxRender::StandardView::Isometric);
            });
        }

        ThemeManager::applyMenuStyle(menu);
        menu->popup(globalPos);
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

    // ==================== 壳层基础功能区（主页 | 显示 | 选择；其余业务页签均由各 Workbench 动态注册） ====================
    QWidget* MxMainWindow::buildShellRibbonBar(QWidget* parent)
    {
        auto* ribbon = new QWidget(parent);
        ribbon->setObjectName(QStringLiteral("mMenuWidget"));
        ribbon->setAutoFillBackground(true);
        ribbon->setAttribute(Qt::WA_StyledBackground, true);
        auto* rows = new QVBoxLayout(ribbon);
        rows->setContentsMargins(0, 0, 0, 0);
        rows->setSpacing(0);

        auto* topRow = new QWidget(ribbon);
        m_ribbonTopRow = topRow;
        topRow->setObjectName(QStringLiteral("mxRibbonTopRow"));
        topRow->setAutoFillBackground(true);
        topRow->setAttribute(Qt::WA_StyledBackground, true);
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

        auto* fileBtn = new mRibbonButton(mRibbonButton::Mode::Small, topRow);
        m_fileMenuBtn = fileBtn;
        fileBtn->setObjectName(QStringLiteral("FileButton"));
        fileBtn->setText(QStringLiteral("文件"));
        fileBtn->setToolTip(QStringLiteral("文件菜单：新建、打开、导入与导出模型、许可证管理、国产化审查与帮助手册"));
        fileBtn->setIcon(makeHamburgerMenuIcon(UiPalette::text()));
        auto* fileMenu = new mUiMenu(fileBtn);
        m_mainFileMenu = fileMenu;
        fileMenu->addAction(resIcon(QStringLiteral("homepage/xinjian.png")), QStringLiteral("新建空白工程"), this, &MxMainWindow::newEmptyProject);
        fileMenu->addAction(resIcon(QStringLiteral("homepage/dakai.png")),   QStringLiteral("打开工程或几何模型..."), this, &MxMainWindow::promptOpenProjectOrCadFile);
        auto* savePackage = fileMenu->addAction(resIcon("homepage/baocun.png"),"保存装配与运动工程包…",
            this,&MxMainWindow::promptSaveMotionPackage);
        savePackage->setObjectName("mxSaveMotionPackage");
        savePackage->setShortcut(QKeySequence::Save);
        savePackage->setAutoRepeat(false);
        savePackage->setToolTip("另存装配及运动模型，求解结果请单独导出");
        addAction(savePackage);
        fileMenu->addAction(resIcon(QStringLiteral("BrowserTree/moxing3x.png")), QStringLiteral("内置案例库..."), this, &MxMainWindow::openCaseLibraryDialog);
        fileMenu->addAction(resIcon(QStringLiteral("homepage/dakai3x.png")), QStringLiteral("打开案例库文件夹"), this, &MxMainWindow::openCaseLibraryFolder);
        auto* exercises=fileMenu->addAction(resIcon("BrowserTree/motion.png"),"试用练习...",this,[this] {
            std::unique_ptr<QDialog> dlg(MxUi::createCaseLibraryDialog(this,true));
            dlg->exec();
        });
        exercises->setObjectName("mxOpenMotionExercises");
        fileMenu->addAction(resIcon(QStringLiteral("BrowserTree/shanchusuoyou.png")), QStringLiteral("清空当前几何模型"), this, &MxMainWindow::clearAllGeometryModelsWithUndo);
        fileMenu->addSeparator();
        m_fileImportSubMenu = fileMenu->addMenu(resIcon(QStringLiteral("homepage/daoru3x.png")), QStringLiteral("导入"));
        m_fileExportSubMenu = fileMenu->addMenu(resIcon(QStringLiteral("homepage/daochu3x.png")), QStringLiteral("导出"));
        m_fileImportSubMenu->addAction(resIcon(QStringLiteral("homepage/dakai.png")), QStringLiteral("三维 CAD 几何与装配模型..."), this, [this] {
            const QString path = QFileDialog::getOpenFileName(
                this, QStringLiteral("导入国产或主流三维 CAD 模型与装配属性"), QString(),
                MxGeo::MxAssemblyDocument::supportedCadOpenDialogFilter());
            if (!path.isEmpty()) importCadFile(path, true);
        });
        m_fileExportSubMenu->addAction(resIcon(QStringLiteral("homepage/baocun.png")), QStringLiteral("STEP 装配模型..."), this, [this] {
            const QString path = QFileDialog::getSaveFileName(
                this, QStringLiteral("导出 STEP 装配模型"), QStringLiteral("assembly_export.step"),
                QStringLiteral("STEP 装配文件 (*.step *.stp)"));
            if (!path.isEmpty()) exportStepFile(path, 0);
        });
        m_fileExportSubMenu->addAction(resIcon(QStringLiteral("Mesh/ti.png")), QStringLiteral("有限元网格 INP 文件..."), this, [this] {
            const QString p = QFileDialog::getSaveFileName(
                this, QStringLiteral("导出有限元网格"), QStringLiteral("flexible_part_mesh.inp"),
                QStringLiteral("FEA Input (*.inp)"));
            if (!p.isEmpty()) exportSelectedPartMeshInp(p);
        });
        fileMenu->addSeparator();
        auto* camProjMenu = fileMenu->addMenu(resIcon(QStringLiteral("CenterMainWindow/zhouceshitu.png")), QStringLiteral("相机投影"));
        auto* projGroup = new QActionGroup(this);
        projGroup->setExclusive(true);
        m_actProjOrtho = camProjMenu->addAction(QStringLiteral("正交投影"), this, [this] { setCameraOrthographic(true); });
        m_actProjOrtho->setCheckable(true);
        m_actProjOrtho->setChecked(true);
        projGroup->addAction(m_actProjOrtho);
        m_actProjPersp = camProjMenu->addAction(QStringLiteral("透视投影"), this, [this] { setCameraOrthographic(false); });
        m_actProjPersp->setCheckable(true);
        projGroup->addAction(m_actProjPersp);
        ThemeManager::applyMenuStyle(camProjMenu);

        fileMenu->addAction(resIcon(QStringLiteral("homepage/shouxuanxiang.png")), QStringLiteral("首选项"),
                            this, [this] { openPreferencesDialog(0); });
        fileMenu->addSeparator();
        fileMenu->addAction(QStringLiteral("浅色主题"), this, [this] { switchUiTheme(0); });
        fileMenu->addAction(QStringLiteral("深色主题"), this, [this] { switchUiTheme(1); });
        fileMenu->addAction(QStringLiteral("护眼主题"), this, [this] { switchUiTheme(2); });
        fileMenu->addSeparator();
        fileMenu->addAction(resIcon(QStringLiteral("homepage/xukezheng.png")), QStringLiteral("许可证"),
                            this, &MxMainWindow::openLicenseManagerDialog);
        fileMenu->addAction(resIcon(QStringLiteral("BrowserTree/moxing3x.png")), QStringLiteral("国产化适配与合规审查..."),
                            this, &MxMainWindow::openDomesticComplianceDialog);
        fileMenu->addAction(resIcon(QStringLiteral("BrowserTree/motion.png")), QStringLiteral("用户操作手册..."),
                            this, &MxMainWindow::openHelpManualPdf);
        m_actAboutProduct = fileMenu->addAction(resIcon(QStringLiteral("关于_Motion.png")), QStringLiteral("关于 MxSim.Motion..."),
                                                this, &MxMainWindow::showAboutProductDialog);
        fileMenu->addSeparator();
        fileMenu->addAction(resIcon(QStringLiteral("homepage/tuichu.png")), QStringLiteral("退出"), this, &QWidget::close);
        ThemeManager::applyMenuStyle(fileMenu);
        fileBtn->setMenu(fileMenu);
        fileBtn->setHasArrow(false);
        fileBtn->setPopupMode(QToolButton::InstantPopup);
        topLay->addWidget(fileBtn);
        addTopSep();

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
            QObject::connect(b, &QToolButton::clicked, topRow, [fn] { fn(); });
            quickLay->addWidget(b);
            return b;
        };
        auto* viewBtn = new mRibbonButton(mRibbonButton::Mode::Small, topRow);
        viewBtn->setObjectName(QStringLiteral("ViewButton"));
        viewBtn->setToolButtonStyle(Qt::ToolButtonIconOnly);
        viewBtn->setIcon(resIcon(QStringLiteral("菜单栏设置.svg")));
        viewBtn->setIconSize(UiMetrics::quickIconSize());
        viewBtn->setFixedSize(UiMetrics::quickButtonSize(), UiMetrics::quickButtonSize());
        viewBtn->setToolTip(QStringLiteral("功能区显示与规划功能显隐设置"));
        auto* viewMenu = new mUiMenu(viewBtn);
        m_actHidePlannedFeatures = viewMenu->addAction(QStringLiteral("隐藏禁用规划功能"), this, [this](bool checked) {
            setHidePlannedFeatures(checked);
        });
        m_actHidePlannedFeatures->setCheckable(true);
        m_actHidePlannedFeatures->setChecked(m_hidePlannedFeatures);
        auto* actCollapseRibbon = viewMenu->addAction(QStringLiteral("折叠功能区工具栏"), this, [stack](bool checked) {
            stack->setVisible(!checked);
        });
        actCollapseRibbon->setCheckable(true);
        actCollapseRibbon->setChecked(false);
        ThemeManager::applyMenuStyle(viewMenu);
        viewBtn->setMenu(viewMenu);
        viewBtn->setHasArrow(false);
        viewBtn->setPopupMode(QToolButton::InstantPopup);
        quickLay->addWidget(viewBtn);

        makeQuickBtn("QuickNewBtn",  QStringLiteral("homepage/xinjian.png"), QStringLiteral("新建空白工程，快捷键 Ctrl+N"), [this] { newEmptyProject(); });
        makeQuickBtn("QuickOpenBtn", QStringLiteral("homepage/dakai.png"),   QStringLiteral("打开多体工程、算例包或三维 CAD 几何模型，快捷键 Ctrl+O"), [this] { promptOpenProjectOrCadFile(); });
        makeQuickBtn("QuickSaveBtn",QStringLiteral("homepage/baocun.png"),
                     QStringLiteral("保存装配与运动工程包   Ctrl+S"),[this] {
            promptSaveMotionPackage();
        });
        topLay->addLayout(quickLay);
        addTopSep();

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

        // 壳层自身仅创建 主页 | 显示 | 选择 三张宿主基础页，几何/草图/网格/多体全部经 IWorkbenchModule 插入于“显示”之前！
        const QStringList shellTabNames = {
            QStringLiteral("主页"),
            QStringLiteral("显示"),
            QStringLiteral("选择")
        };
        tabs->setResidentTabNames(shellTabNames);
        tabs->setSeparatorGroup({QStringLiteral("显示")});

        QList<RibbonPage*> pages;
        for (const QString& name : shellTabNames)
        {
            auto* page = new RibbonPage(stack);
            pages.push_back(page);
            m_ribbonPagesByName.insert(name, page);
            stack->addWidget(page);
            tabs->addTab(name);
        }
        connect(tabs, &QTabBar::currentChanged, stack, &QStackedWidget::setCurrentIndex);

        // --- 主页 ---
        {
            m_homeGroups.clear();
            mGroupWidget* gFile = addRibbonGroup(pages[0], QStringLiteral("文件"));
            m_homeGroups.push_back(gFile);
            addRibbonActionBtn(gFile, QStringLiteral("新建"), QStringLiteral("homepage/xinjian3x.png"), 0, 0, true, 2,
                               [this] { newEmptyProject(); },
                               QStringLiteral("新建空白几何与多体仿真工程，快捷键 Ctrl+N"));
            addRibbonActionBtn(gFile, QStringLiteral("打开"), QStringLiteral("homepage/dakai3x.png"),   0, 1, true, 2,
                               [this] { promptOpenProjectOrCadFile(); },
                               QStringLiteral("打开多体仿真工程或国产及主流三维 CAD 几何模型，快捷键 Ctrl+O"));
            addRibbonActionBtn(gFile,QStringLiteral("保存"),QStringLiteral("homepage/baocun3x.png"),0,2,false,1,
                [this] { promptSaveMotionPackage(); },QStringLiteral("保存装配与运动工程包   Ctrl+S\n求解结果请单独导出"));
            addRibbonActionBtn(gFile, QStringLiteral("另存网格"), QStringLiteral("homepage/lingcunwei3x.png"), 1, 2, false, 1, [this] {
                const QString p = QFileDialog::getSaveFileName(this, QStringLiteral("导出有限元网格"), QStringLiteral("flexible_part_mesh.inp"), QStringLiteral("FEA Input (*.inp)"));
                if (!p.isEmpty()) exportSelectedPartMeshInp(p);
            }, QStringLiteral("将所选部件有限元网格导出为 INP 文件"));
            addRibbonActionBtn(gFile, QStringLiteral("导入几何模型"), QStringLiteral("homepage/daoru3x.png"),  0, 3, false, 1, [this] {
                const QString p = QFileDialog::getOpenFileName(
                    this, QStringLiteral("导入三维 CAD 几何与装配模型"), QString(),
                    MxGeo::MxAssemblyDocument::supportedCadOpenDialogFilter());
                if (!p.isEmpty()) importCadFile(p, true);
            }, QStringLiteral("导入国产及主流三维 CAD 几何模型并自动映射部件层级、材料与装配约束"));
            addRibbonActionBtn(gFile, QStringLiteral("导出几何模型"), QStringLiteral("homepage/daochu3x.png"), 1, 3, false, 1, [this] {
                const QString p = QFileDialog::getSaveFileName(this, QStringLiteral("导出几何模型"), QStringLiteral("assembly_model.step"), QStringLiteral("STEP (*.step)"));
                if (!p.isEmpty()) exportStepFile(p, 0);
            }, QStringLiteral("导出当前装配体为 STEP 三维几何文件"));
            addRibbonActionBtn(gFile, QStringLiteral("案例库"), QStringLiteral("BrowserTree/moxing3x.png"), 0, 5, true, 2,
                               [this] { openCaseLibraryDialog(); },
                               QStringLiteral("浏览并加载内置多体动力学与机电液典型案例库，或打开本地案例库文件夹"));

            mGroupWidget* gTools = addRibbonGroup(pages[0], QStringLiteral("工具"));
            m_homeGroups.push_back(gTools);
            addRibbonActionBtn(gTools, QStringLiteral("测量"), QStringLiteral("geometry/jianju.png"),           0, 0, true,  2,
                               [this] { m_geometryWorkbench->openSpatialMeasurementPanel(); },
                               QStringLiteral("测量三维点、边、面或部件间的最小距离、夹角与几何属性"));
            addRibbonActionBtn(gTools, QStringLiteral("剖面"), QStringLiteral("homepage/poumian3x.png"),        0, 1, true,  2, [this] {
                if (m_session.activeViewport)
                    setSectionEnabled(!m_session.activeViewport->renderSettings().sectionEnabled);
            }, QStringLiteral("开启或关闭活动视口实时三维剖切面"));
            addRibbonActionBtn(gTools, QStringLiteral("首选项"), QStringLiteral("homepage/shouxuanxiang.png"),      0, 2, true,  2,
                               [this] { openPreferencesDialog(0); },
                               QStringLiteral("打开首选项配置交互风格、旋转中心、相机投影与界面外观"));
            addRibbonActionBtn(gTools, QStringLiteral("材料管理"), QStringLiteral("BrowserTree/cailiao3x.png"),     0, 3, true,  2,
                               [this] { openMaterialManagerPanel(0); },
                               QStringLiteral("打开工程材料管理与标准材料库面板，创建、修改或批量指派部件材料"));
            addRibbonActionBtn(gTools, QStringLiteral("删除模型"), QStringLiteral("BrowserTree/shanchu.png"),     0, 4, false, 1,
                               [this] { deleteSelectedModels(); },
                               QStringLiteral("删除当前选中的几何部件、草图或多体对象，快捷键 Delete"));
            addRibbonActionBtn(gTools, QStringLiteral("清空模型"), QStringLiteral("BrowserTree/shanchusuoyou.png"), 1, 4, false, 1,
                               [this] { clearAllGeometryModelsWithUndo(); },
                               QStringLiteral("清空工作区全部几何模型与网格，支持 Ctrl+Z 撤销"));
            addRibbonActionBtn(gTools, QStringLiteral("撤销"), QStringLiteral("homepage/gengxin.png"),           0, 5, false, 1,
                               [this] { if (m_session.undoStack.canUndo()) m_session.undoStack.undo(); },
                               QStringLiteral("撤销上一步建模或编辑操作，快捷键 Ctrl+Z"));
            addRibbonActionBtn(gTools, QStringLiteral("重做"), QStringLiteral("shuaxin3x.png"),                  1, 5, false, 1,
                               [this] { if (m_session.undoStack.canRedo()) m_session.undoStack.redo(); },
                               QStringLiteral("重做已撤销的操作，快捷键 Ctrl+Y"));

            mGroupWidget* gLayout = addRibbonGroup(pages[0], QStringLiteral("布局"));
            m_homeGroups.push_back(gLayout);
            addRibbonActionBtn(gLayout, QStringLiteral("管理布局"),   QStringLiteral("homepage/guanlibuju3x.png"),  0, 0, true, 2,
                               [this] { showLayoutManagerMenu(); },
                               QStringLiteral("切换停靠工作区窗口显隐与标准布局预设"));
            addRibbonActionBtn(gLayout, QStringLiteral("重置布局"),   QStringLiteral("homepage/chongzhibuju3x.png"),0, 1, true, 2,
                               [this] { applyWorkspaceLayoutPreset(0); },
                               QStringLiteral("恢复默认窗口停靠布局与标准分栏宽度"));
            addRibbonActionBtn(gLayout, QStringLiteral("浅色外观"),   QStringLiteral("homepage/bujuyi3x.png"),      0, 2, false, 1,
                               [this] { switchUiTheme(0); },
                               QStringLiteral("切换至浅色界面主题"));
            addRibbonActionBtn(gLayout, QStringLiteral("深色外观"),   QStringLiteral("homepage/bujuer3x.png"),      1, 2, false, 1,
                               [this] { switchUiTheme(1); },
                               QStringLiteral("切换至深色界面主题"));
            addRibbonActionBtn(gLayout, QStringLiteral("护眼外观"),   QStringLiteral("菜单栏设置.svg"),             0, 3, false, 1,
                               [this] { switchUiTheme(2); },
                               QStringLiteral("切换至低对比度护眼界面主题"));
            addRibbonActionBtn(gLayout, QStringLiteral("消息与曲线"), QStringLiteral("post/svg/log.svg"),           1, 3, false, 1, [this] {
                if (m_selectInfoDock) m_selectInfoDock->toggleView(true);
                if (m_logDock) { m_logDock->toggleView(true); m_logDock->raise(); }
                if (m_motionWorkbench && m_motionWorkbench->plotDock()) m_motionWorkbench->plotDock()->toggleView(true);
            }, QStringLiteral("显示底部信息输出窗口、选择信息窗口与响应曲线停靠窗"));
        }

        // --- 显示 ---
        {
            mGroupWidget* gMode = addRibbonGroup(pages[1], QStringLiteral("模型样式"));
            addRibbonActionBtn(gMode, QStringLiteral("着色带边"), QStringLiteral("CenterMainWindow/wanggemoxing.png"), 0, 0, true, 2, [this] {
                if (m_session.activeViewport) m_session.activeViewport->renderSettings().displayMode = MxRender::DisplayMode::ShadedWithEdges;
                emit viewportToolsChanged();
                MxRender::MxBgfxContext::instance().requestFrame();
            }, QStringLiteral("以实体着色叠加精确拓扑轮廓边模式显示模型"));
            addRibbonActionBtn(gMode, QStringLiteral("纯着色"), QStringLiteral("CenterMainWindow/lunkuoxian.png"), 0, 1, true, 2, [this] {
                if (m_session.activeViewport) m_session.activeViewport->renderSettings().displayMode = MxRender::DisplayMode::ShadedOnly;
                emit viewportToolsChanged();
                MxRender::MxBgfxContext::instance().requestFrame();
            }, QStringLiteral("以无轮廓边的光滑实体着色模式显示模型"));
            addRibbonActionBtn(gMode, QStringLiteral("线框模式"), QStringLiteral("CenterMainWindow/xiankuangmoxing.png"), 0, 2, false, 1, [this] {
                if (m_session.activeViewport) m_session.activeViewport->renderSettings().displayMode = MxRender::DisplayMode::Wireframe;
                emit viewportToolsChanged();
                MxRender::MxBgfxContext::instance().requestFrame();
            }, QStringLiteral("以纯拓扑边线框模式显示模型"));
            addRibbonActionBtn(gMode, QStringLiteral("消隐虚线"), QStringLiteral("CenterMainWindow/yincangxianmoxing.png"), 1, 2, false, 1, [this] {
                if (m_session.activeViewport) m_session.activeViewport->renderSettings().displayMode = MxRender::DisplayMode::HiddenLineDash;
                emit viewportToolsChanged();
                MxRender::MxBgfxContext::instance().requestFrame();
            }, QStringLiteral("以前景实线、遮挡边虚线的工程消隐模式显示模型"));

            mGroupWidget* gSec = addRibbonGroup(pages[1], QStringLiteral("视口与辅助显示"));
            addRibbonActionBtn(gSec, QStringLiteral("实时剖面"), QStringLiteral("homepage/poumian3x.png"), 0, 0, true, 2, [this] {
                if (m_session.activeViewport) setSectionEnabled(!m_session.activeViewport->renderSettings().sectionEnabled);
            }, QStringLiteral("切换三维实时剖切面显隐"));
            addRibbonActionBtn(gSec, QStringLiteral("基准网格"), QStringLiteral("BrowserTree/wangge3x.png"), 0, 1, false, 1, [this] {
                if (m_session.activeViewport)
                {
                    m_session.activeViewport->renderSettings().showGroundGrid = !m_session.activeViewport->renderSettings().showGroundGrid;
                    MxRender::MxBgfxContext::instance().requestFrame();
                }
            }, QStringLiteral("显示或隐藏三维视口基准地面网格"));
            addRibbonActionBtn(gSec, QStringLiteral("网格显隐"), QStringLiteral("CenterMainWindow/wanggexianshi3x.png"), 1, 1, false, 1, [this] {
                const bool cur = m_primaryViewport ? m_primaryViewport->renderSettings().showFiniteElementMesh : true;
                setShowFiniteElementMesh(!cur);
            }, QStringLiteral("显示或隐藏部件表面的有限元网格线"));
            addRibbonActionBtn(gSec, QStringLiteral("单视口"),     QStringLiteral("CenterMainWindow/1.svg"),      0, 2, false, 1,
                               [this] { setDualViewportVisible(false); },
                               QStringLiteral("切换为单三维主视口模式"));
            addRibbonActionBtn(gSec, QStringLiteral("双视口对照"), QStringLiteral("CenterMainWindow/2@纵分.svg"), 1, 2, false, 1,
                               [this] { setDualViewportVisible(true); },
                               QStringLiteral("开启主视口与右侧实时剖切视图双屏对照"));

            mGroupWidget* gCam = addRibbonGroup(pages[1], QStringLiteral("相机与投影"));
            addRibbonActionBtn(gCam, QStringLiteral("正交投影"), QStringLiteral("CenterMainWindow/qianshitu.png"),  0, 0, true, 2,
                               [this] { setCameraOrthographic(true); },
                               QStringLiteral("切换相机为工程正交平行投影模式"));
            addRibbonActionBtn(gCam, QStringLiteral("透视投影"), QStringLiteral("CenterMainWindow/zhouceshitu.png"),0, 1, true, 2,
                               [this] { setCameraOrthographic(false); },
                               QStringLiteral("切换相机为近大远小透视投影模式"));
            addRibbonActionBtn(gCam, QStringLiteral("相机设置"), QStringLiteral("菜单栏设置.svg"),                  0, 2, true, 2,
                               [this] { openPreferencesDialog(1); },
                               QStringLiteral("配置相机投影、基准网格、坐标轴与视口辅助元素"));
        }

        // --- 选择 ---
        {
            auto setFilterAll = [this](MxRender::PickFilterMode mode, const QString& label) {
                if (m_primaryViewport)   m_primaryViewport->setPickFilterMode(mode);
                if (m_secondaryViewport) m_secondaryViewport->setPickFilterMode(mode);
                if (m_statusPickLbl)     m_statusPickLbl->setText(QStringLiteral("拾取过滤：%1").arg(label));
            };
            mGroupWidget* gPick = addRibbonGroup(pages[2], QStringLiteral("拓扑拾取过滤"));
            addRibbonActionBtn(gPick, QStringLiteral("智能拾取"), QStringLiteral("CenterMainWindow/zhinengxuanze3x.png"), 0, 0, true,  2,
                               [setFilterAll] { setFilterAll(MxRender::PickFilterMode::SmartAll,   QStringLiteral("智能拾取：顶点优先于边与曲面")); },
                               QStringLiteral("按顶点优先于边与曲面的顺序自动拾取三维几何子拓扑"));
            addRibbonActionBtn(gPick, QStringLiteral("拾取面"),   QStringLiteral("CenterMainWindow/shiqumian3x.png"),     0, 1, false, 1,
                               [setFilterAll] { setFilterAll(MxRender::PickFilterMode::FaceOnly,   QStringLiteral("仅拾取曲面")); },
                               QStringLiteral("仅拾取三维几何曲面"));
            addRibbonActionBtn(gPick, QStringLiteral("拾取边"),   QStringLiteral("CenterMainWindow/shiqubian3x.png"),     1, 1, false, 1,
                               [setFilterAll] { setFilterAll(MxRender::PickFilterMode::EdgeOnly,   QStringLiteral("仅拾取边")); },
                               QStringLiteral("仅拾取三维几何拓扑边"));
            addRibbonActionBtn(gPick, QStringLiteral("拾取顶点"), QStringLiteral("CenterMainWindow/shiqudingdian3x.png"), 0, 2, false, 1,
                               [setFilterAll] { setFilterAll(MxRender::PickFilterMode::VertexOnly, QStringLiteral("仅拾取顶点")); },
                               QStringLiteral("仅拾取三维几何顶点"));
            addRibbonActionBtn(gPick, QStringLiteral("拾取部件"), QStringLiteral("CenterMainWindow/shiqubujian3x.png"),   1, 2, false, 1,
                               [setFilterAll] { setFilterAll(MxRender::PickFilterMode::PartOnly,   QStringLiteral("拾取整个部件")); },
                               QStringLiteral("按完整零件实例进行整体拾取"));

            mGroupWidget* gSmart = addRibbonGroup(pages[2], QStringLiteral("特征扩展"));
            addRibbonActionBtn(gSmart, QStringLiteral("同径孔阵列"), QStringLiteral("choice/yuanzhumian3x.png"), 0, 0, true, 2,
                               [this] { expandCoplanarHoleArraySelection(); },
                               QStringLiteral("由当前所选圆柱孔面自动扩展选中同平面等直径孔组"));
            addRibbonActionBtn(gSmart, QStringLiteral("清空选择"),   QStringLiteral("choice/clear.png"),         0, 1, true, 2, [this] {
                m_session.selectionState.selectedHits.clear();
                refreshPropertyAndSemanticPanels();
                MxRender::MxBgfxContext::instance().requestFrame();
            }, QStringLiteral("清空当前视口全部已选几何对象"));
            addRibbonActionBtn(gSmart, QStringLiteral("删除所选"),   QStringLiteral("BrowserTree/shanchu.png"),  0, 2, true, 2,
                               [this] { deleteSelectedModels(); },
                               QStringLiteral("删除当前选中的几何部件或特征对象"));
        }

        for (RibbonPage* page : pages)
        {
            for (mGroupWidget* grp : page->groups())
                grp->updateLayout();
            page->updateMenuGeometry();
        }
        return ribbon;
    }

    // ==================== QtADS 可停靠工作空间 ====================
    void MxMainWindow::buildDockWorkspace()
    {
        ads::CDockManager::setConfigFlag(ads::CDockManager::OpaqueSplitterResize, true);
        ads::CDockManager::setConfigFlag(ads::CDockManager::FocusHighlighting, false);
        ads::CDockManager::setConfigFlag(ads::CDockManager::AllTabsHaveCloseButton, false);

        m_dockManager = new ads::CDockManager(this);
        MechMainWindow::mFloatingDockFrameless::attach(m_dockManager);
        setCentralWidget(m_dockManager);

        m_primaryViewport = new MxRender::MxBgfxViewport(QStringLiteral("视图页 1"), this);
        m_primaryViewport->setDocument(&m_session.document);
        m_primaryViewport->setSharedSelection(&m_session.selectionState);

        m_primaryViewportDock = new ads::CDockWidget(QStringLiteral("视图页 1"));
        m_primaryViewportDock->setWidget(buildViewportContainer(m_primaryViewport, false), ads::CDockWidget::ForceNoScrollArea);
        m_primaryViewportDock->setFeature(ads::CDockWidget::DockWidgetClosable, false);
        ads::CDockAreaWidget* centerArea = m_dockManager->addDockWidget(ads::CenterDockWidgetArea, m_primaryViewportDock);

        m_secondaryViewport = new MxRender::MxBgfxViewport(QStringLiteral("剖切视图"), this);
        m_secondaryViewport->resize(680, 560);
        m_secondaryViewport->setDocument(&m_session.document);
        m_secondaryViewport->setSharedSelection(&m_session.selectionState);
        m_secondaryViewport->renderSettings().sectionEnabled = true;
        m_secondaryViewport->renderSettings().sectionNormal  = QVector3D(0.0f, -1.0f, 0.0f);
        m_secondaryViewport->renderSettings().sectionOffset  = 0.0f;

        m_secondaryViewportDock = new ads::CDockWidget(QStringLiteral("剖切视图"));
        m_secondaryViewportDock->setWidget(buildViewportContainer(m_secondaryViewport, true), ads::CDockWidget::ForceNoScrollArea);
        m_session.primaryViewport   = m_primaryViewport;
        m_session.secondaryViewport = m_secondaryViewport;
        m_session.activeViewport    = m_primaryViewport;

        m_outputInfoWindow = new MxOutputInfoWindow(this, this);
        m_logConsole = m_outputInfoWindow->consoleTextEdit();
        m_logDock = new ads::CDockWidget(QStringLiteral("信息输出"));
        m_logDock->setObjectName(QStringLiteral("dock_output_info"));
        m_logDock->setWidget(m_outputInfoWindow, ads::CDockWidget::ForceNoScrollArea);
        ads::CDockAreaWidget* bottomLogArea = m_dockManager->addDockWidget(ads::BottomDockWidgetArea, m_logDock, centerArea);

        m_selectInfoWindow = new MxSelectInfoWindow(m_session, this, this);
        m_selectInfoDock = new ads::CDockWidget(QStringLiteral("选择信息"));
        m_selectInfoDock->setObjectName(QStringLiteral("dock_select_info"));
        m_selectInfoDock->setWidget(m_selectInfoWindow, ads::CDockWidget::ForceNoScrollArea);
        if (bottomLogArea)
        {
            m_dockManager->addDockWidgetTabToArea(m_selectInfoDock, bottomLogArea);
            bottomLogArea->setCurrentDockWidget(m_logDock);
            m_dockManager->setSplitterSizes(bottomLogArea, {850, 210});
        }

        // 先布置底部信息区，再在上方视图区内左右分屏，输出和曲线保持全宽。
        m_dockManager->addDockWidget(ads::RightDockWidgetArea, m_secondaryViewportDock, centerArea);
        connect(m_secondaryViewportDock,&ads::CDockWidget::viewToggled,this,[this](bool visible) {
            if (!visible && m_session.activeViewport==m_secondaryViewport) m_session.activeViewport=m_primaryViewport;
            emit viewportToolsChanged();
        });
        m_secondaryViewportDock->toggleView(false);
        emit viewportToolsChanged();

        m_inspectorDock = new ads::CDockWidget(QStringLiteral("参数"));
        m_inspectorStack = new QStackedWidget(this);
        m_inspectorStack->setMinimumWidth(0);
        m_inspectorStack->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
        m_defaultInspectorWidget = m_defaultInspector->buildWidget(m_inspectorStack);
        clampPanelChildMinWidths(m_defaultInspectorWidget);
        m_inspectorStack->addWidget(m_defaultInspectorWidget);
        m_inspectorDock->setWidget(m_inspectorStack, ads::CDockWidget::ForceNoScrollArea);
        m_dockManager->addDockWidget(ads::LeftDockWidgetArea, m_inspectorDock);

        m_protoDock = new ads::CDockWidget(QStringLiteral("视图"));
        m_protoDock->setWidget(m_modelBrowser->buildViewSettingsPanel(this), ads::CDockWidget::ForceNoScrollArea);
        ads::CDockAreaWidget* leftBrowserArea = m_dockManager->addDockWidget(ads::LeftDockWidgetArea, m_protoDock);

        m_treeDock = new ads::CDockWidget(QStringLiteral("模型"));
        m_treeDock->setWidget(m_modelBrowser->buildAssemblyTreePanel(this), ads::CDockWidget::ForceNoScrollArea);
        m_dockManager->addDockWidgetTabToArea(m_treeDock, leftBrowserArea);
        leftBrowserArea->setCurrentDockWidget(m_treeDock);

        if (leftBrowserArea)
        {
            leftBrowserArea->setMinimumWidth(160);
            leftBrowserArea->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
        }
        if (auto* inspArea = m_inspectorDock->dockAreaWidget())
        {
            inspArea->setMinimumWidth(160);
            inspArea->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
        }

        for (auto* sp : m_dockManager->findChildren<QSplitter*>())
        {
            if (sp && sp->objectName() != QStringLiteral("mxOutputSplitter"))
                sp->setHandleWidth(5);
        }
        applyStandardDockColumnWidths(265, 250, 265);
        QTimer::singleShot(0, this, [this] {
            applyStandardDockColumnWidths(265, 250, 265);
        });
        updateViewportDockChrome();

        connect(m_dockManager, &ads::CDockManager::focusedDockWidgetChanged, this, [this] {
            updateViewportDockChrome();
        });

        MxPickTargetHub::instance().setViewportFilterSync([this](MxRender::PickFilterMode mode) {
            if (m_primaryViewport)   m_primaryViewport->setPickFilterMode(mode);
            if (m_secondaryViewport) m_secondaryViewport->setPickFilterMode(mode);
        });
        m_session.selectionState.hasActive3DPickReceiver = [this]() -> bool {
            return MxPickTargetHub::instance().hasActiveReceiver()
                || (m_motionWorkbench && m_motionWorkbench->hasActivePanelPickReceiver());
        };

        auto bindViewportSignals = [this](MxRender::MxBgfxViewport* vp) {
            connect(vp, &MxRender::MxBgfxViewport::viewportActivated, this, [this](MxRender::MxBgfxViewport* active) {
                m_session.activeViewport = active;
                if (m_defaultInspector && active)
                    m_defaultInspector->syncSectionCheckbox(active->renderSettings().sectionEnabled);
            });
            connect(vp, &MxRender::MxBgfxViewport::hoverHitChanged, this,
                    [this](const MxGeo::SmartPickHit& hit, int depth, int total) {
                if (!hit.isValid())
                {
                    if (m_statusPickLbl) m_statusPickLbl->setText(QStringLiteral("就绪"));
                }
                else
                {
                    const MxGeo::AssemblyNode* n = m_session.document.node(hit.instanceNodeId);
                    QString msg = QStringLiteral("%1 · %2")
                        .arg(n ? n->name : QStringLiteral("部件"), topoKindDisplayName(hit.topoKind));
                    if(m_session.selectionState.pickingAssemblyMate) {
                        if(hit.hasAnalyticInference) {
                            using Feature=MxGeo::AnalyticFeatureMeta::FeatureKind;
                            if(hit.worldFeature.kind==Feature::Sphere)msg+=" · 球心";
                            else if(hit.worldFeature.hasInferredAxis())msg+=" · 轴线";
                            else if(hit.worldFeature.kind==Feature::Plane)msg+=" · 平面";
                        }
                        if(total>1)msg+=QString(" · 候选 %1/%2").arg(depth).arg(total);
                    }
                    if (hit.hasAnalyticInference && hit.worldFeature.radius > 0.05)
                        msg += QStringLiteral(" · 直径 %1 mm").arg(hit.worldFeature.radius * 2.0, 0, 'f', 2);
                    if (m_statusPickLbl) m_statusPickLbl->setText(msg);
                }
                refreshPropertyAndSemanticPanels();
            });
            connect(vp, &MxRender::MxBgfxViewport::panelPickHitTriggered, this, [this, vp](const MxGeo::SmartPickHit& hit) {
                if (!hit.isValid())
                    return;
                const float exp = vp ? vp->renderSettings().explosionFactor : 0.0f;
                if (MxPickTargetHub::instance().dispatchViewportHit(m_session.document, hit, exp))
                {
                    MxRender::MxBgfxContext::instance().requestFrame();
                    return;
                }
                if (m_motionWorkbench && m_motionWorkbench->onViewportPickForActivePanel(hit))
                {
                    MxRender::MxBgfxContext::instance().requestFrame();
                    return;
                }
            });
            connect(vp, &MxRender::MxBgfxViewport::selectionChanged, this, [this, vp] {
                if (!m_session.selectionState.selectedHits.empty())
                {
                    const float exp = vp ? vp->renderSettings().explosionFactor : 0.0f;
                    if (MxPickTargetHub::instance().dispatchViewportHit(
                            m_session.document, m_session.selectionState.selectedHits.back(), exp))
                    {
                        MxRender::MxBgfxContext::instance().requestFrame();
                        return;
                    }
                    if (m_motionWorkbench &&
                        m_motionWorkbench->onViewportPickForActivePanel(m_session.selectionState.selectedHits.back()))
                    {
                        MxRender::MxBgfxContext::instance().requestFrame();
                        return;
                    }
                    m_modelBrowser->selectNodeById(m_session.selectionState.selectedHits.back().instanceNodeId);
                }
                m_geometryWorkbench->syncTransformGizmoToSelection();
                refreshPropertyAndSemanticPanels();
            });
            vp->setAssemblyDragPreview([this](uint32_t id,const QMatrix4x4& pose) {
                return previewGizmoPlacement(this,id,pose);
            });
            connect(vp, &MxRender::MxBgfxViewport::gizmoDragging, this, [this](const QString& liveStatus) {
                if (m_statusPickLbl)
                    m_statusPickLbl->setText(QStringLiteral("三维变换：%1，按住 Shift 步进吸附").arg(liveStatus));
            });
            connect(vp, &MxRender::MxBgfxViewport::gizmoTransformCommitted, this,
                    [this](uint32_t nodeId, const QMatrix4x4& startWorldMtx, const QMatrix4x4& finalWorldMtx) {
                const auto message=commitGizmoPlacement(this,nodeId,startWorldMtx,finalWorldMtx);
                if(!message.isEmpty())appendLog(message);
                if(m_statusPickLbl)m_statusPickLbl->setText(message);
            });
            connect(vp, &MxRender::MxBgfxViewport::sketchModified, this, [this] {
                if (auto* sk = m_session.activeSketch())
                {
                    if (m_statusPickLbl)
                        m_statusPickLbl->setText(QStringLiteral("草图状态：%1").arg(MxSketchWorkbench::formatCustomerSketchStatus(*sk)));
                }
                refreshPropertyAndSemanticPanels();
                refreshAssemblyTree();
            });
            connect(vp, &MxRender::MxBgfxViewport::sketchStatusMessage, this, [this](const QString& msg) {
                if (m_statusPickLbl) m_statusPickLbl->setText(msg);
            });
            connect(vp, &MxRender::MxBgfxViewport::sketchEntityPicked, this, [this](MxGcs::EntityId, bool) {
                m_sketchWorkbench->onViewportSketchEntityPicked();
            });
            connect(vp, &MxRender::MxBgfxViewport::finishedSketchClicked, this, [this](int skIdx) {
                if (skIdx >= 0 && skIdx < static_cast<int>(m_session.sketches.size()))
                {
                    if (m_modelBrowser)
                        m_modelBrowser->selectSketchByIndex(skIdx);
                    const auto* sk = m_session.sketches[static_cast<std::size_t>(skIdx)].get();
                    if (m_statusPickLbl && sk)
                        m_statusPickLbl->setText(QStringLiteral("已选中草图 %1，双击曲线可重返草图编辑，或直接执行拉伸与旋转建模").arg(sk->name()));
                }
            });
            connect(vp, &MxRender::MxBgfxViewport::finishedSketchDoubleClicked, this, [this](int skIdx) {
                if (skIdx >= 0 && skIdx < static_cast<int>(m_session.sketches.size()))
                {
                    m_sketchWorkbench->activateSketchByIndex(skIdx);
                    switchToPage(QStringLiteral("草图"));
                    m_sketchWorkbench->orientCameraToActiveSketch();
                    m_sketchWorkbench->openInteractiveSketchPanel(false);
                }
            });
            vp->setMiddleClickConfirmTarget([this]() -> QWidget* { return m_activeExtensionPanel; });
            connect(vp, &MxRender::MxBgfxViewport::middleClickConfirmRequested, this, [this] {
                if (auto* actPanel = qobject_cast<MxActionPanelFrame*>(m_activeExtensionPanel))
                {
                    if (actPanel->okButton() && actPanel->okButton()->isVisible() && actPanel->okButton()->isEnabled())
                        actPanel->okButton()->click();
                }
            });
            connect(vp, &MxRender::MxBgfxViewport::viewportContextMenuRequested, this, &MxMainWindow::showViewportContextMenu);
            connect(vp, &MxRender::MxBgfxViewport::deleteSelectionRequested, this, &MxMainWindow::deleteSelectedModels);
            connect(vp, &MxRender::MxBgfxViewport::statusHintRequested, this, [this](const QString& msg) {
                if (m_statusPickLbl)
                    m_statusPickLbl->setText(msg);
            });
            connect(vp, &MxRender::MxBgfxViewport::rotationCenterChanged, this,
                    [this, vp](MxRender::RotationCenterMode mode, const QVector3D& piv) {
                for (MxRender::MxBgfxViewport* other : {m_primaryViewport, m_secondaryViewport})
                {
                    if (other && other != vp)
                    {
                        other->renderSettings().rotationCenterMode = mode;
                        if (mode == MxRender::RotationCenterMode::CustomCenter)
                        {
                            other->renderSettings().customRotationCenterWorld = piv;
                            other->renderSettings().hasCustomRotationCenter = true;
                        }
                    }
                }
                syncRotationCenterButtonsUi();
                saveUserPreferences();
            });
        };
        bindViewportSignals(m_primaryViewport);
        bindViewportSignals(m_secondaryViewport);
    }

    void MxMainWindow::updateViewportDockChrome()
    {
        auto syncAreaTitle = [](ads::CDockWidget* dw) {
            if (!dw) return;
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

        auto* topStrip = new ViewportToolStrip(host);
        auto* barLay = new QHBoxLayout(topStrip);
        barLay->setContentsMargins(5, 2, 6, 2);
        barLay->setSpacing(1);

        auto addIconBtn = [&](const QString& iconRel, const QString& tip, bool checkable = false) -> QToolButton* {
            auto* b = new QToolButton(topStrip);
            b->setObjectName(QStringLiteral("mxVpIconBtn"));
            b->setToolButtonStyle(Qt::ToolButtonIconOnly);
            b->setIcon(resIcon(iconRel));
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
            barLay->addWidget(sep);
        };

        connect(addIconBtn(QStringLiteral("CenterMainWindow/zishiyingshitu.png"), QStringLiteral("适应窗口")),
                &QToolButton::clicked, viewport, &MxRender::MxBgfxViewport::fitAll);
        connect(addIconBtn(QStringLiteral("CenterMainWindow/suoxiaoyibei.png"), QStringLiteral("缩小视图")),
                &QToolButton::clicked, viewport, [viewport] {
            viewport->camera().zoomAtPixel(-1.6f, viewport->width() * 0.5f, viewport->height() * 0.5f, viewport->width(), viewport->height());
            emit viewport->cameraChanged();
            MxRender::MxBgfxContext::instance().requestFrame();
        });
        connect(addIconBtn(QStringLiteral("CenterMainWindow/fangdayibei.png"), QStringLiteral("放大视图")),
                &QToolButton::clicked, viewport, [viewport] {
            viewport->camera().zoomAtPixel(1.6f, viewport->width() * 0.5f, viewport->height() * 0.5f, viewport->width(), viewport->height());
            emit viewport->cameraChanged();
            MxRender::MxBgfxContext::instance().requestFrame();
        });
        addBarSep();

        auto* btnRotModel  = addIconBtn(QStringLiteral("CenterMainWindow/moxingxuanzhuanzhongxin.png"),
                                        QStringLiteral("模型旋转中心：围绕可见装配模型几何中心旋转视图"), true);
        auto* btnRotCustom = addIconBtn(QStringLiteral("CenterMainWindow/zidingyixuanzhuanzhongxin.png"),
                                        QStringLiteral("自定义旋转中心：点击三维模型表面、边或顶点指定旋转轴心"), true);
        auto* btnRotView   = addIconBtn(QStringLiteral("CenterMainWindow/shituxuanzhuanzhongxin.png"),
                                        QStringLiteral("视图旋转中心：围绕当前视口屏幕中心旋转视图"), true);
        btnRotModel->setChecked(true);
        m_vpRotModelBtns.push_back(btnRotModel);
        m_vpRotCustomBtns.push_back(btnRotCustom);
        m_vpRotViewBtns.push_back(btnRotView);
        connect(btnRotModel, &QToolButton::clicked, this, [this] {
            setRotationCenterMode(MxRender::RotationCenterMode::ModelCenter, true);
        });
        connect(btnRotCustom, &QToolButton::clicked, this, [this, viewport] {
            syncRotationCenterButtonsUi();
            viewport->beginPickCustomRotationCenter();
        });
        connect(btnRotView, &QToolButton::clicked, this, [this] {
            setRotationCenterMode(MxRender::RotationCenterMode::ViewCenter, true);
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

        connect(addIconBtn(QStringLiteral("CenterMainWindow/qianshitu.png"),  QStringLiteral("前视图")),   &QToolButton::clicked, viewport, [viewport] { viewport->setStandardView(MxRender::StandardView::Front); });
        connect(addIconBtn(QStringLiteral("CenterMainWindow/houshitu.png"),   QStringLiteral("后视图")),   &QToolButton::clicked, viewport, [viewport] { viewport->setStandardView(MxRender::StandardView::Back); });
        connect(addIconBtn(QStringLiteral("CenterMainWindow/zuoshitu.png"),   QStringLiteral("左视图")),   &QToolButton::clicked, viewport, [viewport] { viewport->setStandardView(MxRender::StandardView::Left); });
        connect(addIconBtn(QStringLiteral("CenterMainWindow/youshitu.png"),   QStringLiteral("右视图")),   &QToolButton::clicked, viewport, [viewport] { viewport->setStandardView(MxRender::StandardView::Right); });
        connect(addIconBtn(QStringLiteral("CenterMainWindow/shangshitu.png"), QStringLiteral("俯视图")),   &QToolButton::clicked, viewport, [viewport] { viewport->setStandardView(MxRender::StandardView::Top); });
        connect(addIconBtn(QStringLiteral("CenterMainWindow/xiashitu.png"),   QStringLiteral("仰视图")),   &QToolButton::clicked, viewport, [viewport] { viewport->setStandardView(MxRender::StandardView::Bottom); });
        connect(addIconBtn(QStringLiteral("CenterMainWindow/zhouceshitu.png"), QStringLiteral("等轴测视图")), &QToolButton::clicked, viewport, [viewport] { viewport->setStandardView(MxRender::StandardView::Isometric); });
        addBarSep();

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

        auto* btnGizmo = addIconBtn(QStringLiteral("geometry/移动_小@3x.png"), QStringLiteral("移动与旋转"), true);
        connect(btnGizmo, &QToolButton::clicked, this, [this] {
            setTransformGizmoEnabled(!m_session.transformGizmo.isEnabled());
        });

        barLay->addStretch(1);
        addBarSep();

        auto* pickCombo = new QComboBox(topStrip);
        pickCombo->setObjectName(QStringLiteral("mxVpToolbarCombo"));
        pickCombo->setProperty("mxPickerModes",true);
        pickCombo->setToolTip(QStringLiteral("切换当前视口三维几何拓扑拾取过滤模式"));
        pickCombo->addItem(resIcon(QStringLiteral("CenterMainWindow/zhinengxuanze3x.png")), QStringLiteral("智能拾取"));
        pickCombo->addItem(resIcon(QStringLiteral("CenterMainWindow/shiqumian3x.png")),     QStringLiteral("拾取曲面"));
        pickCombo->addItem(resIcon(QStringLiteral("CenterMainWindow/shiqubian3x.png")),     QStringLiteral("拾取拓扑边"));
        pickCombo->addItem(resIcon(QStringLiteral("CenterMainWindow/shiqudingdian3x.png")), QStringLiteral("拾取顶点"));
        pickCombo->addItem(resIcon(QStringLiteral("CenterMainWindow/shiqubujian3x.png")),   QStringLiteral("拾取部件"));
        const QList<MxRender::PickFilterMode> modes = {
            MxRender::PickFilterMode::SmartAll, MxRender::PickFilterMode::FaceOnly,
            MxRender::PickFilterMode::EdgeOnly, MxRender::PickFilterMode::VertexOnly, MxRender::PickFilterMode::PartOnly
        };
        const auto refreshFilter = [=] {
            QSignalBlocker hold(pickCombo);
            pickCombo->setCurrentIndex(modes.indexOf(viewport->pickFilterMode()));
        };
        connect(pickCombo,qOverload<int>(&QComboBox::currentIndexChanged),viewport,[=](int i) {
            if (i>=0 && i<modes.size()) viewport->setPickFilterMode(modes.at(i));
        });
        connect(viewport,&MxRender::MxBgfxViewport::pickFilterChanged,pickCombo,refreshFilter);
        refreshFilter();
        barLay->addWidget(pickCombo);
        barLay->addSpacing(4);

        auto* projCombo = new QComboBox(topStrip);
        projCombo->setObjectName(QStringLiteral("mxVpToolbarCombo"));
        projCombo->setProperty("mxProjectionModes",true);
        projCombo->setToolTip(QStringLiteral("切换三维视口正交投影或透视投影"));
        projCombo->addItem(QStringLiteral("正交投影"));
        projCombo->addItem(QStringLiteral("透视投影"));
        projCombo->setCurrentIndex(m_cameraOrthographic ? 0 : 1);
        if (isSecondarySectionView) m_secondaryVpProjCombo = projCombo;
        else                        m_primaryVpProjCombo   = projCombo;
        connect(projCombo, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int idx) {
            setCameraOrthographic(idx == 0);
        });
        barLay->addWidget(projCombo);
        barLay->addSpacing(4);

        auto* splitBtn = addIconBtn(QStringLiteral("CenterMainWindow/1.svg"),"打开剖切对照视口");
        splitBtn->setProperty("mxViewSplit",true);
        connect(splitBtn,&QToolButton::clicked,this,[this] {
            setDualViewportVisible(m_secondaryViewportDock && m_secondaryViewportDock->isClosed());
        });
        const auto sync = [=] {
            const bool dual = m_secondaryViewportDock && !m_secondaryViewportDock->isClosed();
            if (!splitBtn->property("dual").isValid() || dual!=splitBtn->property("dual").toBool()) {
                splitBtn->setProperty("dual",dual);
                splitBtn->setIcon(resIcon(dual ? "CenterMainWindow/2@纵分.svg" : "CenterMainWindow/1.svg"));
                MxCommandIcon::prepare(splitBtn);
                splitBtn->setToolTip(dual ? "关闭剖切对照视口" : "打开剖切对照视口");
            }
            const auto& settings = viewport->renderSettings();
            const auto check = [](QToolButton* b,bool value) {
                const QSignalBlocker guard(b);
                b->setChecked(value);
            };
            check(btnSection,settings.sectionEnabled);
            check(btnWire,settings.displayMode==MxRender::DisplayMode::Wireframe);
            check(btnShadeEdge,settings.displayMode==MxRender::DisplayMode::ShadedWithEdges);
            check(btnShaded,settings.displayMode==MxRender::DisplayMode::ShadedOnly);
            check(btnHlr,settings.displayMode==MxRender::DisplayMode::HiddenLineDash);
            check(btnMeshVis,settings.showFiniteElementMesh);
            check(btnGizmo,m_session.transformGizmo.isEnabled());
        };
        connect(this,&MxMainWindow::viewportToolsChanged,topStrip,sync);
        connect(this,&MxMainWindow::viewportMetricsChanged,topStrip,&ViewportToolStrip::refresh);
        topStrip->finish(barLay,pickCombo,projCombo,splitBtn);
        sync();

        lay->addWidget(topStrip);
        lay->addWidget(viewport, 1);
        return host;
    }

    // ==================== 文档重置、模型删除、CAD 读写、主题、相机、布局与截图合成 ====================
    void MxMainWindow::newEmptyProject()
    {
        if (m_sketchWorkbench && m_session.activeSketch())
            m_sketchWorkbench->exitActiveSketch();

        m_session.selectionState.hoveredHit = MxGeo::SmartPickHit{};
        m_session.selectionState.selectedHits.clear();
        m_session.selectionState.tempTopoHighlights.clear();
        m_session.selectionState.hasActivePickerPoint = false;
        m_session.selectionState.activeMeasurement = MxGeo::MinDistanceMeasurement{};
        m_session.selectionState.activeSketch = nullptr;
        m_session.selectionState.featurePreview.clear();
        m_session.selectionState.partSurfaceHighlights.clear();
        m_session.selectionState.selectedFinishedSketchIndex = -1;
        m_session.selectionState.hoveredFinishedSketchIndex  = -1;
        m_session.sketches.clear();
        m_session.activeSketchIndex = -1;
        m_session.clearAllMeshesDirect();
        m_session.transformGizmo.setEnabled(false);
        m_session.transformGizmo.clearTargetNode();
        m_session.undoStack.clear();
        m_session.postRenderState.clearPostResults();
        if (m_motionWorkbench)
            m_motionWorkbench->clearModel(1);
        MxPlugin::MxPluginHostImpl::instance().clearAllPluginsModelData(1);
        if (m_activeExtensionPanel)
            unEditInfoWindow();

        m_session.document.resetToEmptyAssembly(QStringLiteral("新建装配总成"));
        m_session.selectionState.activeAssemblyId=0;
        MxRender::MxBgfxContext::instance().syncDocumentGpuCache(m_session.document);

        if (m_primaryViewport)
        {
            m_primaryViewport->renderSettings().explosionFactor = 0.0f;
            m_primaryViewport->renderSettings().hasCustomRotationCenter = false;
            m_primaryViewport->setRotationCenterMode(MxRender::RotationCenterMode::ModelCenter);
            m_primaryViewport->fitAll();
        }
        if (m_secondaryViewport)
        {
            m_secondaryViewport->renderSettings().explosionFactor = 0.0f;
            m_secondaryViewport->renderSettings().hasCustomRotationCenter = false;
            m_secondaryViewport->setRotationCenterMode(MxRender::RotationCenterMode::ModelCenter);
            m_secondaryViewport->fitAll();
        }
        syncRotationCenterButtonsUi();

        if (m_outputInfoWindow)
            m_outputInfoWindow->clearAllStructuredEntries();
        refreshAssemblyTree();
        if (m_modelBrowser)
            m_modelBrowser->selectNodeById(m_session.document.rootNodeId());
        refreshPropertyAndSemanticPanels();

        if (m_statusPickLbl)      m_statusPickLbl->setText(QStringLiteral("就绪"));
        if (m_statusFlyweightLbl) m_statusFlyweightLbl->setText(QStringLiteral("选择: 无"));

        appendLog(QStringLiteral("新建工程：已创建空白几何与多体仿真工作区"));
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    bool MxMainWindow::deleteAssemblyNodesWithUndo(const std::vector<uint32_t>& nodeIds)
    {
        std::vector<uint32_t> cleanIds;
        bool includesRoot = false;
        for (uint32_t id : nodeIds)
        {
            if (id == 0 || !m_session.document.node(id))
                continue;
            if (id == m_session.document.rootNodeId())
                includesRoot = true;
            if (std::find(cleanIds.begin(), cleanIds.end(), id) == cleanIds.end())
                cleanIds.push_back(id);
        }
        if (cleanIds.empty())
            return false;
        if (includesRoot)
            return clearAllGeometryModelsWithUndo();

        QStringList removedLabels;
        for (uint32_t id : cleanIds)
        {
            if (const auto* n = m_session.document.node(id))
                removedLabels.push_back(n->name);
        }

        const MxGeo::AssemblyDocumentSnapshot prevDocSnap = m_session.document.captureSnapshot();
        const auto prevInstMeshes = m_session.instanceMeshes;
        const auto prevMeshes     = m_session.prototypeMeshes;
        const auto prevExclNodes  = m_session.protoMeshExcludedNodes;
        const MotionOcc::NativeMotionDocument prevMotionDoc = m_motionWorkbench
            ? m_motionWorkbench->motionDocument()
            : MotionOcc::NativeMotionDocument{};

        MxGeo::MxAssemblyDocument scratchDoc;
        scratchDoc.restoreSnapshot(prevDocSnap);
        std::vector<uint32_t> removedNodes;
        std::vector<uint32_t> orphanedProtos;
        if (!scratchDoc.removeNodesAndSubtrees(cleanIds, &removedNodes, &orphanedProtos) || removedNodes.empty())
            return false;

        const MxGeo::AssemblyDocumentSnapshot nextDocSnap = scratchDoc.captureSnapshot();
        auto nextInstMeshes = prevInstMeshes;
        auto nextMeshes     = prevMeshes;
        auto nextExclNodes  = prevExclNodes;
        for (uint32_t rnid : removedNodes)
        {
            nextInstMeshes.erase(rnid);
            nextExclNodes.erase(rnid);
        }
        for (uint32_t pid : orphanedProtos)
            nextMeshes.erase(pid);

        MotionOcc::NativeMotionDocument nextMotionDoc = prevMotionDoc;
        if (m_motionWorkbench)
            MxMotionUi::MxMotionWorkbench::unbindRemovedAssemblyNodes(nextMotionDoc, removedNodes);

        if (m_activeExtensionPanel)
            unEditInfoWindow();

        const QString undoTitle = (removedLabels.size() == 1)
            ? QStringLiteral("删除模型: %1").arg(removedLabels.front())
            : QStringLiteral("删除 %1 个模型节点").arg(removedLabels.size());

        auto applyWorkspaceSnap = [this](const MxGeo::AssemblyDocumentSnapshot& docSnap,
                                         const std::unordered_map<uint32_t, MxMesh::PartMeshData>& instMeshSnap,
                                         const std::unordered_map<uint32_t, MxMesh::PartMeshData>& meshSnap,
                                         const std::unordered_set<uint32_t>& exclSnap,
                                         const MotionOcc::NativeMotionDocument& motionSnap) {
            m_session.document.restoreSnapshot(docSnap);
            m_session.instanceMeshes         = instMeshSnap;
            m_session.prototypeMeshes        = meshSnap;
            m_session.protoMeshExcludedNodes = exclSnap;
            m_session.selectionState.hoveredHit = MxGeo::SmartPickHit{};
            m_session.selectionState.selectedHits.clear();
            m_session.selectionState.activeMeasurement = MxGeo::MinDistanceMeasurement{};
            m_session.selectionState.featurePreview.clear();
            m_session.selectionState.partSurfaceHighlights.clear();
            m_session.transformGizmo.setEnabled(false);
            m_session.transformGizmo.clearTargetNode();

            MxRender::MxBgfxContext::instance().syncDocumentGpuCache(m_session.document);
            if (m_motionWorkbench)
                m_motionWorkbench->applyMotionDocumentDirect(motionSnap);
            refreshAssemblyTree();
            if (m_modelBrowser)
                m_modelBrowser->selectNodeById(m_session.document.rootNodeId());
            refreshPropertyAndSemanticPanels();
            MxRender::MxBgfxContext::instance().requestFrame();
        };

        m_session.undoStack.push(
            undoTitle,
            [applyWorkspaceSnap, nextDocSnap, nextInstMeshes, nextMeshes, nextExclNodes, nextMotionDoc] {
                applyWorkspaceSnap(nextDocSnap, nextInstMeshes, nextMeshes, nextExclNodes, nextMotionDoc);
            },
            [applyWorkspaceSnap, prevDocSnap, prevInstMeshes, prevMeshes, prevExclNodes, prevMotionDoc] {
                applyWorkspaceSnap(prevDocSnap, prevInstMeshes, prevMeshes, prevExclNodes, prevMotionDoc);
            });

        appendLog(QStringLiteral("删除模型：已删除 %1，共移除 %2 个节点，可按 Ctrl+Z 撤销")
                  .arg(removedLabels.join(QStringLiteral("、")))
                  .arg(removedNodes.size()));
        return true;
    }

    bool MxMainWindow::clearAllGeometryModelsWithUndo()
    {
        if (m_session.document.totalLeafInstanceCount() == 0 &&
            m_session.document.nodes().size() <= 1 &&
            m_session.document.datums().empty() &&
            m_session.document.assemblyMates().empty() &&
            !m_session.hasAnyMesh())
        {
            return false;
        }

        const MxGeo::AssemblyDocumentSnapshot prevDocSnap = m_session.document.captureSnapshot();
        const auto prevInstMeshes = m_session.instanceMeshes;
        const auto prevMeshes     = m_session.prototypeMeshes;
        const auto prevExclNodes  = m_session.protoMeshExcludedNodes;
        const MotionOcc::NativeMotionDocument prevMotionDoc = m_motionWorkbench
            ? m_motionWorkbench->motionDocument()
            : MotionOcc::NativeMotionDocument{};

        std::vector<uint32_t> allNodeIds;
        for (const auto& nd : m_session.document.nodes())
            allNodeIds.push_back(nd.nodeId);

        const QString prevRootName = (m_session.document.rootNodeId() != 0 && m_session.document.node(m_session.document.rootNodeId()))
            ? m_session.document.node(m_session.document.rootNodeId())->name
            : QStringLiteral("新建装配总成");

        MxGeo::MxAssemblyDocument emptyDoc;
        emptyDoc.resetToEmptyAssembly(prevRootName);
        const MxGeo::AssemblyDocumentSnapshot nextDocSnap = emptyDoc.captureSnapshot();
        const std::unordered_map<uint32_t, MxMesh::PartMeshData> nextInstMeshes;
        const std::unordered_map<uint32_t, MxMesh::PartMeshData> nextMeshes;
        const std::unordered_set<uint32_t> nextExclNodes;

        MotionOcc::NativeMotionDocument nextMotionDoc = prevMotionDoc;
        if (m_motionWorkbench)
            MxMotionUi::MxMotionWorkbench::unbindRemovedAssemblyNodes(nextMotionDoc, allNodeIds);

        if (m_activeExtensionPanel)
            unEditInfoWindow();

        auto applyWorkspaceSnap = [this](const MxGeo::AssemblyDocumentSnapshot& docSnap,
                                         const std::unordered_map<uint32_t, MxMesh::PartMeshData>& instMeshSnap,
                                         const std::unordered_map<uint32_t, MxMesh::PartMeshData>& meshSnap,
                                         const std::unordered_set<uint32_t>& exclSnap,
                                         const MotionOcc::NativeMotionDocument& motionSnap) {
            m_session.document.restoreSnapshot(docSnap);
            m_session.instanceMeshes         = instMeshSnap;
            m_session.prototypeMeshes        = meshSnap;
            m_session.protoMeshExcludedNodes = exclSnap;
            m_session.selectionState.hoveredHit = MxGeo::SmartPickHit{};
            m_session.selectionState.selectedHits.clear();
            m_session.selectionState.activeMeasurement = MxGeo::MinDistanceMeasurement{};
            m_session.selectionState.featurePreview.clear();
            m_session.selectionState.partSurfaceHighlights.clear();
            m_session.transformGizmo.setEnabled(false);
            m_session.transformGizmo.clearTargetNode();

            MxRender::MxBgfxContext::instance().syncDocumentGpuCache(m_session.document);
            if (m_motionWorkbench)
                m_motionWorkbench->applyMotionDocumentDirect(motionSnap);
            refreshAssemblyTree();
            if (m_modelBrowser)
                m_modelBrowser->selectNodeById(m_session.document.rootNodeId());
            refreshPropertyAndSemanticPanels();
            MxRender::MxBgfxContext::instance().requestFrame();
        };

        m_session.undoStack.push(
            QStringLiteral("清空全部几何模型"),
            [applyWorkspaceSnap, nextDocSnap, nextInstMeshes, nextMeshes, nextExclNodes, nextMotionDoc] {
                applyWorkspaceSnap(nextDocSnap, nextInstMeshes, nextMeshes, nextExclNodes, nextMotionDoc);
            },
            [applyWorkspaceSnap, prevDocSnap, prevInstMeshes, prevMeshes, prevExclNodes, prevMotionDoc] {
                applyWorkspaceSnap(prevDocSnap, prevInstMeshes, prevMeshes, prevExclNodes, prevMotionDoc);
            });

        appendLog(QStringLiteral("清空模型：已清空工作区全部几何部件与有限元网格，可按 Ctrl+Z 撤销恢复"));
        return true;
    }

    bool MxMainWindow::deleteSelectedModels()
    {
        if (auto* sk = m_session.activeSketch(); sk && sk->isActiveInViewport())
        {
            auto& selEnts = m_session.selectionState.sketchPreview.selectedSketchEntities;
            if (!selEnts.empty())
            {
                const auto ids = selEnts;
                selEnts.clear();
                for (uint32_t eid : ids)
                    sk->solver().removeEntity(eid);
                if (m_sketchWorkbench)
                    m_sketchWorkbench->solveActiveSketch();
                return true;
            }
            return false;
        }

        if (!m_session.selectionState.selectedHits.empty())
        {
            std::vector<uint32_t> hitNodes;
            for (const auto& h : m_session.selectionState.selectedHits)
            {
                if (h.isValid() && h.instanceNodeId != 0 &&
                    std::find(hitNodes.begin(), hitNodes.end(), h.instanceNodeId) == hitNodes.end())
                {
                    hitNodes.push_back(h.instanceNodeId);
                }
            }
            if (!hitNodes.empty())
                return deleteAssemblyNodesWithUndo(hitNodes);
        }

        if (m_session.selectionState.selectedFinishedSketchIndex >= 0 &&
            m_session.selectionState.selectedFinishedSketchIndex < static_cast<int>(m_session.sketches.size()) &&
            m_sketchWorkbench)
        {
            const int skIdx = m_session.selectionState.selectedFinishedSketchIndex;
            m_session.selectionState.selectedFinishedSketchIndex = -1;
            m_session.selectionState.hoveredFinishedSketchIndex  = -1;
            m_sketchWorkbench->deleteSketchByIndex(skIdx);
            return true;
        }

        if (m_modelBrowser && m_modelBrowser->deleteCurrentTreeSelection())
            return true;

        if (m_statusPickLbl)
            m_statusPickLbl->setText(QStringLiteral("提示：请先在三维视口或模型树中选中要删除的部件、子装配、草图或多体对象"));
        return false;
    }

    void MxMainWindow::loadPlanetaryShowcase()
    {
        m_session.selectionState.hoveredHit = MxGeo::SmartPickHit{};
        m_session.selectionState.selectedHits.clear();
        m_session.selectionState.tempTopoHighlights.clear();
        m_session.selectionState.hasActivePickerPoint = false;
        m_session.selectionState.activeMeasurement = MxGeo::MinDistanceMeasurement{};
        m_session.selectionState.activeSketch = nullptr;
        m_session.selectionState.featurePreview.clear();
        m_session.selectionState.partSurfaceHighlights.clear();
        m_session.sketches.clear();
        m_session.activeSketchIndex = -1;
        m_session.clearAllMeshesDirect();
        m_session.transformGizmo.setEnabled(false);
        m_session.transformGizmo.clearTargetNode();
        m_session.undoStack.clear();
        m_session.postRenderState.clearPostResults();
        if (m_motionWorkbench)
            m_motionWorkbench->clearModel(1);
        MxPlugin::MxPluginHostImpl::instance().clearAllPluginsModelData(1);
        if (m_activeExtensionPanel)
            unEditInfoWindow();

        m_session.document.buildPlanetaryGearboxShowcase();
        MxRender::MxBgfxContext::instance().syncDocumentGpuCache(m_session.document);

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

        if (m_outputInfoWindow)
            m_outputInfoWindow->clearAllStructuredEntries();
        refreshAssemblyTree();
        m_modelBrowser->selectNodeById(m_session.document.rootNodeId());
        refreshPropertyAndSemanticPanels();

        if (m_statusPickLbl)      m_statusPickLbl->setText(QStringLiteral("就绪"));
        if (m_statusFlyweightLbl) m_statusFlyweightLbl->setText(QStringLiteral("选择: 无"));

        appendLog(QStringLiteral("工作台就绪：已加载精密行星齿轮减速器总成，共 %1 份原型驱动 %2 个部件实例")
                  .arg(m_session.document.uniquePrototypeCount())
                  .arg(m_session.document.totalLeafInstanceCount()));
    }

    bool MxMainWindow::saveMotionPackage(const QString& path, QString* error)
    {
        if (!m_motionWorkbench || QFileInfo(path).suffix().compare("zip",Qt::CaseInsensitive)!=0) {
            if (error) *error = m_motionWorkbench ? "工程包请使用 .zip 扩展名。" : "运动工作台不可用。";
            return false;
        }
        return m_motionWorkbench->exportMotionModelFile(path,error);
    }

    void MxMainWindow::promptSaveMotionPackage()
    {
        // 不复用上次导入的路径，避免覆盖案例和用户导入的原始文件。
        QFileDialog dialog(this,"保存装配与运动工程包",QString(),"装配与运动工程包 (*.zip)");
        dialog.setAcceptMode(QFileDialog::AcceptSave);
        dialog.setDefaultSuffix("zip");
        dialog.selectFile("装配与运动工程.zip");
        if (dialog.exec()!=QDialog::Accepted || dialog.selectedFiles().isEmpty()) return;
        const QString path = dialog.selectedFiles().first();
        QString error;
        if (!saveMotionPackage(path,&error)) {
            MechMainWindow::mFramelessMessageBox::warning(this,"保存工程包失败",error);
        } else if (m_statusPickLbl) {
            m_statusPickLbl->setText(QStringLiteral("已保存工程包  %1").arg(QDir::toNativeSeparators(path)));
        }
    }

    bool MxMainWindow::openProjectOrCadFile(const QString& filePath)
    {
        const QFileInfo fi(filePath);
        if (!fi.exists())
        {
            appendLog(QStringLiteral("打开失败：文件不存在 %1").arg(filePath));
            return false;
        }
        const QString lowerName = fi.fileName().toLower();
        if (lowerName.endsWith(QStringLiteral(".mxmres")))
        {
            if (!m_motionWorkbench)
                return false;
            QString err;
            if (!m_motionWorkbench->importMotionResultArchive(filePath, &err))
            {
                appendLog(QStringLiteral("打开结果失败：%1 — %2").arg(filePath, err));
                if (!(qApp && qApp->property("mxmotion_silent_ui").toBool()))
                    MechMainWindow::mFramelessMessageBox::warning(this, QStringLiteral("打开结果失败"), err);
                return false;
            }
            return true;
        }
        if (lowerName.endsWith(QStringLiteral(".mxcae")) ||
            lowerName.endsWith(QStringLiteral(".mxmotion")) ||
            lowerName.endsWith(QStringLiteral(".motion.json")) ||
            lowerName.endsWith(QStringLiteral(".zip")) ||
            lowerName.endsWith(QStringLiteral(".json")))
        {
            if (!m_motionWorkbench)
                return false;
            QString err;
            if (m_motionWorkbench->importMotionModelFile(filePath, &err))
                return true;
            // 若 .zip 为三维 CAD 交换压缩包而非多体工程归档，自动回退走 CAD 模型与属性直导通道
            if (lowerName.endsWith(QStringLiteral(".zip")) && importCadFile(filePath, true))
                return true;
            appendLog(QStringLiteral("打开工程失败：%1 — %2").arg(filePath, err));
            if (!(qApp && qApp->property("mxmotion_silent_ui").toBool()))
                MechMainWindow::mFramelessMessageBox::warning(this, QStringLiteral("打开工程失败"), err);
            return false;
        }
        return importCadFile(filePath, true);
    }

    void MxMainWindow::promptOpenProjectOrCadFile()
    {
        const QString filter = QStringLiteral(
            "全部支持工程与三维 CAD (*.mxcae *.mxmotion *.motion.json *.zip *.json *.mxmres *.z3 *.z3prt *.z3asm *.ics *.caxa *.ccad *.crowncad *.sv *.svp *.sva *.ndp *.nda *.par *.asm *.psm *.cadpkg *.step *.stp *.p21 *.iges *.igs *.brep *.brp *.gltf *.glb *.obj *.stl);;"
            "多体仿真工程与算例包 (*.mxcae *.mxmotion *.motion.json *.zip *.json *.mxmres);;")
            + MxGeo::MxAssemblyDocument::supportedCadOpenDialogFilter();
        const QString path = QFileDialog::getOpenFileName(
            this,
            QStringLiteral("打开多体仿真工程或三维 CAD 几何模型"),
            QString(),
            filter);
        if (!path.isEmpty())
            openProjectOrCadFile(path);
    }

    bool MxMainWindow::importCadFile(const QString& filePath, bool autoSyncToMotion)
    {
        QString err;
        MxGeo::MxAssemblyDocument scratchDoc;
        AsyncTaskOptions asyncOpts;
        asyncOpts.title = QStringLiteral("导入三维 CAD 几何与装配属性");
        asyncOpts.initialStage = QStringLiteral("正在解析并离散几何模型：%1 ...").arg(QFileInfo(filePath).fileName());
        asyncOpts.cancellable = false;
        asyncOpts.indeterminate = true;
        asyncOpts.parent = this;

        const bool ok = runAsyncWithProgress(asyncOpts, [&](AsyncTaskContext&) -> bool {
            return scratchDoc.importCadFile(filePath, err);
        });
        if (!ok)
        {
            appendLog(QStringLiteral("CAD 导入失败：%1 — %2").arg(filePath, err));
            return false;
        }
        m_session.document = std::move(scratchDoc);
        m_session.selectionState.hoveredHit = MxGeo::SmartPickHit{};
        m_session.selectionState.selectedHits.clear();
        m_session.selectionState.tempTopoHighlights.clear();
        m_session.selectionState.hasActivePickerPoint = false;
        m_session.clearAllMeshesDirect();
        m_session.postRenderState.clearPostResults();
        MxRender::MxBgfxContext::instance().syncDocumentGpuCache(m_session.document);

        const auto& cadRep = m_session.document.lastCadImportReport();
        if (autoSyncToMotion && m_motionWorkbench)
        {
            MotionOcc::NativeMotionDocument syncedMotionDoc;
            QStringList syncLogs;
            // 中性几何应先核对候选配合，不能把所有同轴面默认为旋转副。
            const auto suffix = QFileInfo(filePath).suffix().toLower();
            const bool isStep = suffix == "stp" || suffix == "step" || suffix == "p21";
            const auto syncSum = MxMotionCore::MxNextMotionBridge::syncImportedCadToMotionDocument(
                m_session.document, syncedMotionDoc, !isStep, &syncLogs);
            m_motionWorkbench->commitMotionDocument(
                std::move(syncedMotionDoc),
                QStringLiteral("导入 CAD 模型与装配属性"));
            for (const QString& line : syncLogs)
                appendLog(QStringLiteral("CAD 属性映射：%1").arg(line));
            appendLog(QStringLiteral("CAD 属性直导多体完成：来源 %1，运动体 %2 个，材料映射 %3 项，显式约束副 %4 个，几何配合推理副 %5 个，齿轮耦合 %6 组")
                      .arg(syncSum.detectedCadSystem.isEmpty() ? cadRep.detectedCadSystem : syncSum.detectedCadSystem)
                      .arg(syncSum.createdBodies)
                      .arg(syncSum.appliedExplicitMaterials)
                      .arg(syncSum.createdExplicitJoints)
                      .arg(syncSum.createdInferredJoints)
                      .arg(syncSum.createdGearCouplings));
        }

        if (m_primaryViewport)
        {
            m_primaryViewport->renderSettings().hasCustomRotationCenter = false;
            m_primaryViewport->setRotationCenterMode(MxRender::RotationCenterMode::ModelCenter);
            m_primaryViewport->fitAll();
        }
        if (m_secondaryViewport)
        {
            m_secondaryViewport->renderSettings().hasCustomRotationCenter = false;
            m_secondaryViewport->setRotationCenterMode(MxRender::RotationCenterMode::ModelCenter);
            m_secondaryViewport->fitAll();
        }
        syncRotationCenterButtonsUi();

        refreshAssemblyTree();
        m_modelBrowser->selectNodeById(m_session.document.rootNodeId());
        refreshPropertyAndSemanticPanels();

        appendLog(QStringLiteral("CAD 导入成功：%1 · 来源系统 %2 · 子装配 %3 个 · 零件实例 %4 个")
                  .arg(filePath,
                       cadRep.detectedCadSystem.isEmpty() ? QStringLiteral("通用三维 CAD") : cadRep.detectedCadSystem)
                  .arg(cadRep.importedSubAssemblyCount)
                  .arg(m_session.document.totalLeafInstanceCount()));
        return true;
    }

    bool MxMainWindow::exportStepFile(const QString& filePath, uint32_t rootNodeId)
    {
        if (!ensureValidLicenseOrPrompt(QStringLiteral("导出几何模型")))
            return false;
        QString err;
        const MxGeo::MxAssemblyDocument docSnap = m_session.document;
        AsyncTaskOptions asyncOpts;
        asyncOpts.title = QStringLiteral("导出 STEP 几何");
        asyncOpts.initialStage = QStringLiteral("正在写出 STEP 装配文件：%1 ...").arg(QFileInfo(filePath).fileName());
        asyncOpts.cancellable = false;
        asyncOpts.indeterminate = true;
        asyncOpts.parent = this;

        const bool ok = runAsyncWithProgress(asyncOpts, [&](AsyncTaskContext&) -> bool {
            return docSnap.exportStepFile(filePath, rootNodeId, err);
        });
        if (!ok)
        {
            appendLog(QStringLiteral("STEP 导出失败：%1 — %2").arg(filePath, err));
            return false;
        }
        appendLog(QStringLiteral("STEP 导出成功：已写入 %1").arg(filePath));
        return true;
    }

    void MxMainWindow::switchUiTheme(int themeIndex)
    {
        UiPalette::setTheme(static_cast<UiPalette::Theme>(qBound(0, themeIndex, 2)));
        ThemeManager::instance()->applyGlobalQss();
        ThemeManager::instance()->applyAll(m_ribbonWidget);
        if (m_titleBar)
        {
            QShowEvent showEv;
            QApplication::sendEvent(m_titleBar, &showEv);
            m_titleBar->updateWindowState();
            m_titleBar->update();
        }
        ThemeManager::applyTitleBarTheme(this);
        FoldSection::applyThemeToAll();
        applyDockTheme();
        saveUserPreferences();
        update();
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    void MxMainWindow::setCameraOrthographic(bool orthographic)
    {
        m_cameraOrthographic = orthographic;
        if (m_primaryViewport)   m_primaryViewport->camera().setOrthographic(orthographic);
        if (m_secondaryViewport) m_secondaryViewport->camera().setOrthographic(orthographic);

        const int targetIdx = orthographic ? 0 : 1;
        QComboBox* viewProj = m_modelBrowser ? m_modelBrowser->viewProjectionCombo() : nullptr;
        for (QComboBox* cb : {viewProj, m_primaryVpProjCombo, m_secondaryVpProjCombo})
        {
            if (cb && cb->currentIndex() != targetIdx)
            {
                QSignalBlocker blocker(cb);
                cb->setCurrentIndex(targetIdx);
            }
        }
        if (m_actProjOrtho && m_actProjOrtho->isChecked() != orthographic)
        {
            QSignalBlocker blocker(m_actProjOrtho);
            m_actProjOrtho->setChecked(orthographic);
        }
        if (m_actProjPersp && m_actProjPersp->isChecked() == orthographic)
        {
            QSignalBlocker blocker(m_actProjPersp);
            m_actProjPersp->setChecked(!orthographic);
        }

        saveUserPreferences();
        if (m_statusPickLbl)
            m_statusPickLbl->setText(orthographic ? QStringLiteral("相机投影：正交投影") : QStringLiteral("相机投影：透视投影"));
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    bool MxMainWindow::ensureValidLicenseOrPrompt(const QString& featureName)
    {
        if (qApp && (qApp->property("mxmotion_automated_smoke").toBool() ||
                     qApp->property("mxmotion_silent_ui").toBool()))
        {
            return true;
        }
        MxFoundation::MxLicenseManager::instance().revalidateCurrentLicense();
        if (MxFoundation::MxLicenseManager::instance().isLicensed())
            return true;

        const QString reason = MxFoundation::MxLicenseManager::instance().currentState().statusSummary;
        MechMainWindow::mFramelessMessageBox::warning(
            this,
            QStringLiteral("许可证未激活或已失效"),
            QStringLiteral("%1，无法执行%2，请先导入有效许可证文件或连接浮动许可")
                .arg(reason.isEmpty() ? QStringLiteral("当前未检测到有效许可证") : reason,
                     featureName.isEmpty() ? QStringLiteral("当前操作") : featureName));
        openLicenseManagerDialog();
        MxFoundation::MxLicenseManager::instance().revalidateCurrentLicense();
        return MxFoundation::MxLicenseManager::instance().isLicensed();
    }

    QString MxMainWindow::userPreferencesFilePath() const
    {
        QDir d(QCoreApplication::applicationDirPath());
        if (d.dirName().compare(QStringLiteral("bin"), Qt::CaseInsensitive) == 0)
            d.cdUp();
        const QString settingDir = d.filePath(QStringLiteral("Setting"));
        QDir().mkpath(settingDir);
        return QDir(settingDir).filePath(QStringLiteral("Settings.ini"));
    }

    void MxMainWindow::syncRotationCenterButtonsUi()
    {
        const MxRender::RotationCenterMode mode = rotationCenterMode();
        const bool picking = (m_primaryViewport && m_primaryViewport->isPickingCustomRotationCenter()) ||
                             (m_secondaryViewport && m_secondaryViewport->isPickingCustomRotationCenter());
        for (QToolButton* b : m_vpRotModelBtns)
            if (b) b->setChecked(!picking && mode == MxRender::RotationCenterMode::ModelCenter);
        for (QToolButton* b : m_vpRotCustomBtns)
            if (b) b->setChecked(picking || mode == MxRender::RotationCenterMode::CustomCenter);
        for (QToolButton* b : m_vpRotViewBtns)
            if (b) b->setChecked(!picking && mode == MxRender::RotationCenterMode::ViewCenter);
    }

    MxRender::ViewportNavigationPreset MxMainWindow::navigationPreset() const
    {
        return m_primaryViewport
            ? m_primaryViewport->navigationPreset()
            : MxRender::ViewportNavigationPreset::MxSimStyle;
    }

    void MxMainWindow::setNavigationPreset(MxRender::ViewportNavigationPreset preset, bool persist)
    {
        if(navigationPreset()!=MxRender::ViewportNavigationPreset::MiddleChordStyle)
            m_previousNavigation=navigationPreset();
        if (m_primaryViewport)   m_primaryViewport->setNavigationPreset(preset);
        if (m_secondaryViewport) m_secondaryViewport->setNavigationPreset(preset);
        if (m_statusPickLbl)
        {
            m_statusPickLbl->setText(QStringLiteral("交互风格：%1")
                .arg(MxRender::MxBgfxViewport::navigationPresetDisplayName(preset)));
        }
        if (persist)
            saveUserPreferences();
    }

    MxRender::RotationCenterMode MxMainWindow::rotationCenterMode() const
    {
        return m_primaryViewport
            ? m_primaryViewport->rotationCenterMode()
            : MxRender::RotationCenterMode::ModelCenter;
    }

    void MxMainWindow::setRotationCenterMode(MxRender::RotationCenterMode mode, bool persist)
    {
        {
            QScopedValueRollback<bool> hold(m_syncingPreferences,true);
            if (m_primaryViewport)   m_primaryViewport->setRotationCenterMode(mode);
            if (m_secondaryViewport) m_secondaryViewport->setRotationCenterMode(mode);
        }
        syncRotationCenterButtonsUi();
        if (m_statusPickLbl)
        {
            m_statusPickLbl->setText(QStringLiteral("旋转中心：%1")
                .arg(MxRender::MxBgfxViewport::rotationCenterModeDisplayName(mode)));
        }
        if (persist)
            saveUserPreferences();
    }

    void MxMainWindow::setCustomRotationCenter(const QVector3D& worldPt, bool persist)
    {
        {
            QScopedValueRollback<bool> hold(m_syncingPreferences,true);
            if (m_primaryViewport)   m_primaryViewport->setCustomRotationCenter(worldPt);
            if (m_secondaryViewport) m_secondaryViewport->setCustomRotationCenter(worldPt);
        }
        syncRotationCenterButtonsUi();
        if (persist)
            saveUserPreferences();
    }

    void MxMainWindow::saveUserPreferences(const QString& customIniPath) const
    {
        if (m_syncingPreferences || (customIniPath.trimmed().isEmpty() && qApp &&
            qApp->property("mxmotion_automated_smoke").toBool() && !qEnvironmentVariableIsSet("MX_INPUT_CHECK"))) return;
        const QString iniPath = customIniPath.trimmed().isEmpty() ? userPreferencesFilePath() : customIniPath;
        QFileInfo(iniPath).dir().mkpath(QStringLiteral("."));
        QSettings s(iniPath, QSettings::IniFormat);

        const MxRender::ViewportRenderSettings rs = m_primaryViewport
            ? m_primaryViewport->renderSettings()
            : MxRender::ViewportRenderSettings{};

        MxInput::profile().save(s);
        s.setValue("interaction/previousNavigation",int(m_previousNavigation));
        s.setValue(QStringLiteral("interaction/navigationPreset"), static_cast<int>(rs.navigationPreset));
        s.setValue(QStringLiteral("interaction/rotationCenterMode"), static_cast<int>(rs.rotationCenterMode));
        s.setValue(QStringLiteral("interaction/hasCustomRotCenter"), rs.hasCustomRotationCenter);
        s.setValue(QStringLiteral("interaction/customRotCenterX"), static_cast<double>(rs.customRotationCenterWorld.x()));
        s.setValue(QStringLiteral("interaction/customRotCenterY"), static_cast<double>(rs.customRotationCenterWorld.y()));
        s.setValue(QStringLiteral("interaction/customRotCenterZ"), static_cast<double>(rs.customRotationCenterWorld.z()));
        s.setValue(QStringLiteral("interaction/ctrlClickAdditive"), rs.ctrlClickAdditiveInMxStyle);
        s.setValue(QStringLiteral("interaction/doubleClickSetsCustomPivot"), rs.doubleClickSetsCustomPivot);
        s.setValue(QStringLiteral("interaction/invertWheelZoom"), rs.invertWheelZoom);

        s.setValue(QStringLiteral("camera/orthographic"), m_cameraOrthographic);
        s.setValue(QStringLiteral("viewport/showGroundGrid"), rs.showGroundGrid);
        s.setValue(QStringLiteral("viewport/showCoordTriad"), rs.showCoordTriad);
        s.setValue(QStringLiteral("viewport/showBrandLogo"), rs.showBrandLogo);

        s.setValue(QStringLiteral("appearance/themeIndex"), static_cast<int>(UiPalette::theme()));
        s.setValue(QStringLiteral("appearance/uiLevel"), UiMetrics::level());
        s.sync();
    }

    void MxMainWindow::loadUserPreferences(const QString& customIniPath)
    {
        QScopedValueRollback<bool> hold(m_syncingPreferences,true);
        if (customIniPath.trimmed().isEmpty() && !qEnvironmentVariableIsSet("MX_INPUT_CHECK") &&
            qApp && qApp->property("mxmotion_automated_smoke").toBool())
        {
            setNavigationPreset(MxRender::ViewportNavigationPreset::MxSimStyle, false);
            setRotationCenterMode(MxRender::RotationCenterMode::ModelCenter, false);
            setCameraOrthographic(true);
            syncRotationCenterButtonsUi();
            return;
        }

        const QString iniPath = customIniPath.trimmed().isEmpty() ? userPreferencesFilePath() : customIniPath;
        QSettings s(iniPath, QSettings::IniFormat);

        MxInput::profile().read(s);
        const int stored = s.value("interaction/navigationPreset",0).toInt();
        const int navIdx = stored >= 0 && stored <= 4 ? stored : 0;
        const int previous = s.value("interaction/previousNavigation",0).toInt();
        m_previousNavigation = MxRender::ViewportNavigationPreset(previous >= 0 && previous < 4 ? previous : 0);
        const int rotIdx = qBound(0, s.value(QStringLiteral("interaction/rotationCenterMode"), 0).toInt(), 2);
        const bool hasCustomPivot = s.value(QStringLiteral("interaction/hasCustomRotCenter"), false).toBool();
        const QVector3D customPivot(
            static_cast<float>(s.value(QStringLiteral("interaction/customRotCenterX"), 0.0).toDouble()),
            static_cast<float>(s.value(QStringLiteral("interaction/customRotCenterY"), 0.0).toDouble()),
            static_cast<float>(s.value(QStringLiteral("interaction/customRotCenterZ"), 0.0).toDouble()));
        const bool ctrlAdd  = s.value(QStringLiteral("interaction/ctrlClickAdditive"), false).toBool();
        const bool dblPivot = s.value(QStringLiteral("interaction/doubleClickSetsCustomPivot"), true).toBool();
        const bool invWheel = s.value(QStringLiteral("interaction/invertWheelZoom"), false).toBool();

        const bool ortho     = s.value(QStringLiteral("camera/orthographic"), true).toBool();
        const bool showGrid  = s.value(QStringLiteral("viewport/showGroundGrid"), false).toBool();
        const bool showTriad = s.value(QStringLiteral("viewport/showCoordTriad"), true).toBool();
        const bool showLogo  = s.value(QStringLiteral("viewport/showBrandLogo"), true).toBool();
        const int themeIdx   = qBound(0, s.value(QStringLiteral("appearance/themeIndex"), 0).toInt(), 2);

        const bool isDefaultStartupIni = customIniPath.trimmed().isEmpty();
        const int effectiveRotIdx = (isDefaultStartupIni &&
            rotIdx == static_cast<int>(MxRender::RotationCenterMode::CustomCenter))
                ? static_cast<int>(MxRender::RotationCenterMode::ModelCenter)
                : rotIdx;
        const bool effectiveHasCustomPivot = isDefaultStartupIni
            ? (effectiveRotIdx == static_cast<int>(MxRender::RotationCenterMode::CustomCenter) && hasCustomPivot)
            : hasCustomPivot;

        for (MxRender::MxBgfxViewport* vp : {m_primaryViewport, m_secondaryViewport})
        {
            if (!vp) continue;
            auto& rs = vp->renderSettings();
            rs.navigationPreset           = static_cast<MxRender::ViewportNavigationPreset>(navIdx);
            rs.hasCustomRotationCenter    = effectiveHasCustomPivot;
            rs.customRotationCenterWorld  = customPivot;
            rs.rotationCenterMode         = static_cast<MxRender::RotationCenterMode>(effectiveRotIdx);
            rs.ctrlClickAdditiveInMxStyle = ctrlAdd;
            rs.doubleClickSetsCustomPivot = dblPivot;
            rs.invertWheelZoom            = invWheel;
            rs.showGroundGrid             = showGrid;
            rs.showCoordTriad             = showTriad;
            rs.showBrandLogo              = showLogo;
        }

        setCameraOrthographic(ortho);
        const int level = qBound(1,s.value("appearance/uiLevel",UiMetrics::level()).toInt(),5);
        if (themeIdx != static_cast<int>(UiPalette::theme()) || level!=UiMetrics::level()) {
            UiMetrics::setLevel(level);
            switchUiTheme(themeIdx);
        }
        syncRotationCenterButtonsUi();
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    void MxMainWindow::openCameraAndDisplaySettingsDialog()
    {
        openPreferencesDialog(1);
    }

    QDialog* MxMainWindow::createPreferencesDialog(int initialPage)
    {
        auto* dlg = new MechMainWindow::mFramelessDialog(this);
        dlg->setObjectName(QStringLiteral("mxPreferencesDialog"));
        dlg->setProperty(ThemeManager::kSelfStyledProp, true);
        dlg->setWindowTitle(QStringLiteral("首选项"));
        dlg->resize(780,550);
        auto* content = new QWidget(dlg);
        content->setObjectName("mxPrefContent");
        dlg->setContentWidget(content);

        auto* rootHl = new QHBoxLayout(content);
        rootHl->setContentsMargins(12, 12, 12, 12);
        rootHl->setSpacing(12);

        // 左侧：原版首选项分类树 + 搜索过滤框
        auto* leftCol = new QWidget(content);
        auto* leftVl = new QVBoxLayout(leftCol);
        leftVl->setContentsMargins(0, 0, 0, 0);
        leftVl->setSpacing(6);

        auto* searchEdit = new QLineEdit(leftCol);
        searchEdit->setPlaceholderText(QStringLiteral("搜索首选项分类"));

        auto* navTree = new QTreeWidget(leftCol);
        navTree->setObjectName(QStringLiteral("mxPrefNavTree"));
        navTree->setHeaderHidden(true);
        navTree->setIndentation(14);
        auto* catInteract = new QTreeWidgetItem(navTree, QStringList{QStringLiteral("交互")});
        auto* leafMouse   = new QTreeWidgetItem(catInteract, QStringList{QStringLiteral("鼠标操作")});
        leafMouse->setData(0, Qt::UserRole, 0);
        leafMouse->setData(0,Qt::UserRole+1,"视口 旋转中心 中键组合 平移 缩放 导航 鼠标预设");
        auto* leafKeys = new QTreeWidgetItem(catInteract,QStringList{"快捷键"});
        leafKeys->setData(0,Qt::UserRole+1,"键盘 按键 热键 快捷键设置 自定义");
        auto* catViewport = new QTreeWidgetItem(navTree, QStringList{QStringLiteral("视口")});
        auto* leafCamera  = new QTreeWidgetItem(catViewport, QStringList{QStringLiteral("相机与辅助显示")});
        leafCamera->setData(0, Qt::UserRole, 1);
        auto* catAppear   = new QTreeWidgetItem(navTree, QStringList{QStringLiteral("外观")});
        auto* leafTheme   = new QTreeWidgetItem(catAppear, QStringList{QStringLiteral("尺寸与主题")});
        leafTheme->setData(0, Qt::UserRole, 2);
        navTree->expandAll();

        leftVl->addWidget(searchEdit);
        leftVl->addWidget(navTree, 1);
        rootHl->addWidget(leftCol);

        // 右侧：配置堆栈页 + 底部按钮栏
        auto* rightCol = new QWidget(content);
        auto* rightVl  = new QVBoxLayout(rightCol);
        rightVl->setContentsMargins(0, 0, 0, 0);
        rightVl->setSpacing(10);

        auto* stack = new QStackedWidget(rightCol);

        const MxRender::ViewportRenderSettings curRs = m_primaryViewport
            ? m_primaryViewport->renderSettings()
            : MxRender::ViewportRenderSettings{};

        // ==================== 页 0：鼠标操作 ====================
        auto* pageInteract = new QWidget(stack);
        auto* p0Vl = new QVBoxLayout(pageInteract);
        p0Vl->setContentsMargins(4, 2, 4, 2);
        p0Vl->setSpacing(8);

        auto* p0Title = new QLabel(QStringLiteral("鼠标操作"), pageInteract);
        p0Title->setObjectName(QStringLiteral("mxPrefSectionTitle"));
        p0Vl->addWidget(p0Title);

        auto* p0Form = new QFormLayout();
        p0Form->setHorizontalSpacing(12);
        p0Form->setVerticalSpacing(8);

        auto* navCombo = new QComboBox(pageInteract);
        navCombo->setObjectName(QStringLiteral("mxPrefNavPresetCombo"));
        navCombo->setToolTip("切换三维视口的旋转、平移和缩放方式");
        using Nav = MxRender::ViewportNavigationPreset;
        for (auto preset : {Nav::MxSimStyle,Nav::MidOrbitCadStyle,Nav::RightOrbitCaeStyle,Nav::CtrlModCaeStyle,Nav::MiddleChordStyle})
            navCombo->addItem(MxRender::MxBgfxViewport::navigationPresetDisplayName(preset),int(preset));
        navCombo->setCurrentIndex(navCombo->findData(int(curRs.navigationPreset)));
        p0Form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        p0Form->addRow("鼠标预设",navCombo);

        auto* rotCombo = new QComboBox(pageInteract);
        rotCombo->setObjectName(QStringLiteral("mxPrefRotCenterCombo"));
        rotCombo->addItem(QStringLiteral("模型旋转中心"),   static_cast<int>(MxRender::RotationCenterMode::ModelCenter));
        rotCombo->addItem(QStringLiteral("自定义旋转中心"), static_cast<int>(MxRender::RotationCenterMode::CustomCenter));
        rotCombo->addItem(QStringLiteral("视图旋转中心"),   static_cast<int>(MxRender::RotationCenterMode::ViewCenter));
        rotCombo->setCurrentIndex(qBound(0, static_cast<int>(curRs.rotationCenterMode), 2));
        auto* centerLine = new QHBoxLayout;
        centerLine->setSpacing(6);
        centerLine->addWidget(rotCombo,1);
        auto* btnPickPivotInVp = new QPushButton(QStringLiteral("视口拾取"), pageInteract);
        btnPickPivotInVp->setObjectName(QStringLiteral("mxPrefWideBtn"));
        btnPickPivotInVp->setToolTip(QStringLiteral("应用设置并关闭窗口，再在视口拾取旋转中心。按 Esc 取消拾取"));
        centerLine->addWidget(btnPickPivotInVp);
        p0Form->addRow(QStringLiteral("旋转中心"), centerLine);

        auto* customPivotRow = new QWidget(pageInteract);
        auto* cpHl = new QHBoxLayout(customPivotRow);
        cpHl->setContentsMargins(0, 0, 0, 0);
        cpHl->setSpacing(6);
        auto makeCoordSpin = [&](double initVal) {
            auto* sp = new QDoubleSpinBox(customPivotRow);
            sp->setRange(-1.0e6, 1.0e6);
            sp->setDecimals(4);
            sp->setButtonSymbols(QAbstractSpinBox::NoButtons);
            sp->setValue(initVal);
            return sp;
        };
        const QVector3D initPiv = curRs.hasCustomRotationCenter
            ? curRs.customRotationCenterWorld
            : (m_primaryViewport ? m_primaryViewport->resolveOrbitPivotWorld() : QVector3D(0, 0, 0));
        auto* spinPivX = makeCoordSpin(initPiv.x());
        auto* spinPivY = makeCoordSpin(initPiv.y());
        auto* spinPivZ = makeCoordSpin(initPiv.z());
        // 坐标占用整行。大字号下也保留数值区，用户无需横向滚动寻找拾取按钮。
        const auto addCoordinate = [=](const QString& axis, QDoubleSpinBox* value) {
            auto* label = new QLabel(axis,customPivotRow);
            label->setBuddy(value);
            value->setAccessibleName(axis + QStringLiteral(" 坐标（mm）"));
            value->setToolTip(value->accessibleName());
            cpHl->addWidget(label);
            cpHl->addWidget(value,1);
        };
        addCoordinate(QStringLiteral("X"),spinPivX);
        addCoordinate(QStringLiteral("Y"),spinPivY);
        addCoordinate(QStringLiteral("Z"),spinPivZ);
        cpHl->addWidget(new QLabel(QStringLiteral("mm"),customPivotRow));
        p0Form->addRow(customPivotRow);
        p0Vl->addLayout(p0Form);

        auto* gestureTable = new QTableWidget(6, 2, pageInteract);
        gestureTable->setObjectName("mxPrefGestureTable");
        gestureTable->setHorizontalHeaderLabels({"视口操作","鼠标与按键"});
        gestureTable->verticalHeader()->hide();
        gestureTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
        gestureTable->setSelectionMode(QAbstractItemView::NoSelection);
        gestureTable->setFocusPolicy(Qt::NoFocus);
        gestureTable->setWordWrap(false);
        gestureTable->horizontalHeader()->setDefaultAlignment(Qt::AlignLeft|Qt::AlignVCenter);
        gestureTable->horizontalHeader()->setSectionResizeMode(0,QHeaderView::ResizeToContents);
        gestureTable->horizontalHeader()->setSectionResizeMode(1,QHeaderView::Stretch);
        p0Vl->addWidget(gestureTable,1);

        auto* chkCtrlAdd = new QCheckBox("Ctrl 点选增减，Shift 框选追加",pageInteract);
        auto* chkDblPivot = new QCheckBox(pageInteract);
        auto* chkInvWheel = new QCheckBox("反向滚轮缩放",pageInteract);
        chkCtrlAdd->setObjectName("mxPrefAdditive");
        chkCtrlAdd->setToolTip("仅适用于迈曦风格。关闭后点选和框选替换当前选择");
        chkDblPivot->setToolTip("双击几何表面设定旋转中心，保持当前视图");
        chkInvWheel->setToolTip("仅改变滚轮方向，不改变按键拖动缩放");
        chkCtrlAdd->setChecked(curRs.ctrlClickAdditiveInMxStyle);
        chkDblPivot->setChecked(curRs.doubleClickSetsCustomPivot);
        chkInvWheel->setChecked(curRs.invertWheelZoom);
        p0Vl->addWidget(chkCtrlAdd);
        p0Vl->addWidget(chkDblPivot);
        p0Vl->addWidget(chkInvWheel);
        const auto populateGestureTable = [=] {
            using Nav = MxRender::ViewportNavigationPreset;
            const auto preset = Nav(navCombo->currentData().toInt());
            const bool mx = preset==Nav::MxSimStyle;
            const bool mid = preset==Nav::MidOrbitCadStyle;
            const bool ctrl = preset==Nav::CtrlModCaeStyle;
            const bool chord = preset==Nav::MiddleChordStyle;
            chkCtrlAdd->setVisible(mx);
            chkDblPivot->setText(mx ? "Ctrl + 左键双击设置旋转中心" : "左键双击设置旋转中心");
            const auto set = [=](int i, const QString& action, const QString& text) {
                gestureTable->setItem(i,0,new QTableWidgetItem(action));
                auto* item = new QTableWidgetItem(text);
                item->setToolTip(text);
                gestureTable->setItem(i,1,item);
            };
            set(0,"旋转", mx ? "左键拖动" : mid ? "中键或右键拖动" : ctrl ? "Ctrl + 中键拖动或 Alt + 左键拖动" :
                chord ? "按住中键，再按住左键或右键拖动" : "右键拖动");
            set(1,"平移", mid ? "Shift + 中键拖动或 Alt + 左键拖动" : ctrl ? "中键拖动或 Ctrl + 右键拖动" : "中键拖动");
            set(2,"缩放", chord ? "按住中键，轻点左键或右键后上下拖动，或滚轮" :
                ctrl ? "滚轮或 Ctrl + 左键拖动" : "滚轮或 Ctrl + 中键拖动");
            set(3,"单击中键", chord ? "单击几何表面设置旋转中心" : "确认当前操作面板");
            set(4,"适应窗口","双击中键");
            set(5,"点选与框选", mx ? (chkCtrlAdd->isChecked() ? "Ctrl + 左键增减，Shift + 左键拖框追加" :
                 "Ctrl + 左键点选，Shift + 左键拖框，配合 Ctrl + Shift 多选") :
                 (ctrl ? "左键单击或拖框，配合 Shift 多选" : "左键单击或拖框，配合 Ctrl 或 Shift 多选"));
        };
        const auto updatePivot = [=] {
            const bool custom = rotCombo->currentData().toInt()==int(MxRender::RotationCenterMode::CustomCenter);
            customPivotRow->setVisible(custom);
            btnPickPivotInVp->setVisible(custom);
        };
        connect(navCombo,qOverload<int>(&QComboBox::currentIndexChanged),dlg,populateGestureTable);
        connect(chkCtrlAdd,&QCheckBox::toggled,dlg,populateGestureTable);
        connect(rotCombo,qOverload<int>(&QComboBox::currentIndexChanged),dlg,updatePivot);
        populateGestureTable();
        updatePivot();
        p0Vl->addStretch();
        stack->addWidget(MxPreferences::mousePage(pageInteract));

        // ==================== 页 1：相机与辅助显示 ====================
        auto* pageCam = new QWidget(stack);
        auto* p1Vl = new QVBoxLayout(pageCam);
        p1Vl->setContentsMargins(4, 2, 4, 2);
        p1Vl->setSpacing(10);
        auto* p1Title = new QLabel(QStringLiteral("相机与辅助显示"), pageCam);
        p1Title->setObjectName(QStringLiteral("mxPrefSectionTitle"));
        p1Vl->addWidget(p1Title);

        auto* p1Form = new QFormLayout();
        p1Form->setHorizontalSpacing(14);
        p1Form->setVerticalSpacing(10);
        auto* projCombo = new QComboBox(pageCam);
        projCombo->addItem(QStringLiteral("正交投影"));
        projCombo->addItem(QStringLiteral("透视投影"));
        projCombo->setCurrentIndex(m_cameraOrthographic ? 0 : 1);
        p1Form->addRow(QStringLiteral("投影方式"), projCombo);

        auto* gridChk  = new QCheckBox(QStringLiteral("显示基准平面网格"), pageCam);
        auto* triadChk = new QCheckBox(QStringLiteral("显示左下角三维坐标轴"), pageCam);
        auto* logoChk  = new QCheckBox(QStringLiteral("显示右上角品牌标识"), pageCam);
        gridChk->setChecked(curRs.showGroundGrid);
        triadChk->setChecked(curRs.showCoordTriad);
        logoChk->setChecked(curRs.showBrandLogo);
        p1Form->addRow(QStringLiteral("辅助显示"), gridChk);
        p1Form->addRow(QString(), triadChk);
        p1Form->addRow(QString(), logoChk);
        p1Vl->addLayout(p1Form);
        p1Vl->addStretch(1);
        stack->addWidget(pageCam);

        // ==================== 页 2：尺寸与主题 ====================
        auto* pageTheme = new QWidget(stack);
        auto* p2Vl = new QVBoxLayout(pageTheme);
        p2Vl->setContentsMargins(4, 2, 4, 2);
        p2Vl->setSpacing(10);
        auto* p2Title = new QLabel(QStringLiteral("尺寸与主题"), pageTheme);
        p2Title->setObjectName(QStringLiteral("mxPrefSectionTitle"));
        p2Vl->addWidget(p2Title);

        auto* p2Form = new QFormLayout();
        p2Form->setHorizontalSpacing(14);
        p2Form->setVerticalSpacing(10);
        auto* sizeCombo = new QComboBox(pageTheme);
        sizeCombo->setObjectName("mxPrefSizeCombo");
        const QStringList sizeNames{
            QStringLiteral("特小"), QStringLiteral("小号"), QStringLiteral("标准"),
            QStringLiteral("大号"), QStringLiteral("特大")
        };
        for (int i = 0; i < sizeNames.size(); ++i)
            sizeCombo->addItem(sizeNames[i], i + 1);
        sizeCombo->setCurrentIndex(qBound(0, UiMetrics::level() - 1, 4));

        auto* themeCombo = new QComboBox(pageTheme);
        themeCombo->setObjectName("mxPrefThemeCombo");
        themeCombo->addItem(QStringLiteral("浅色"));
        themeCombo->addItem(QStringLiteral("深色"));
        themeCombo->addItem(QStringLiteral("护眼"));
        themeCombo->setCurrentIndex(static_cast<int>(UiPalette::theme()));

        p2Form->addRow(QStringLiteral("界面尺寸"), sizeCombo);
        p2Form->addRow(QStringLiteral("主题"), themeCombo);
        p2Vl->addLayout(p2Form);
        p2Vl->addStretch(1);
        stack->addWidget(pageTheme);

        auto* keyboard = new MxInput::KeyboardPage(stack);
        const int keyPage = stack->addWidget(keyboard);
        leafKeys->setData(0,Qt::UserRole,keyPage);
        rightVl->addWidget(stack,1);
        auto* btnLay = new QHBoxLayout;
        btnLay->setSpacing(8);
        auto* btnResetAll = new QPushButton(rightCol);
        auto* btnResetPage = new QPushButton(rightCol);
        auto* btnOk = new QPushButton("确定",rightCol);
        auto* btnCancel = new QPushButton("取消",rightCol);
        auto* btnApply = new QPushButton("应用",rightCol);
        MxPreferences::buttons(btnResetAll,btnResetPage,btnOk,btnCancel,btnApply);
        btnLay->addWidget(btnResetAll);
        btnLay->addWidget(btnResetPage);
        btnLay->addStretch(1);
        btnLay->addWidget(btnOk);
        btnLay->addWidget(btnCancel);
        btnLay->addWidget(btnApply);
        rightVl->addLayout(btnLay);
        rootHl->addWidget(rightCol,1);
        MxPreferences::setupNavigation(navTree,searchEdit,stack,btnResetPage);
        navTree->setCurrentItem(initialPage==1 ? leafCamera : initialPage==2 ? leafTheme :
            initialPage==keyPage ? leafKeys : leafMouse);
        MxPreferences::polish(content);

        // 先同步两块视口和界面，再统一保存，信号处理器不写入中间状态。
        const auto applyAllValues = [=](bool pick = false) {
            const auto preset = MxRender::ViewportNavigationPreset(navCombo->currentData().toInt());
            const auto center = MxRender::RotationCenterMode(rotCombo->currentData().toInt());
            const QVector3D customPt(float(spinPivX->value()),float(spinPivY->value()),float(spinPivZ->value()));
            {
                QScopedValueRollback<bool> hold(m_syncingPreferences,true);
                keyboard->apply();
                for (auto* vp : {m_primaryViewport, m_secondaryViewport}) {
                    if (!vp) continue;
                    auto& rs = vp->renderSettings();
                    rs.ctrlClickAdditiveInMxStyle = chkCtrlAdd->isChecked();
                    rs.doubleClickSetsCustomPivot = chkDblPivot->isChecked();
                    rs.invertWheelZoom = chkInvWheel->isChecked();
                    rs.showGroundGrid = gridChk->isChecked();
                    rs.showCoordTriad = triadChk->isChecked();
                    rs.showBrandLogo = logoChk->isChecked();
                }
                if (navigationPreset()!=preset) setNavigationPreset(preset,false);
                if (!pick) {
                    if (center==MxRender::RotationCenterMode::CustomCenter) {
                        if (rotationCenterMode()!=center || !m_primaryViewport ||
                            m_primaryViewport->renderSettings().customRotationCenterWorld!=customPt)
                            setCustomRotationCenter(customPt,false);
                    } else if (center!=rotationCenterMode()) setRotationCenterMode(center,false);
                }
                if (m_cameraOrthographic!=(projCombo->currentIndex()==0)) setCameraOrthographic(projCombo->currentIndex()==0);
                const int level = qBound(1,sizeCombo->currentData().toInt(),5);
                if (level!=UiMetrics::level() || themeCombo->currentIndex()!=int(UiPalette::theme())) {
                    UiMetrics::setLevel(level);
                    switchUiTheme(themeCombo->currentIndex());
                    MxPreferences::polish(content);
                    ThemeManager::applyTitleBarTheme(dlg);
                }
            }
            saveUserPreferences();
            MxRender::MxBgfxContext::instance().requestFrame();
        };
        const auto resetValues = [=](int index) {
            if (index==0 || index<0) {
                navCombo->setCurrentIndex(0);
                rotCombo->setCurrentIndex(0);
                spinPivX->setValue(0);
                spinPivY->setValue(0);
                spinPivZ->setValue(0);
                chkCtrlAdd->setChecked(false);
                chkDblPivot->setChecked(true);
                chkInvWheel->setChecked(false);
            }
            if (index==1 || index<0) {
                projCombo->setCurrentIndex(0);
                gridChk->setChecked(false);
                triadChk->setChecked(true);
                logoChk->setChecked(true);
            }
            if (index==2 || index<0) {
                sizeCombo->setCurrentIndex(2);
                themeCombo->setCurrentIndex(0);
            }
            if (index==keyPage || index<0) keyboard->load(MxInput::Profile{});
        };
        connect(btnResetPage,&QPushButton::clicked,dlg,[=]{resetValues(stack->currentIndex());});
        connect(btnResetAll,&QPushButton::clicked,dlg,[=]{resetValues(-1);});
        connect(btnPickPivotInVp,&QPushButton::clicked,dlg,[=] {
            applyAllValues(true);
            dlg->setProperty("mxArmPickCustomAfterClose",true);
            dlg->accept();
        });
        connect(btnApply,&QPushButton::clicked,dlg,[=]{applyAllValues();});
        connect(btnCancel,&QPushButton::clicked,dlg,&QDialog::reject);
        connect(btnOk,&QPushButton::clicked,dlg,[=]{ applyAllValues(); dlg->accept(); });

        connect(dlg, &QDialog::accepted, this, [this, dlg]() {
            if (dlg->property("mxArmPickCustomAfterClose").toBool())
            {
                QTimer::singleShot(0, this, [this]() {
                    if (MxRender::MxBgfxViewport* vp = m_session.activeViewport ? m_session.activeViewport : m_primaryViewport)
                        vp->beginPickCustomRotationCenter();
                });
            }
        });

        for (QPushButton* b : dlg->findChildren<QPushButton*>())
        {
            b->setAutoDefault(false);
            b->setDefault(false);
        }

        ThemeManager::applyTitleBarTheme(dlg);
        return dlg;
    }

    void MxMainWindow::openPreferencesDialog(int initialPage)
    {
        std::unique_ptr<QDialog> dlg(createPreferencesDialog(initialPage));
        if (dlg)
            dlg->exec();
    }

    void MxMainWindow::openMaterialManagerPanel(uint32_t focusMaterialId)
    {
        MxUi::openMaterialManagerPanel(this, focusMaterialId);
    }

    void MxMainWindow::openCaseLibraryDialog()
    {
        MxUi::openCaseLibraryDialog(this);
    }

    void MxMainWindow::openCaseLibraryFolder()
    {
        MxUi::openCaseLibraryFolderInExplorer(this);
    }

    void MxMainWindow::setActiveRibbonTab(int tabIndex)
    {
        if (m_ribbonTabBar && tabIndex >= 0 && tabIndex < m_ribbonTabBar->count())
            m_ribbonTabBar->setCurrentIndex(tabIndex);
    }

    bool MxMainWindow::setActiveRibbonTabByText(const QString& tabTitle)
    {
        if (!m_ribbonTabBar)
            return false;
        for (int i = 0; i < m_ribbonTabBar->count(); ++i)
        {
            if (m_ribbonTabBar->tabText(i).trimmed() == tabTitle.trimmed())
            {
                m_ribbonTabBar->setCurrentIndex(i);
                return true;
            }
        }
        return false;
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

        for (QWidget* w : {static_cast<QWidget*>(this), m_menuWrapper, m_ribbonWidget, m_ribbonTopRow})
        {
            if (!w) continue;
            QPalette pal = w->palette();
            pal.setColor(QPalette::Window, UiPalette::surface());
            pal.setColor(QPalette::WindowText, UiPalette::text());
            w->setPalette(pal);
            w->update();
        }
        const QString tooltipQss = QStringLiteral(
            "QToolTip { background-color:%1; color:%2; border:1px solid %3; border-radius:3px; padding:4px 8px; font-family:'%4'; font-size:%5px; }")
            .arg(UiPalette::surfaceHex(), UiPalette::textHex(), UiPalette::borderHex(), UiMetrics::uiFontFamily())
            .arg(UiMetrics::bodyFontSize());

        if (m_menuWrapper)
        {
            m_menuWrapper->setStyleSheet(QStringLiteral(
                "QWidget#menuWrapper, QWidget#mMenuWidget, QWidget#mxRibbonTopRow, QStackedWidget#RibbonMenuStackeWidget {"
                "  background-color:%1; color:%2; border:none; }"
                "QFrame#menuBarSeparator { background-color:%3; color:%3; border:none; min-width:1px; max-width:1px; }")
                .arg(UiPalette::surfaceHex(), UiPalette::textHex(), UiPalette::borderHex()) + tooltipQss);
        }
        if (m_titleBar)
        {
            QShowEvent showEv;
            QApplication::sendEvent(m_titleBar, &showEv);
            m_titleBar->updateWindowState();
            m_titleBar->update();
        }

        const QString vpTopBg = (UiPalette::theme() == UiPalette::Theme::Dark)
            ? UiPalette::headerHex()
            : UiPalette::surfaceHex();

        css += QStringLiteral(
            "ads--CDockContainerWidget, ads--CDockSplitter { background:%14; border:none; }"
            "QToolTip { background-color:%6; color:%4; border:1px solid %2; border-radius:3px; padding:4px 8px; font-family:'%8'; font-size:%5px; }"
            "ads--CDockAreaWidget { background:%6; border:1px solid %2; }"
            "ads--CDockWidget { background:%6; border:none; }"
            "QScrollArea, QScrollArea > QWidget > QWidget { background:%6; border:none; }"
            "ads--CDockAreaTitleBar, ads--CDockAreaTabBar { background:%1; border:none; }"
            "ads--CDockAreaTitleBar { border-bottom:1px solid %2; min-height:%3px; }"
            "ads--CTitleBarButton, ads--CDockAreaTitleBar QAbstractButton, ads--CDockWidgetTab QAbstractButton, #tabCloseButton, ads--CDockWidgetTab > #tabCloseButton {"
            "  background:transparent; border:none; border-radius:3px; padding:2px; }"
            "ads--CTitleBarButton:hover, ads--CDockAreaTitleBar QAbstractButton:hover, ads--CDockWidgetTab QAbstractButton:hover, #tabCloseButton:hover, ads--CDockWidgetTab > #tabCloseButton:hover {"
            "  background:%7; border:none; }"
            "ads--CDockAreaTitleBar QLabel, ads--CDockAreaTitleBar QAbstractButton { font-family:'%8'; font-size:%5px; font-weight:400; }"
            "ads--CDockWidgetTab { background:%1; color:%4; height:%3px; padding:0; border:none; border-right:1px solid %2; }"
            "ads--CDockWidgetTab ads--CElidingLabel, ads--CDockWidgetTab QLabel { font-family:'%8'; color:%4; font-size:%5px; font-weight:400; background:transparent; border:none; }"
            "ads--CDockWidgetTab[activeTab=\"true\"] { background:%6; color:%4; border-bottom:1px solid %6; }"
            "ads--CDockWidgetTab[activeTab=\"true\"] ads--CElidingLabel, ads--CDockWidgetTab[activeTab=\"true\"] QLabel { color:%4; background:transparent; font-weight:400; }"
            "ads--CDockWidgetTab[activeTab=\"true\"]:hover { background:%6; }"
            "ads--CDockWidgetTab[activeTab=\"false\"] { background:%1; color:%12; }"
            "ads--CDockWidgetTab[activeTab=\"false\"] ads--CElidingLabel, ads--CDockWidgetTab[activeTab=\"false\"] QLabel { color:%12; background:transparent; font-weight:400; }"
            "ads--CDockWidgetTab[activeTab=\"false\"]:hover { background:%7; }"
            "QWidget[mxSurface=\"true\"], QWidget#mxTreeFilterBar { background:%6; color:%4; border:none; }"
            "QWidget#mxViewportTopBar { background:%13; color:%4; border:none; border-bottom:1px solid %2; }"
            "QFrame#mxVpBarSep { background:%2; color:%2; border:none; }"
            "QToolButton#mxVpIconBtn, QToolButton#mxVpMore { background:transparent; border:1px solid transparent; border-radius:3px; padding:1px; }"
            "QToolButton#mxVpIconBtn:hover, QToolButton#mxVpMore:hover { background:%7; border-color:%2; }"
            "QToolButton#mxVpIconBtn:checked { background:%10; border-color:%9; }"
            "QComboBox#mxVpToolbarCombo { background:%6; color:%4; border:1px solid %2; border-radius:4px; padding:1px 6px; font-family:'%8'; font-size:%5px; }"
            "QComboBox#mxVpToolbarCombo:hover, QComboBox#mxVpToolbarCombo:focus { border-color:%9; }QToolButton#mxVpMore::menu-indicator { image:none; width:0; }"
            "QTreeWidget#mxModelTree { background:%6; color:%4; border:none; outline:none; font-family:'%8'; font-size:%5px; }"
            "QTableWidget { background:%6; color:%4; border:1px solid %2; gridline-color:%2; font-family:'%8'; font-size:%5px; }"
            "QTableWidget::item:selected { background:%10; color:%11; }"
            "QHeaderView::section { background:%1; color:%4; border:none; border-bottom:1px solid %2; border-right:1px solid %2; padding:4px; }"
            "QLabel, QCheckBox { color:%4; background:transparent; font-family:'%8'; font-size:%5px; }"
            "QLineEdit, QComboBox, QDoubleSpinBox, QSpinBox { background:%6; color:%4; border:1px solid %2; border-radius:4px; padding:1px 5px; font-family:'%8'; font-size:%5px; }"
            "QLineEdit:focus, QComboBox:focus, QDoubleSpinBox:focus, QSpinBox:focus { border:1px solid %9; }"
            "QPushButton, QPushButton#mxSwatchBtn { min-width:0px; background:%6; color:%4; border:1px solid %2; border-radius:4px; padding:1px 6px; font-family:'%8'; font-size:%5px; }"
            "QPushButton#mxActionBtn { width:auto; min-width:0px; background:%6; color:%4; border:1px solid %2; border-radius:4px; padding:1px 5px; font-family:'%8'; font-size:%5px; }"
            "QPushButton:hover, QPushButton#mxActionBtn:hover, QPushButton#mxSwatchBtn:hover { background:%7; border-color:%9; }"
            "QPushButton:checked { background:%10; color:%9; border-color:%9; font-weight:600; }"
            "QPushButton#mxPickPillBtn { width:auto; min-width:0px; background:%10; color:%9; border:1px solid %9; border-radius:4px; padding:2px 5px; text-align:left; font-family:'%8'; font-size:%5px; }"
            "QScrollBar:vertical { background:transparent; width:6px; margin:2px 0; border:none; }"
            "QScrollBar::handle:vertical { background:%2; min-height:24px; border-radius:3px; }"
            "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical, QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical { background:none; height:0px; }"
            "ads--CDockContainerWidget ads--CDockSplitter::handle, ads--CDockSplitter::handle { background:%14; }"
            "ads--CDockContainerWidget ads--CDockSplitter::handle:horizontal, ads--CDockSplitter::handle:horizontal { width:5px; background:%14; }"
            "ads--CDockContainerWidget ads--CDockSplitter::handle:vertical, ads--CDockSplitter::handle:vertical { height:5px; background:%14; }"
            "ads--CDockContainerWidget ads--CDockSplitter::handle:hover, ads--CDockSplitter::handle:hover { background:%9; }")
            .arg(UiPalette::headerHex(), UiPalette::borderHex())
            .arg(UiMetrics::windowHeaderHeight())
            .arg(UiPalette::textHex())
            .arg(UiMetrics::bodyFontSize())
            .arg(UiPalette::surfaceHex(), UiPalette::hoverHex(), UiMetrics::uiFontFamily(), UiPalette::primaryHex(),
                 UiPalette::selectedHex(), UiPalette::selectedTextHex(), UiPalette::labelHex(), vpTopBg, UiPalette::workspaceHex());

        m_dockManager->setStyleSheet(css);
        emit viewportMetricsChanged();
        for (auto* sp : m_dockManager->findChildren<QSplitter*>())
        {
            if (sp && sp->objectName() != QStringLiteral("mxOutputSplitter"))
                sp->setHandleWidth(5);
        }
        for (QWidget* w : m_dockManager->findChildren<QWidget*>())
        {
            if (w->inherits("ads::CDockWidgetTab") || w->inherits("ads::CDockAreaTitleBar") ||
                (w->parentWidget() && w->parentWidget()->inherits("ads::CDockWidgetTab")))
            {
                if (QStyle* st = w->style())
                {
                    st->unpolish(w);
                    st->polish(w);
                }
                w->update();
            }
        }
        // 同步所有挂载的 mPanelBase 参数面板主题
        for (auto* pb : findChildren<MechMainWindow::mPanelBase*>())
            pb->applyTheme();
        updateViewportDockChrome();

        if (m_outputInfoWindow)
        {
            m_outputInfoWindow->applyTheme();
        }
        else if (m_logConsole)
        {
            QFont logFont;
            logFont.setFamilies({
                QStringLiteral("Consolas"),
                QStringLiteral("Noto Sans Mono"),
                QStringLiteral("DejaVu Sans Mono"),
                UiMetrics::uiFontFamily()
            });
            logFont.setPixelSize(UiMetrics::bodyFontSize());
            logFont.setStyleStrategy(QFont::PreferAntialias);
            m_logConsole->setFont(logFont);
            m_logConsole->setStyleSheet(QStringLiteral(
                "QTextEdit#motionOutput { background:%1; color:%2; border:none; border-top:1px solid %3; font-family:'%4'; font-size:%5px; padding:4px; }")
                .arg(UiPalette::surfaceHex(), UiPalette::textHex(), UiPalette::borderHex(), UiMetrics::uiFontFamily())
                .arg(UiMetrics::bodyFontSize()));
        }
        if (m_selectInfoWindow)
            m_selectInfoWindow->applyTheme();

        statusBar()->setStyleSheet(QStringLiteral(
            "QStatusBar { font-family:'%4'; font-size:%5px; font-weight:400; background:%1; color:%2; border-top:1px solid %3; }"
            "QStatusBar::item { border:none; }"
            "QStatusBar QLabel { font-family:'%4'; font-size:%5px; font-weight:400; color:%2; padding:0 6px; }"
            "QStatusBar QToolButton { font-family:'%4'; font-size:%5px; font-weight:400; background:transparent; color:%6; border:1px solid transparent; border-radius:3px; padding:0 8px; }"
            "QStatusBar QToolButton:hover { background:%7; border-color:%3; }"
            "QStatusBar QToolButton:checked { background:%8; color:%9; border-color:%9; }"
            "QToolTip { background-color:%10; color:%2; border:1px solid %3; border-radius:3px; padding:4px 8px; font-family:'%4'; font-size:%5px; }")
            .arg(UiPalette::workspaceHex(), UiPalette::textHex(), UiPalette::borderHex(), UiMetrics::uiFontFamily())
            .arg(UiMetrics::bodyFontSize())
            .arg(UiPalette::labelHex(), UiPalette::hoverHex(), UiPalette::selectedHex(), UiPalette::primaryHex(), UiPalette::surfaceHex()));

        // 停靠区切换字号时，状态栏同步按实际字宽和图标宽度重新排布。
        int buttonHeight = UiMetrics::statusButtonHeight();
        for (auto* button : {m_statusSelectBtn, m_statusLogBtn, m_statusXiaoMaiBtn})
        {
            if (!button) continue;
            button->ensurePolished();
            const QFontMetrics fm(button->font());
            const int icon = button->icon().isNull() ? 0 : button->iconSize().width() + 6;
            button->setMinimumWidth(fm.horizontalAdvance(button->text()) + icon + 22);
            buttonHeight = qMax(buttonHeight, fm.height() + 4);
        }
        for (auto* button : {m_statusSelectBtn, m_statusLogBtn, m_statusXiaoMaiBtn})
            if (button) button->setFixedHeight(buttonHeight);
        statusBar()->setFixedHeight(qMax(UiMetrics::statusBarHeight(), buttonHeight + 4));

        if (m_xiaoMaiWorkbench)
            m_xiaoMaiWorkbench->syncTheme();
    }

    void MxMainWindow::setExplosionPercent(int percent)
    {
        const int clamped = std::clamp(percent, 0, 100);
        if (m_defaultInspector)
            m_defaultInspector->syncExplosionSlider(clamped);
        const float factor = static_cast<float>(clamped) / 100.0f;
        if (m_primaryViewport)   m_primaryViewport->renderSettings().explosionFactor = factor;
        if (m_secondaryViewport) m_secondaryViewport->renderSettings().explosionFactor = factor;
        refreshPropertyAndSemanticPanels();
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    void MxMainWindow::setSectionEnabled(bool enabled)
    {
        if (m_defaultInspector)
            m_defaultInspector->syncSectionCheckbox(enabled);
        if (auto* vp = m_session.activeViewport ? m_session.activeViewport : m_primaryViewport)
            vp->renderSettings().sectionEnabled = enabled;
        emit viewportToolsChanged();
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
            if (dual && m_primaryViewport && m_secondaryViewport) {
                // 输出区可能与主视口共用纵向分隔条。仅均分同时包含两个视口的横向分隔条。
                for (auto* p=m_primaryViewport->parentWidget(); p; p=p->parentWidget()) {
                    auto* split = qobject_cast<QSplitter*>(p);
                    if (!split || split->orientation()!=Qt::Horizontal) continue;
                    int left = -1, right = -1;
                    for (int i=0;i<split->count();++i) {
                        if (split->widget(i)->isAncestorOf(m_primaryViewport)) left=i;
                        if (split->widget(i)->isAncestorOf(m_secondaryViewport)) right=i;
                    }
                    if (left<0 || right<0 || left==right) continue;
                    auto sizes = split->sizes();
                    const int total = sizes[left]+sizes[right];
                    if (total>0) {
                        sizes[left]=(total+1)/2;
                        sizes[right]=total/2;
                        split->setSizes(sizes);
                    }
                    break;
                }
            }
        }
        updateViewportDockChrome();
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    void MxMainWindow::refreshPropertyAndSemanticPanels()
    {
        emit viewportToolsChanged();
        if (m_defaultInspector)
            m_defaultInspector->refresh();
        if (m_selectInfoWindow)
        {
            m_selectInfoWindow->refreshFromCurrentSelection(false);
        }
        else if (m_statusFlyweightLbl)
        {
            m_statusFlyweightLbl->setText(m_session.selectionState.selectedHits.empty()
                ? QStringLiteral("选择: 无")
                : QStringLiteral("选择: %1 项").arg(m_session.selectionState.selectedHits.size()));
        }
    }

    void MxMainWindow::syncDynamicOutputDiagnostics()
    {
        if (!m_outputInfoWindow)
            return;

        QList<MxStructuredOutputEntry> entries;

        // 1. 多体动力学与机电液工作台实体关联与参数合法性实时检查
        if (m_motionWorkbench)
        {
            const auto& doc = m_motionWorkbench->motionDocument();
            struct ColMeta
            {
                const char* key;
                const char* moduleLabel;
                bool isErrorLevel;
            };
            static const ColMeta kCols[] = {
                {"bodies",              "运动体",     false},
                {"autoFlexBodies",      "柔性体",     true},
                {"importedMnfBodies",   "模态柔性体", true},
                {"joints",              "运动副",     true},
                {"couplings",           "耦合副",     true},
                {"drives",              "驱动",       true},
                {"springs",             "弹簧阻尼",   false},
                {"vectorForces",        "矢量载荷",   false},
                {"bushings",            "衬套力元",   false},
                {"contacts",            "接触碰撞",   false},
                {"sensors",             "传感器",     false},
                {"controllers",         "控制器",     true},
                {"hydraulicComponents", "液压回路",   false},
            };

            for (const auto& cm : kCols)
            {
                const QString colKey = QString::fromLatin1(cm.key);
                const QJsonArray arr = doc.collection(colKey);
                for (const QJsonValue& val : arr)
                {
                    const QJsonObject row = val.toObject();
                    const QString issue = m_motionWorkbench->computeEntityValidationIssue(colKey, row);
                    if (issue.isEmpty())
                        continue;

                    MxStructuredOutputEntry e;
                    e.type = cm.isErrorLevel ? QStringLiteral("错误") : QStringLiteral("警告");
                    e.module = QString::fromUtf8(cm.moduleLabel);
                    e.entityId = row.value(QStringLiteral("id")).toInt(-1);
                    e.object = row.value(QStringLiteral("name")).toString().trimmed();
                    if (e.object.isEmpty())
                        e.object = QStringLiteral("%1_%2").arg(e.module).arg(e.entityId);
                    e.explain = issue;
                    e.collectionKey = colKey;
                    entries.push_back(std::move(e));
                }
            }
        }

        // 2. 有限元网格单元雅可比反转与低质量单元动态检查
        for (const auto& nd : m_session.document.nodes())
        {
            if (nd.isSubAssembly || nd.protoId == 0)
                continue;
            const auto* pm = m_session.resolveNodeMesh(nd.nodeId);
            if (!pm)
                continue;
            const auto& rep = pm->report;
            if (rep.invertedElementCount > 0)
            {
                MxStructuredOutputEntry e;
                e.type = QStringLiteral("错误");
                e.module = QStringLiteral("网格");
                e.object = nd.name;
                e.entityId = static_cast<int>(nd.nodeId);
                e.explain = QStringLiteral("存在 %1 个雅可比反转四面体单元，求解前需修复网格质量")
                                .arg(rep.invertedElementCount);
                entries.push_back(std::move(e));
            }
            else if (rep.poorElementCount > 0)
            {
                MxStructuredOutputEntry e;
                e.type = QStringLiteral("警告");
                e.module = QStringLiteral("网格");
                e.object = nd.name;
                e.entityId = static_cast<int>(nd.nodeId);
                e.explain = QStringLiteral("存在 %1 个低质量单元，最小均值比质量 %2")
                                .arg(rep.poorElementCount)
                                .arg(rep.minTetMeanRatio, 0, 'f', 3);
                entries.push_back(std::move(e));
            }
        }

        m_outputInfoWindow->replaceDynamicInfoEntries(entries);
    }

    void MxMainWindow::appendLog(const QString& message)
    {
        if (m_outputInfoWindow)
        {
            m_outputInfoWindow->appendConsoleMessage(
                MxOutputInfoWindow::NormalMessage, message, false, true, true);
            return;
        }
        if (!m_logConsole)
            return;
        const QString ts = QDateTime::currentDateTime().toString(QStringLiteral("HH:mm:ss"));
        m_logConsole->append(QStringLiteral("[%1] %2").arg(ts, message));
    }

    void MxMainWindow::applyStandardDockColumnWidths(int treeWidthPx, int paramWidthPx, int bottomHeightPx)
    {
        if (!m_dockManager)
            return;

        if (m_treeDock && m_treeDock->dockAreaWidget())
        {
            m_treeDock->dockAreaWidget()->setMinimumWidth(160);
            m_treeDock->dockAreaWidget()->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
        }
        if (m_inspectorDock && m_inspectorDock->dockAreaWidget())
        {
            m_inspectorDock->dockAreaWidget()->setMinimumWidth(160);
            m_inspectorDock->dockAreaWidget()->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Expanding);
        }

        for (auto* sp : m_dockManager->findChildren<QSplitter*>())
        {
            if (sp && sp->objectName() != QStringLiteral("mxOutputSplitter"))
                sp->setHandleWidth(5);
        }

        const int totalW = std::max(width(), 1280);
        const int totalH = std::max(height() - 180, 560);

        auto subtreeContains = [](QWidget* root, QWidget* target) -> bool {
            return root && target && (root == target || root->isAncestorOf(target));
        };

        // 精确按 QSplitter 可见子项设置水平列宽与伸缩因子：跳过隐藏停靠区（如隐藏的剖切视图/副驾驶），防止隐藏槽位稀释比例导致栏宽被放大 1.66x
        for (auto* sp : m_dockManager->findChildren<QSplitter*>())
        {
            if (!sp || sp->count() < 2)
                continue;

            if (sp->orientation() == Qt::Horizontal)
            {
                const bool hasTree  = m_treeDock      && subtreeContains(sp, m_treeDock->dockAreaWidget());
                const bool hasParam = m_inspectorDock && subtreeContains(sp, m_inspectorDock->dockAreaWidget());
                const bool hasVp    = m_primaryViewportDock && subtreeContains(sp, m_primaryViewportDock->dockAreaWidget());
                if ((!hasTree && !hasParam) || (!hasVp && !(hasTree && hasParam)))
                    continue;

                QList<int> sizes;
                int usedLeft = 0;
                int vpSlotCount = 0;
                for (int i = 0; i < sp->count(); ++i)
                {
                    QWidget* cw = sp->widget(i);
                    if (!cw || cw->isHidden())
                    {
                        sizes.push_back(0);
                        sp->setStretchFactor(i, 0);
                        continue;
                    }

                    const bool cHasTree  = m_treeDock      && !m_treeDock->isClosed()      && subtreeContains(cw, m_treeDock->dockAreaWidget());
                    const bool cHasParam = m_inspectorDock && !m_inspectorDock->isClosed() && subtreeContains(cw, m_inspectorDock->dockAreaWidget());
                    const bool cHasVp    = m_primaryViewportDock && subtreeContains(cw, m_primaryViewportDock->dockAreaWidget());

                    if (cHasTree && !cHasParam && !cHasVp)
                    {
                        sizes.push_back(treeWidthPx);
                        usedLeft += treeWidthPx;
                        sp->setStretchFactor(i, 0);
                    }
                    else if (cHasParam && !cHasTree && !cHasVp)
                    {
                        sizes.push_back(paramWidthPx);
                        usedLeft += paramWidthPx;
                        sp->setStretchFactor(i, 0);
                    }
                    else if (cHasTree && cHasParam && !cHasVp)
                    {
                        const int combined = treeWidthPx + paramWidthPx + sp->handleWidth();
                        sizes.push_back(combined);
                        usedLeft += combined;
                        sp->setStretchFactor(i, 0);
                    }
                    else
                    {
                        sizes.push_back(-1);
                        ++vpSlotCount;
                        sp->setStretchFactor(i, cHasVp ? 1 : 0);
                    }
                }
                if (vpSlotCount > 0)
                {
                    const int availW = std::max(sp->width(), totalW);
                    const int eachRest = std::max(420, (availW - usedLeft) / vpSlotCount);
                    for (int& s : sizes)
                        if (s < 0) s = eachRest;
                }
                sp->setSizes(sizes);
            }
            else if (sp->orientation() == Qt::Vertical && bottomHeightPx > 0)
            {
                ads::CDockWidget* plotDock = m_motionWorkbench ? m_motionWorkbench->plotDock() : nullptr;
                const bool hasVp  = m_primaryViewportDock && subtreeContains(sp, m_primaryViewportDock->dockAreaWidget());
                const bool hasBot = (m_logDock && !m_logDock->isClosed() && subtreeContains(sp, m_logDock->dockAreaWidget()))
                                 || (m_selectInfoDock && !m_selectInfoDock->isClosed() && subtreeContains(sp, m_selectInfoDock->dockAreaWidget()))
                                 || (plotDock  && !plotDock->isClosed()  && subtreeContains(sp, plotDock->dockAreaWidget()));
                if (!hasVp || !hasBot)
                    continue;

                const int availH = std::max(sp->height(), totalH);
                QList<int> sizes;
                for (int i = 0; i < sp->count(); ++i)
                {
                    QWidget* cw = sp->widget(i);
                    if (!cw || cw->isHidden())
                    {
                        sizes.push_back(0);
                        sp->setStretchFactor(i, 0);
                        continue;
                    }
                    const bool cIsVp = m_primaryViewportDock && subtreeContains(cw, m_primaryViewportDock->dockAreaWidget());
                    sizes.push_back(cIsVp ? std::max(360, availH - bottomHeightPx) : bottomHeightPx);
                    sp->setStretchFactor(i, cIsVp ? 1 : 0);
                }
                sp->setSizes(sizes);
            }
        }
    }

    void MxMainWindow::applyWorkspaceLayoutPreset(int presetIndex)
    {
        ads::CDockWidget* plotDock = m_motionWorkbench ? m_motionWorkbench->plotDock() : nullptr;
        if (presetIndex == 0)
        {
            setDualViewportVisible(false);
            if (m_protoDock)      m_protoDock->toggleView(true);
            if (m_treeDock)       { m_treeDock->toggleView(true); m_treeDock->raise(); }
            if (m_inspectorDock)  m_inspectorDock->toggleView(true);
            if (m_selectInfoDock) m_selectInfoDock->toggleView(true);
            if (m_logDock)        m_logDock->toggleView(true);
            if (plotDock)         plotDock->toggleView(true);
            if (m_logDock)        m_logDock->raise();
            applyStandardDockColumnWidths(265, 250, 265);
        }
        else if (presetIndex == 1)
        {
            setDualViewportVisible(false);
            if (m_treeDock)       { m_treeDock->toggleView(true); m_treeDock->raise(); }
            if (m_inspectorDock)  m_inspectorDock->toggleView(true);
            if (m_selectInfoDock) m_selectInfoDock->toggleView(true);
            if (m_logDock)        m_logDock->toggleView(true);
            if (plotDock)         { plotDock->toggleView(true); plotDock->raise(); }
            applyStandardDockColumnWidths(265, 250, 320);
        }
        else if (presetIndex == 2)
        {
            setDualViewportVisible(false);
            if (m_treeDock)       { m_treeDock->toggleView(true); m_treeDock->raise(); }
            if (m_inspectorDock)  m_inspectorDock->toggleView(true);
            if (m_selectInfoDock) m_selectInfoDock->toggleView(false);
            if (m_logDock)        m_logDock->toggleView(false);
            if (plotDock)         plotDock->toggleView(false);
            applyStandardDockColumnWidths(265, 250, 0);
        }
        else if (presetIndex == 3)
        {
            if (m_treeDock)       { m_treeDock->toggleView(true); m_treeDock->raise(); }
            if (m_inspectorDock)  m_inspectorDock->toggleView(true);
            if (m_selectInfoDock) m_selectInfoDock->toggleView(true);
            if (m_logDock)        m_logDock->toggleView(true);
            if (plotDock)         plotDock->toggleView(true);
            setDualViewportVisible(true);
            applyStandardDockColumnWidths(265, 250, 240);
        }

        if (m_statusSelectBtn && m_selectInfoDock)
        {
            QSignalBlocker b(m_statusSelectBtn);
            m_statusSelectBtn->setChecked(!m_selectInfoDock->isClosed());
        }
        if (m_statusLogBtn && m_logDock)
        {
            QSignalBlocker b(m_statusLogBtn);
            m_statusLogBtn->setChecked(!m_logDock->isClosed());
        }
        updateViewportDockChrome();
        MxRender::MxBgfxContext::instance().requestFrame();
    }

    void MxMainWindow::showLayoutManagerMenu()
    {
        mUiMenu menu(this);
        auto addDockToggle = [&](const QString& label, ads::CDockWidget* dock) {
            if (!dock) return;
            QAction* act = menu.addAction(label);
            act->setCheckable(true);
            act->setChecked(!dock->isClosed());
            connect(act, &QAction::triggered, this, [this, dock](bool checked) {
                dock->toggleView(checked);
                if (checked) dock->raise();
                if (dock == m_logDock && m_statusLogBtn)
                {
                    QSignalBlocker b(m_statusLogBtn);
                    m_statusLogBtn->setChecked(checked);
                }
                if (dock == m_selectInfoDock && m_statusSelectBtn)
                {
                    QSignalBlocker b(m_statusSelectBtn);
                    m_statusSelectBtn->setChecked(checked);
                }
                updateViewportDockChrome();
                MxRender::MxBgfxContext::instance().requestFrame();
            });
        };

        addDockToggle(QStringLiteral("模型树窗口"),   m_treeDock);
        addDockToggle(QStringLiteral("视图设置窗口"), m_protoDock);
        addDockToggle(QStringLiteral("参数属性面板"), m_inspectorDock);
        addDockToggle(QStringLiteral("信息输出窗口"), m_logDock);
        addDockToggle(QStringLiteral("选择信息窗口"), m_selectInfoDock);
        addDockToggle(QStringLiteral("响应曲线窗口"), m_motionWorkbench ? m_motionWorkbench->plotDock() : nullptr);
        addDockToggle(QStringLiteral("小迈智能体窗口"), m_xiaoMaiWorkbench ? m_xiaoMaiWorkbench->copilotDock() : nullptr);
        addDockToggle(QStringLiteral("剖切对照视口"), m_secondaryViewportDock);

        menu.addSeparator();
        menu.addAction(resIcon(QStringLiteral("homepage/bujuyi3x.png")),               QStringLiteral("标准工作台默认布局"), this, [this] { applyWorkspaceLayoutPreset(0); });
        menu.addAction(resIcon(QStringLiteral("BrowserTree/motion_curveChildItem.png")), QStringLiteral("仿真结果与曲线分析布局"), this, [this] { applyWorkspaceLayoutPreset(1); });
        menu.addAction(resIcon(QStringLiteral("CenterMainWindow/1.svg")),              QStringLiteral("沉浸式大视口几何造型布局"), this, [this] { applyWorkspaceLayoutPreset(2); });
        menu.addAction(resIcon(QStringLiteral("CenterMainWindow/2@纵分.svg")),         QStringLiteral("双视口剖切与曲线同屏对照布局"), this, [this] { applyWorkspaceLayoutPreset(3); });

        menu.addSeparator();
        menu.addAction(resIcon(QStringLiteral("homepage/baocun.png")), QStringLiteral("保存当前自定义布局"), this, [this] {
            if (!m_dockManager) return;
            QSettings settings(QStringLiteral("MxSim"), QStringLiteral("MxSimStudio"));
            settings.setValue(QStringLiteral("workspace/customDockState"), m_dockManager->saveState());
            appendLog(QStringLiteral("布局管理：已保存当前自定义停靠布局"));
        });
        menu.addAction(resIcon(QStringLiteral("homepage/chongzhibuju3x.png")), QStringLiteral("恢复已保存自定义布局"), this, [this] {
            if (!m_dockManager) return;
            QSettings settings(QStringLiteral("MxSim"), QStringLiteral("MxSimStudio"));
            const QByteArray saved = settings.value(QStringLiteral("workspace/customDockState")).toByteArray();
            if (!saved.isEmpty() && m_dockManager->restoreState(saved))
                updateViewportDockChrome();
            else
                applyWorkspaceLayoutPreset(0);
        });

        ThemeManager::applyMenuStyle(&menu);
        menu.exec(QCursor::pos());
    }

    void MxMainWindow::setSnapshotCanvasSize(int pixelWidth, int pixelHeight)
    {
        const qreal dpr = std::max(devicePixelRatioF(), 1.0);
        const int logW = std::max(1024, static_cast<int>(std::ceil(pixelWidth  / dpr)));
        const int logH = std::max(640,  static_cast<int>(std::ceil(pixelHeight / dpr)));
        setProperty("mxSnapshotCanvasPixels", QSize(pixelWidth, pixelHeight));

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
            applyStandardDockColumnWidths(265, 250, 275);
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
        // QPainter 已按窗口像素比缩放，以下坐标均为实际控件的逻辑坐标。

        auto overlayViewport = [&](MxRender::MxBgfxViewport* vp) {
            if (!vp || !vp->isVisible() || vp->window() != this)
                return;
            const QImage gpuImg = vp->grabFramebufferImage();
            if (gpuImg.isNull())
                return;
            const QPoint topLeftLogical = vp->mapTo(this, QPoint(0, 0));
            const QRect targetRect(topLeftLogical, vp->size());
            painter.save();
            if (auto* host=vp->parentWidget()) {
                QRect clip(host->mapTo(this,QPoint(0,0)),host->size());
                if (auto* strip=host->findChild<QWidget*>("mxViewportTopBar",Qt::FindDirectChildrenOnly))
                    clip.setTop(strip->mapTo(this,QPoint(0,strip->height())).y());
                painter.setClipRect(clip);
            }
            painter.drawImage(targetRect,gpuImg);
            painter.restore();
        };

        overlayViewport(m_primaryViewport);
        overlayViewport(m_secondaryViewport);
        if (m_xiaoMaiWorkbench)
            m_xiaoMaiWorkbench->compositeFloatingOverlays(painter, mapToGlobal(QPoint(0, 0)), width());

        // 将当前打开的非模态多体检视器对话框（如五页签状态空间/Bode 检视器、约束诊断窗、机电液原理图）同步合成至整窗截图
        for (QDialog* dlg : findChildren<QDialog*>())
        {
            if (!dlg || !dlg->isVisible() || !dlg->isWindow())
                continue;
            const QPixmap dlgPix = dlg->grab();
            if (dlgPix.isNull())
                continue;
            const QPoint localPos = mapFromGlobal(dlg->mapToGlobal(QPoint(0,0)));
            painter.drawPixmap(localPos, dlgPix);
        }
        painter.end();
        // 分数缩放将物理尺寸向上取整到逻辑像素，再抓取时可能多出一个边缘像素。
        // 只在画布大小仍匹配时去掉舍入余量。普通截屏和用户调整过的窗口保持原尺寸。
        const auto pixels = property("mxSnapshotCanvasPixels").toSize();
        const int edge = static_cast<int>(std::ceil(composite.devicePixelRatioF()));
        const auto diff = composite.size() - pixels;
        if (pixels.isValid() && !pixels.isEmpty() && composite.size() != pixels &&
            diff.width() >= 0 && diff.height() >= 0 && diff.width() < edge && diff.height() < edge)
            return composite.copy(QRect(QPoint(), pixels));
        return composite;
    }
} // namespace MxUi
