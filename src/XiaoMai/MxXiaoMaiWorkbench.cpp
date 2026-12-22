#include "XiaoMai/MxXiaoMaiWorkbench.h"
#include "MotionWorkbench/MxMotionWorkbench.h"

#include "RenderBgfx/MxBgfxViewport.h"
#include "UiShell/MxAsyncTaskRunner.h"
#include "UiShell/MxMainWindow.h"
#include "XiaoMai/MxXiaoMaiConfigDialog.h"

#include "UiPalette.h"
#include "mRibbonWidget.h"

#include <DockAreaWidget.h>
#include <DockManager.h>
#include <DockWidget.h>

#include <QApplication>
#include <QCoreApplication>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFile>
#include <QFileDialog>
#include <QInputDialog>
#include <QJsonDocument>
#include <QPointer>
#include <QRegularExpression>
#include <QJsonObject>
#include <QMap>
#include <QMetaObject>
#include <QShortcut>
#include <QSplitter>
#include <QThread>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <thread>

using MxFunctions::UiPalette;

namespace MxXiaoMai
{
    namespace
    {
        QString quickActionDisplayPrompt(const QString& key)
        {
            static const QMap<QString, QString> kPrompts{
                {QStringLiteral("diagnose"),       QStringLiteral("检查几何、网格和多体自由度")},
                {QStringLiteral("geo-wizard"),     QStringLiteral("建立带圆角的轴承座")},
                {QStringLiteral("sketch-extrude"), QStringLiteral("在 XY 基准面绘制五孔安装法兰约束草图并拉伸成体")},
                {QStringLiteral("mesh-all"),       QStringLiteral("并行剖分全装配三维四面体有限元网格并统计雅可比质量")},
                {QStringLiteral("cad-to-motion"),  QStringLiteral("从三维 CAD 装配自动识别生成运动体与同轴旋转副")},
                {QStringLiteral("rigid-to-flex"),  QStringLiteral("将活动运动体转换为自动柔性体并提取模态与耦合网格")},
                {QStringLiteral("mp-schematic"),   QStringLiteral("打开二维交互机电液回路原理图工作台")},
                {QStringLiteral("solve"),          QStringLiteral("立即执行当前方案多体与刚柔耦合求解")},
                {QStringLiteral("interpret"),      QStringLiteral("查看各通道的绝对峰值与均方根，优先列出测量与载荷")},
                {QStringLiteral("focus-peak"),     QStringLiteral("查看各通道的最小值、最大值和时程曲线")},
                {QStringLiteral("contour"),        QStringLiteral("切换至 Von Mises 等效动应力三维变形云图并定位峰值帧")},
                {QStringLiteral("animate"),        QStringLiteral("切换至 Von Mises 等效动应力三维变形云图并定位峰值帧")},
                {QStringLiteral("sweep"),          QStringLiteral("执行多水平自动参数扫描批算对比")},
                {QStringLiteral("profile"),        QStringLiteral("执行多水平自动参数扫描批算对比")},
                {QStringLiteral("report"),         QStringLiteral("打开多模板工程签审计算书生成器")},
                {QStringLiteral("export-report"),  QStringLiteral("打开多模板工程签审计算书生成器")}
            };
            return kPrompts.value(key.trimmed().toLower(), key.trimmed());
        }

        QString compactJsonText(const QJsonObject& obj)
        {
            return QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact));
        }
    } // namespace

    MxXiaoMaiWorkbench::MxXiaoMaiWorkbench(MxUi::MxMainWindow* mainWindow, QObject* parent)
        : QObject(parent)
        , m_mainWin(mainWindow)
        , m_toolEngine(std::make_unique<MxXiaoMaiToolEngine>(mainWindow, this))
        , m_mcpBridge(std::make_unique<MxXiaoMaiMcpBridge>(this))
        , m_lifeToken(std::make_shared<AsyncLifeToken>())
    {
    }

    MxXiaoMaiWorkbench::~MxXiaoMaiWorkbench()
    {
        teardownUi();
    }

    void MxXiaoMaiWorkbench::teardownUi()
    {
        if (m_mcpBridge)
            m_mcpBridge->stop();
        if (m_lifeToken)
        {
            m_lifeToken->cancel.store(true);
            m_lifeToken->alive.store(false);
            std::lock_guard<std::mutex> lk(m_lifeToken->hitlMutex);
            if (m_lifeToken->cancelPendingHitl)
            {
                auto fn = std::move(m_lifeToken->cancelPendingHitl);
                fn(HitlDecision::Cancelled);
            }
        }
        MxUi::MxAsyncTaskRunner::reportStatusProgress(false, 0, false, QString());
        MxXiaoMaiHitlCards::clearProposalHighlight(m_mainWin);
        onActiveStateChanged = nullptr;
        if (m_copilotDock)
            m_copilotDock->disconnect(this);

        if (m_chatPanel)
        {
            m_chatPanel->onSendPrompt             = nullptr;
            m_chatPanel->onQuickAction            = nullptr;
            m_chatPanel->onToggleDockMode         = nullptr;
            m_chatPanel->onToggleWideMode         = nullptr;
            m_chatPanel->onOpenConfig             = nullptr;
            m_chatPanel->onSelectProfile          = nullptr;
            m_chatPanel->onNewSessionRequested    = nullptr;
            m_chatPanel->onSwitchSessionRequested = nullptr;
            m_chatPanel->onRenameSessionRequested = nullptr;
            m_chatPanel->onPinSessionRequested    = nullptr;
            m_chatPanel->onDeleteSessionRequested = nullptr;
            m_chatPanel->onExportSessionRequested = nullptr;
            m_chatPanel->onClearHistory           = nullptr;
            m_chatPanel->onCancelStream           = nullptr;
            m_chatPanel->onUndoWorkspace     = nullptr;
            m_chatPanel->onUndoToTxId        = nullptr;
            m_chatPanel->onExportScriptRequested = nullptr;
            m_chatPanel->onSopStageClicked   = nullptr;
            m_chatPanel->onEntityLinkClicked = nullptr;
            m_chatPanel->onCloseRequested    = nullptr;
        }
        if (m_mascot)
        {
            m_mascot->onMascotClickedToggleChat = nullptr;
            m_mascot->onRequestDockMode         = nullptr;
            m_mascot->onRequestOpenConfig       = nullptr;
            m_mascot->onQuickActionTriggered    = nullptr;
            m_mascot->onVisibilityChanged       = nullptr;
            if (m_mascot->floatingDrawer())
                m_mascot->floatingDrawer()->onCloseRequested = nullptr;
            m_mascot->hideSpeechBubble();
            if (m_mascot->floatingDrawer())
                m_mascot->floatingDrawer()->hide();
            m_mascot->hide();
        }
        if (m_toolEngine)
            m_toolEngine->clearSnapshot();
    }

    void MxXiaoMaiWorkbench::onMainWindowCreated(QMainWindow* mainWindow,
                                                 MechMainWindow::IRibbonHost* ribbonHost)
    {
        ensureUiCreated();
        ensureCopilotDockCreated();
        // 测量回归与练习录制在独立进程执行，不能覆盖交互实例的本机服务发现文件。
        if(!QCoreApplication::arguments().contains("--measurement-smoke"))startLocalMcpBridge();

        if (mainWindow)
        {
            auto* f2Shortcut = new QShortcut(QKeySequence(Qt::Key_F2), mainWindow);
            connect(f2Shortcut, &QShortcut::activated, this, &MxXiaoMaiWorkbench::toggleVisibility);
        }

        if (!ribbonHost)
            return;

        const QString xmIcon = QStringLiteral(":/Motion/XiaoMai/xiaomai_avatar.png");
        const QString dockIcon = QStringLiteral(":/mMainWidgets/Icon/homepage/bujuer3x.png");
        const QString cfgIcon  = QStringLiteral(":/mMainWidgets/Icon/菜单栏设置.svg");

        // 1. 主页 Ribbon -> 智能助手
        if (auto* gHome = ribbonHost->addGroup(QStringLiteral("主页"), QStringLiteral("智能助手")))
        {
            QToolButton* btnFloat = gHome->addToolBtn(QStringLiteral("小迈助手"), QString(), 0, 0, 2, 1, QSize(28, 28));
            ribbonHost->setQToolButton(
                btnFloat,
                QStringLiteral("小迈助手"),
                xmIcon,
                QStringLiteral("在三维视口中按 F2 显示或隐藏小迈助手"),
                Qt::ToolButtonTextUnderIcon);
            connect(btnFloat, &QToolButton::clicked, this, [this] {
                if (!isChatVisible())
                {
                    if (m_dockedMode) showDockedCopilot();
                    else              showFloatingCompanion(true);
                }
                else
                {
                    toggleVisibility();
                }
            });

            QToolButton* btnDock = gHome->addToolBtn(QStringLiteral("停靠副驾驶"), QString(), 0, 1, 1, 1, QSize(18, 18));
            ribbonHost->setQToolButton(
                btnDock,
                QStringLiteral("停靠副驾驶"),
                dockIcon,
                QStringLiteral("切换停靠或悬浮窗口"),
                Qt::ToolButtonTextBesideIcon);
            connect(btnDock, &QToolButton::clicked, this, &MxXiaoMaiWorkbench::toggleDockAndFloatMode);

            QToolButton* btnCfg = gHome->addToolBtn(QStringLiteral("模型配置"), QString(), 1, 1, 1, 1, QSize(18, 18));
            ribbonHost->setQToolButton(
                btnCfg,
                QStringLiteral("模型配置"),
                cfgIcon,
                QStringLiteral("配置模型接口或查看工具列表"),
                Qt::ToolButtonTextBesideIcon);
            connect(btnCfg, &QToolButton::clicked, this, &MxXiaoMaiWorkbench::openConfigDialog);
        }

        // 2. 几何 Ribbon -> 智能建模快捷入口
        if (auto* gGeo = ribbonHost->addGroup(QStringLiteral("几何"), QStringLiteral("智能建模")))
        {
            QToolButton* btnGeoAi = gGeo->addToolBtn(QStringLiteral("小迈造型"), QString(), 0, 0, 2, 1, QSize(28, 28));
            ribbonHost->setQToolButton(
                btnGeoAi,
                QStringLiteral("小迈造型"),
                xmIcon,
                QStringLiteral("使用自然语言或工程剧本驱动参数化草图拉伸、布尔特征、孔与圆角建模"),
                Qt::ToolButtonTextUnderIcon);
            connect(btnGeoAi, &QToolButton::clicked, this, [this] {
                if (m_dockedMode) showDockedCopilot(1);
                else              showFloatingCompanion(true, 1);
            });
        }

        // 3. 求解 Ribbon -> 智能仿真快捷入口
        if (auto* gSolve = ribbonHost->addGroup(QStringLiteral("求解"), QStringLiteral("智能助手")))
        {
            QToolButton* btnSimAi = gSolve->addToolBtn(QStringLiteral("小迈助手"), QString(), 0, 0, 2, 1, QSize(28, 28));
            ribbonHost->setQToolButton(
                btnSimAi,
                QStringLiteral("小迈助手"),
                xmIcon,
                QStringLiteral("呼出小迈执行自由度体检、刚转柔模态提取、多组参数扫描与结果峰值解读"),
                Qt::ToolButtonTextUnderIcon);
            connect(btnSimAi, &QToolButton::clicked, this, [this] {
                if (m_dockedMode) showDockedCopilot(0);
                else              showFloatingCompanion(true, 0);
            });

            QToolButton* btnSimCfg = gSolve->addToolBtn(QStringLiteral("模型配置"), QString(), 0, 1, 2, 1, QSize(28, 28));
            ribbonHost->setQToolButton(
                btnSimCfg,
                QStringLiteral("模型配置"),
                cfgIcon,
                QStringLiteral("配置智能体大模型连接与系统提示词"),
                Qt::ToolButtonTextUnderIcon);
            connect(btnSimCfg, &QToolButton::clicked, this, &MxXiaoMaiWorkbench::openConfigDialog);
        }
    }

    void MxXiaoMaiWorkbench::ensureUiCreated()
    {
        if (m_mascot && m_chatPanel)
            return;

        m_mascot = new MxXiaoMaiMascot(m_mainWin);
        m_chatPanel = new MxXiaoMaiChatPanel(m_mascot->avatarPixmap(), m_mascot->floatingDrawer());
        m_chatPanel->setToolCountBadge(m_toolEngine->toolCount());
        m_mascot->floatingDrawer()->mountChatPanel(m_chatPanel);

        // 绑定悬浮精灵交互回调
        m_mascot->onMascotClickedToggleChat = [this] {
            if (m_dockedMode)
                showDockedCopilot();
            else
                m_mascot->setFloatingChatOpen(!m_mascot->isFloatingChatOpen());
            notifyActiveState();
        };
        m_mascot->onRequestDockMode = [this] { showDockedCopilot(); };
        m_mascot->onRequestOpenConfig = [this] { openConfigDialog(); };
        m_mascot->onQuickActionTriggered = [this](const QString& key) {
            if (!m_dockedMode)
                showFloatingCompanion(true);
            else
                showDockedCopilot();
            triggerQuickAction(key);
        };
        m_mascot->onVisibilityChanged = [this](bool) { notifyActiveState(); };
        m_mascot->floatingDrawer()->onCloseRequested = [this] { notifyActiveState(); };

        // 绑定统一对话面板回调
        m_chatPanel->onSendPrompt = [this](const QString& text, bool attachVp) {
            submitUserPrompt(text, attachVp);
        };
        m_chatPanel->onQuickAction = [this](const QString& key) {
            triggerQuickAction(key);
        };
        m_chatPanel->onToggleDockMode = [this] {
            toggleDockAndFloatMode();
        };
        m_chatPanel->onToggleWideMode = [this](bool wide) {
            if (!m_dockedMode && m_mascot && m_mascot->floatingDrawer())
            {
                m_mascot->floatingDrawer()->setWideMode(wide);
                m_mascot->positionPopups();
            }
        };
        m_chatPanel->onOpenConfig = [this] { openConfigDialog(); };
        m_chatPanel->onSelectProfile = [this](const QString& profileId) {
            switchActiveProfile(profileId, true);
        };
        m_chatPanel->onNewSessionRequested = [this] {
            createNewChatSession();
        };
        m_chatPanel->onSwitchSessionRequested = [this](const QString& sessionId) {
            switchChatSession(sessionId);
        };
        m_chatPanel->onRenameSessionRequested = [this](const QString& sessionId) {
            renameSessionInteractive(sessionId);
        };
        m_chatPanel->onPinSessionRequested = [this](const QString& sessionId, bool pinned) {
            setChatSessionPinned(sessionId, pinned);
        };
        m_chatPanel->onDeleteSessionRequested = [this](const QString& sessionId) {
            deleteChatSession(sessionId);
        };
        m_chatPanel->onExportSessionRequested = [this](bool asMarkdown) {
            exportActiveSessionInteractive(asMarkdown);
        };
        m_chatPanel->onClearHistory = [this] {
            resetLifeTokenAndAbortStream();
            m_llmConversation = QJsonArray();
            m_workflowState.reset();
            m_activeSession.items.clear();
            m_activeSession.llmConversation = QJsonArray();
            if (!m_activeSession.titleLockedByUser)
                m_activeSession.title = QStringLiteral("新对话");
            MxXiaoMaiSessionStore::saveSession(m_activeSession, true);
            m_chatPanel->setSopStages(m_workflowState.stages(), true);
            m_chatPanel->clearConversation();
            refreshProfileAndSessionBars();
        };
        m_chatPanel->onCancelStream = [this] { cancelActiveStream(); };
        m_chatPanel->onUndoWorkspace = [this] {
            QString summary;
            if (m_toolEngine->undoLastWorkspaceSnapshot(&summary))
            {
                syncScriptDrawerUi();
                m_chatPanel->addMessage(QStringLiteral("已原子回滚工作区：**%1**。").arg(summary), false);
                if (m_mainWin)
                    m_mainWin->appendLog(QStringLiteral("小迈智能体 · %1").arg(summary));
                if (m_mascot && m_mascot->isVisible())
                    m_mascot->playAction(XiaoMaiAction::HeadNod, XiaoMaiExpression::Happy, 1600);
            }
        };
        m_chatPanel->onUndoToTxId = [this](const QString& txId) {
            QString summary;
            if (m_toolEngine->undoToTxId(txId, &summary))
            {
                syncScriptDrawerUi();
                m_chatPanel->addMessage(QStringLiteral("已按脚本时间线回滚：**%1**。").arg(summary), false);
                if (m_mainWin)
                    m_mainWin->appendLog(QStringLiteral("小迈多步撤销 · %1").arg(summary));
            }
        };
        m_chatPanel->onExportScriptRequested = [this] { exportReproducibleScriptDialog(); };
        m_chatPanel->onSopStageClicked = [this](int stageIdx) { handleSopStageClicked(stageIdx); };
        m_chatPanel->setSopStages(m_workflowState.stages(), true);
        syncScriptDrawerUi();
        m_chatPanel->onEntityLinkClicked = [this](const QString& scheme, int id) {
            QString toast;
            if (m_toolEngine->focusEntityByLink(scheme, id, &toast))
            {
                if (m_mainWin && !toast.isEmpty())
                    m_mainWin->appendLog(QStringLiteral("小迈视口聚焦 · %1").arg(toast));
            }
        };
        m_chatPanel->onCloseRequested = [this] {
            if (m_dockedMode)
            {
                if (m_copilotDock)
                    m_copilotDock->toggleView(false);
            }
            else if (m_mascot)
            {
                m_mascot->setFloatingChatOpen(false);
            }
            notifyActiveState();
        };

        refreshModelBadge();
        loadOrInitPersistentSession();
        refreshProfileAndSessionBars();
    }

    void MxXiaoMaiWorkbench::ensureCopilotDockCreated()
    {
        if (m_copilotDock || !m_mainWin || !m_mainWin->dockManager())
            return;

        ensureUiCreated();

        m_dockHost = new QWidget(m_mainWin);
        m_dockHost->setProperty("mxSurface", true);
        m_dockHost->setAttribute(Qt::WA_StyledBackground, true);
        m_dockHost->setMinimumWidth(330);
        m_dockHostLayout = new QVBoxLayout(m_dockHost);
        m_dockHostLayout->setContentsMargins(0, 0, 0, 0);
        m_dockHostLayout->setSpacing(0);

        m_copilotDock = new ads::CDockWidget(QStringLiteral("小迈助手"));
        m_copilotDock->setObjectName(QStringLiteral("dock_xiaomai_copilot"));
        m_copilotDock->setWidget(m_dockHost, ads::CDockWidget::ForceNoScrollArea);

        m_mainWin->dockManager()->addDockWidget(ads::RightDockWidgetArea, m_copilotDock);
        m_copilotDock->toggleView(false);

        connect(m_copilotDock, &ads::CDockWidget::viewToggled, this, [this](bool open) {
            if (m_switchingMode)
                return;
            if (open && !m_dockedMode)
            {
                // 用户从“管理布局”菜单直接勾选打开了小迈停靠窗：自动将面板无损迁入停靠宿主
                showDockedCopilot();
                return;
            }
            if (open && m_chatPanel)
                m_chatPanel->rebalanceBubbleWidths();
            notifyActiveState();
        });
    }

    ads::CDockWidget* MxXiaoMaiWorkbench::copilotDock()
    {
        ensureCopilotDockCreated();
        return m_copilotDock;
    }

    void MxXiaoMaiWorkbench::showFloatingCompanion(bool openChatDrawer, int focusDomainTab)
    {
        ensureUiCreated();

        if (m_dockedMode)
        {
            m_switchingMode = true;
            if (m_dockHostLayout && m_chatPanel)
                m_dockHostLayout->removeWidget(m_chatPanel);
            if (m_copilotDock)
                m_copilotDock->toggleView(false);
            m_mascot->floatingDrawer()->mountChatPanel(m_chatPanel);
            m_dockedMode    = false;
            m_switchingMode = false;
        }

        if (focusDomainTab >= 0 && m_chatPanel)
            m_chatPanel->selectDomainTab(focusDomainTab);

        m_mascot->setUserEnabled(true);
        m_mascot->show();
        m_mascot->raise();
        m_mascot->syncToHostGeometry();
        m_mascot->setFloatingChatOpen(openChatDrawer);
        if (!openChatDrawer)
        {
            m_mascot->playAction(XiaoMaiAction::WaveHello, XiaoMaiExpression::Wink, 2200);
            m_mascot->showSpeechBubble(QStringLiteral("小迈已就绪，点击可展开工程对话面板。"), 3600);
        }
        notifyActiveState();
    }

    void MxXiaoMaiWorkbench::showDockedCopilot(int focusDomainTab)
    {
        ensureUiCreated();
        ensureCopilotDockCreated();
        if (!m_copilotDock || !m_dockHostLayout)
            return;

        m_switchingMode = true;
        if (m_mascot)
        {
            m_mascot->hideSpeechBubble();
            m_mascot->setFloatingChatOpen(false);
            m_mascot->setUserEnabled(false);
            m_mascot->hide();
        }

        if (m_mascot && m_mascot->floatingDrawer()->chatPanel() == m_chatPanel)
            m_mascot->floatingDrawer()->takeChatPanel();

        if (m_chatPanel->parentWidget() != m_dockHost)
        {
            m_chatPanel->setParent(m_dockHost);
            m_dockHostLayout->addWidget(m_chatPanel);
        }
        m_chatPanel->setDockedPresentation(true);
        m_chatPanel->show();
        if (focusDomainTab >= 0)
            m_chatPanel->selectDomainTab(focusDomainTab);

        m_dockedMode = true;
        m_copilotDock->toggleView(true);
        m_copilotDock->raise();

        if (m_mainWin && m_mainWin->dockManager())
        {
            if (ads::CDockAreaWidget* area = m_copilotDock->dockAreaWidget())
            {
                const int hostW = std::max(1024, m_mainWin->width());
                const int copilotW = std::clamp(static_cast<int>(hostW * 0.28), 380, 460);
                if (auto* splitter = qobject_cast<QSplitter*>(area->parentWidget()))
                {
                    const int cnt = splitter->count();
                    const int areaIdx = splitter->indexOf(area);
                    if (cnt >= 2 && areaIdx >= 0)
                    {
                        QList<int> sizes = splitter->sizes();
                        int totalW = 0;
                        for (int s : sizes) totalW += s;
                        if (totalW < copilotW + 320)
                            totalW = std::max(copilotW + 360, hostW - 560);
                        int visOthers = 0;
                        for (int i = 0; i < cnt; ++i)
                        {
                            if (i != areaIdx && splitter->widget(i) && !splitter->widget(i)->isHidden())
                                ++visOthers;
                        }
                        const int remW = std::max(320, totalW - copilotW);
                        QList<int> nextSizes;
                        nextSizes.reserve(cnt);
                        for (int i = 0; i < cnt; ++i)
                        {
                            if (i == areaIdx)
                                nextSizes.push_back(copilotW);
                            else if (splitter->widget(i) && !splitter->widget(i)->isHidden())
                                nextSizes.push_back(remW / std::max(1, visOthers));
                            else
                                nextSizes.push_back(0);
                        }
                        splitter->setSizes(nextSizes);
                    }
                    else
                    {
                        m_mainWin->dockManager()->setSplitterSizes(area, {std::max(420, hostW - copilotW), copilotW});
                    }
                }
                else
                {
                    m_mainWin->dockManager()->setSplitterSizes(area, {std::max(420, hostW - copilotW), copilotW});
                }
            }
        }
        m_switchingMode = false;

        m_chatPanel->rebalanceBubbleWidths();
        m_chatPanel->focusInput();
        notifyActiveState();
    }

    void MxXiaoMaiWorkbench::toggleDockAndFloatMode()
    {
        if (m_dockedMode && m_copilotDock && !m_copilotDock->isClosed())
            showFloatingCompanion(true);
        else
            showDockedCopilot();
    }

    void MxXiaoMaiWorkbench::toggleVisibility()
    {
        ensureUiCreated();
        if (m_dockedMode)
        {
            if (m_copilotDock && !m_copilotDock->isClosed())
                m_copilotDock->toggleView(false);
            else
                showDockedCopilot();
            notifyActiveState();
            return;
        }

        if (!m_mascot->isVisible())
        {
            showFloatingCompanion(true);
        }
        else if (!m_mascot->isFloatingChatOpen())
        {
            m_mascot->setFloatingChatOpen(true);
            notifyActiveState();
        }
        else
        {
            m_mascot->setUserEnabled(false);
            m_mascot->hideSpeechBubble();
            m_mascot->setFloatingChatOpen(false);
            m_mascot->hide();
            notifyActiveState();
        }
    }

    bool MxXiaoMaiWorkbench::isAssistantActive() const
    {
        if (m_dockedMode)
            return m_copilotDock && !m_copilotDock->isClosed();
        return m_mascot && m_mascot->isVisible();
    }

    bool MxXiaoMaiWorkbench::isChatVisible() const
    {
        if (m_dockedMode)
            return m_copilotDock && !m_copilotDock->isClosed();
        return m_mascot && m_mascot->isVisible() && m_mascot->isFloatingChatOpen();
    }

    void MxXiaoMaiWorkbench::notifyActiveState()
    {
        if (onActiveStateChanged)
            onActiveStateChanged(isAssistantActive());
    }

    void MxXiaoMaiWorkbench::openConfigDialog()
    {
        ensureUiCreated();
        const QString mcpInfo = (m_mcpBridge && m_mcpBridge->isRunning())
            ? QStringLiteral("%1 · 发现文件：%2").arg(m_mcpBridge->endpointUrl(), m_mcpBridge->discoveryFilePath())
            : QStringLiteral("未启动");
        MxXiaoMaiConfigDialog dlg(m_toolEngine->catalog(), m_mainWin, mcpInfo);
        if (dlg.exec() == QDialog::Accepted)
        {
            refreshModelBadge();
            refreshProfileAndSessionBars();
            const LlmProviderProfile prof = LlmConfigStore::activeProfile();
            const LlmProviderConfig& cfg = prof.config;
            const QString msg = cfg.isConfigured()
                ? QStringLiteral("已应用配置档 **%1**：**%2** · %3 · 动态工具裁剪:%4 · 云端脱敏:%5。")
                      .arg(prof.displayName, cfg.providerName, cfg.model,
                           cfg.dynamicToolPruning ? QStringLiteral("开") : QStringLiteral("关"),
                           cfg.anonymizeExternal ? QStringLiteral("开") : QStringLiteral("关"))
                : QStringLiteral("已应用 **%1**，仅使用本地工具。").arg(prof.displayName);
            m_chatPanel->addMessage(msg, false);
            recordAssistantTurnAndSave(msg);
        }
    }

    void MxXiaoMaiWorkbench::resetLifeTokenAndAbortStream()
    {
        if (m_lifeToken)
        {
            m_lifeToken->cancel.store(true);
            m_lifeToken->alive.store(false);
            std::lock_guard<std::mutex> lk(m_lifeToken->hitlMutex);
            if (m_lifeToken->cancelPendingHitl)
            {
                auto fn = std::move(m_lifeToken->cancelPendingHitl);
                fn(HitlDecision::Cancelled);
            }
        }
        m_lifeToken = std::make_shared<AsyncLifeToken>();
        m_llmBusy.store(false);
        if (m_toolEngine)
            m_toolEngine->setTurnSnapshotLocked(false);
        MxUi::MxAsyncTaskRunner::reportStatusProgress(false, 0, false, QString());
        MxXiaoMaiHitlCards::clearProposalHighlight(m_mainWin);
    }

    void MxXiaoMaiWorkbench::loadOrInitPersistentSession()
    {
        QString lastId;
        const auto entries = MxXiaoMaiSessionStore::loadIndex(&lastId);
        bool loadedOk = false;
        if (!lastId.isEmpty())
            m_activeSession = MxXiaoMaiSessionStore::loadSession(lastId, &loadedOk);
        if (!loadedOk || m_activeSession.sessionId.isEmpty())
            m_activeSession = MxXiaoMaiSessionStore::createNewSession(LlmConfigStore::activeProfile().profileId);

        m_llmConversation = m_activeSession.llmConversation;
        if (m_chatPanel)
            m_chatPanel->renderRestoredSession(m_activeSession);
    }

    void MxXiaoMaiWorkbench::refreshProfileAndSessionBars()
    {
        if (!m_chatPanel)
            return;
        const LlmProfileRegistry reg = LlmConfigStore::loadRegistry();
        m_chatPanel->setProfileChoices(reg.profiles, reg.activeProfileId);

        QString lastActive;
        QVector<SessionIndexEntry> entries = MxXiaoMaiSessionStore::loadIndex(&lastActive);
        if (entries.isEmpty() && !m_activeSession.sessionId.isEmpty())
        {
            MxXiaoMaiSessionStore::saveSession(m_activeSession, true);
            entries = MxXiaoMaiSessionStore::loadIndex(&lastActive);
        }
        m_chatPanel->setSessionIndexEntries(entries, m_activeSession.sessionId, m_activeSession.title);
    }

    void MxXiaoMaiWorkbench::recordUserTurnAndSave(const QString& userText)
    {
        if (m_activeSession.sessionId.isEmpty())
            m_activeSession = MxXiaoMaiSessionStore::createNewSession(activeProfileId());

        if (!m_activeSession.titleLockedByUser &&
            (m_activeSession.items.isEmpty() || m_activeSession.title == QLatin1String("新对话")))
        {
            m_activeSession.title = MxXiaoMaiSessionStore::makeAutoTitleFromPrompt(userText);
        }

        ChatHistoryItem item;
        item.kind             = ChatItemKind::UserPrompt;
        item.text             = userText;
        item.timestampEpochMs = QDateTime::currentMSecsSinceEpoch();
        m_activeSession.items.push_back(std::move(item));
        m_activeSession.lastProfileId     = activeProfileId();
        m_activeSession.activeDomainIndex = m_chatPanel ? m_chatPanel->activeDomainIndex() : 0;
        m_activeSession.llmConversation   = m_llmConversation;
        MxXiaoMaiSessionStore::saveSession(m_activeSession, true);
        refreshProfileAndSessionBars();
    }

    void MxXiaoMaiWorkbench::recordAssistantTurnAndSave(const QString& markdownText,
                                                        const QString& reasoningTrace,
                                                        const QStringList& stepTraces)
    {
        if (m_activeSession.sessionId.isEmpty())
            m_activeSession = MxXiaoMaiSessionStore::createNewSession(activeProfileId());

        ChatHistoryItem item;
        item.kind             = ChatItemKind::AssistantReply;
        item.text             = markdownText;
        item.reasoningTrace   = reasoningTrace;
        item.stepTraces       = stepTraces;
        item.timestampEpochMs = QDateTime::currentMSecsSinceEpoch();
        m_activeSession.items.push_back(std::move(item));
        m_activeSession.lastProfileId     = activeProfileId();
        m_activeSession.activeDomainIndex = m_chatPanel ? m_chatPanel->activeDomainIndex() : 0;
        m_activeSession.llmConversation   = m_llmConversation;
        MxXiaoMaiSessionStore::saveSession(m_activeSession, true);
        refreshProfileAndSessionBars();
    }

    void MxXiaoMaiWorkbench::recordCardTurnAndSave(ChatItemKind kind,
                                                   const QString& cardTitle,
                                                   const QString& summaryText,
                                                   const QString& detailCode,
                                                   bool blockedOrError)
    {
        if (m_activeSession.sessionId.isEmpty())
            m_activeSession = MxXiaoMaiSessionStore::createNewSession(activeProfileId());

        ChatHistoryItem item;
        item.kind               = kind;
        item.cardTitle          = cardTitle;
        item.text               = summaryText;
        item.cardDetail         = detailCode;
        item.cardBlockedOrError = blockedOrError;
        item.timestampEpochMs   = QDateTime::currentMSecsSinceEpoch();
        m_activeSession.items.push_back(std::move(item));
        m_activeSession.llmConversation = m_llmConversation;
        MxXiaoMaiSessionStore::saveSession(m_activeSession, true);
        refreshProfileAndSessionBars();
    }

    QString MxXiaoMaiWorkbench::activeProfileId() const
    {
        return LlmConfigStore::activeProfile().profileId;
    }

    bool MxXiaoMaiWorkbench::switchActiveProfile(const QString& profileId, bool announceInChat)
    {
        ensureUiCreated();
        QString err;
        if (!LlmConfigStore::setActiveProfileId(profileId, &err))
            return false;

        m_activeSession.lastProfileId = profileId;
        MxXiaoMaiSessionStore::saveSession(m_activeSession, true);
        refreshModelBadge();
        refreshProfileAndSessionBars();

        if (announceInChat && m_chatPanel)
        {
            const LlmProviderProfile prof = LlmConfigStore::activeProfile();
            const QString tip = prof.config.isConfigured()
                ? QStringLiteral("已切换至模型配置档 **%1** · %2 · %3。")
                      .arg(prof.displayName, prof.config.providerName, prof.config.model)
                : QStringLiteral("已切换至 **%1**，仅使用本地工具。")
                      .arg(prof.displayName);
            m_chatPanel->addMessage(tip, false);
        }
        return true;
    }

    QString MxXiaoMaiWorkbench::createNewChatSession(const QString& customTitle)
    {
        ensureUiCreated();
        resetLifeTokenAndAbortStream();
        if (!m_activeSession.sessionId.isEmpty())
        {
            m_activeSession.llmConversation = m_llmConversation;
            MxXiaoMaiSessionStore::saveSession(m_activeSession, false);
        }

        m_activeSession = MxXiaoMaiSessionStore::createNewSession(activeProfileId(), customTitle);
        m_llmConversation = QJsonArray();
        m_workflowState.reset();
        if (m_chatPanel)
        {
            m_chatPanel->setSopStages(m_workflowState.stages(), true);
            m_chatPanel->renderRestoredSession(m_activeSession);
        }
        refreshProfileAndSessionBars();
        return m_activeSession.sessionId;
    }

    bool MxXiaoMaiWorkbench::switchChatSession(const QString& sessionId)
    {
        ensureUiCreated();
        if (sessionId.trimmed().isEmpty())
            return false;
        if (sessionId == m_activeSession.sessionId)
            return true;

        bool ok = false;
        XiaoMaiChatSession target = MxXiaoMaiSessionStore::loadSession(sessionId, &ok);
        if (!ok)
            return false;

        resetLifeTokenAndAbortStream();
        if (!m_activeSession.sessionId.isEmpty())
        {
            m_activeSession.llmConversation = m_llmConversation;
            MxXiaoMaiSessionStore::saveSession(m_activeSession, false);
        }

        m_activeSession   = std::move(target);
        m_llmConversation = m_activeSession.llmConversation;
        m_workflowState.reset();
        MxXiaoMaiSessionStore::saveSession(m_activeSession, true);

        if (m_chatPanel)
        {
            m_chatPanel->setSopStages(m_workflowState.stages(), true);
            m_chatPanel->renderRestoredSession(m_activeSession);
        }
        refreshProfileAndSessionBars();
        return true;
    }

    bool MxXiaoMaiWorkbench::renameChatSession(const QString& sessionId, const QString& newTitle)
    {
        ensureUiCreated();
        if (!MxXiaoMaiSessionStore::renameSession(sessionId, newTitle))
            return false;
        if (m_activeSession.sessionId == sessionId)
        {
            m_activeSession.title             = newTitle.trimmed();
            m_activeSession.titleLockedByUser = true;
        }
        refreshProfileAndSessionBars();
        return true;
    }

    bool MxXiaoMaiWorkbench::setChatSessionPinned(const QString& sessionId, bool pinned)
    {
        ensureUiCreated();
        if (!MxXiaoMaiSessionStore::setSessionPinned(sessionId, pinned))
            return false;
        if (m_activeSession.sessionId == sessionId)
            m_activeSession.pinned = pinned;
        refreshProfileAndSessionBars();
        return true;
    }

    bool MxXiaoMaiWorkbench::deleteChatSession(const QString& sessionId)
    {
        ensureUiCreated();
        QString nextId;
        if (!MxXiaoMaiSessionStore::deleteSession(sessionId, &nextId))
            return false;

        if (sessionId == m_activeSession.sessionId)
        {
            resetLifeTokenAndAbortStream();
            m_activeSession = XiaoMaiChatSession{};
            if (!nextId.isEmpty())
            {
                bool ok = false;
                m_activeSession = MxXiaoMaiSessionStore::loadSession(nextId, &ok);
            }
            if (m_activeSession.sessionId.isEmpty())
                m_activeSession = MxXiaoMaiSessionStore::createNewSession(activeProfileId());

            m_llmConversation = m_activeSession.llmConversation;
            m_workflowState.reset();
            if (m_chatPanel)
            {
                m_chatPanel->setSopStages(m_workflowState.stages(), true);
                m_chatPanel->renderRestoredSession(m_activeSession);
            }
        }
        refreshProfileAndSessionBars();
        return true;
    }

    void MxXiaoMaiWorkbench::renameSessionInteractive(const QString& sessionId)
    {
        bool okLoad = false;
        const XiaoMaiChatSession s = (sessionId == m_activeSession.sessionId)
            ? m_activeSession
            : MxXiaoMaiSessionStore::loadSession(sessionId, &okLoad);
        bool ok = false;
        const QString text = QInputDialog::getText(
            m_mainWin,
            QStringLiteral("重命名对话会话"),
            QStringLiteral("请输入新的会话标题:"),
            QLineEdit::Normal,
            s.title,
            &ok);
        if (ok && !text.trimmed().isEmpty())
            renameChatSession(sessionId, text.trimmed());
    }

    void MxXiaoMaiWorkbench::exportActiveSessionInteractive(bool asMarkdown)
    {
        const QString safeStem = m_activeSession.title.isEmpty()
            ? QStringLiteral("xiaomai_chat")
            : QString(m_activeSession.title).replace(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|]")), QStringLiteral("_"));
        const QString path = QFileDialog::getSaveFileName(
            m_mainWin,
            asMarkdown ? QStringLiteral("导出小迈对话记录 · Markdown") : QStringLiteral("导出小迈对话记录 · JSON"),
            safeStem + (asMarkdown ? QStringLiteral(".md") : QStringLiteral(".json")),
            asMarkdown ? QStringLiteral("Markdown 文档 (*.md)") : QStringLiteral("JSON 会话档案 (*.json)"));
        if (path.isEmpty())
            return;
        QString err;
        const bool ok = asMarkdown
            ? MxXiaoMaiSessionStore::exportSessionToMarkdown(m_activeSession, path, &err)
            : MxXiaoMaiSessionStore::exportSessionToJson(m_activeSession, path, &err);
        if (ok && m_chatPanel)
            m_chatPanel->addMessage(QStringLiteral("已导出当前会话记录：%1").arg(path), false);
    }

    void MxXiaoMaiWorkbench::reloadFromStorageForTesting()
    {
        ensureUiCreated();
        resetLifeTokenAndAbortStream();
        refreshModelBadge();
        loadOrInitPersistentSession();
        refreshProfileAndSessionBars();
    }

    void MxXiaoMaiWorkbench::syncTheme()
    {
        if (m_chatPanel)
            m_chatPanel->syncThemeFromPalette();
        if (m_mascot)
            m_mascot->syncThemeFromPalette();
    }

    void MxXiaoMaiWorkbench::refreshModelBadge()
    {
        if (!m_chatPanel)
            return;
        const LlmProviderProfile prof = LlmConfigStore::activeProfile();
        const LlmProviderConfig& cfg = prof.config;
        if (cfg.isConfigured())
        {
            QString shortName = prof.displayName.trimmed().isEmpty() ? cfg.model.trimmed() : prof.displayName.trimmed();
            if (shortName.size() > 14)
                shortName = shortName.left(13) + QStringLiteral("…");
            m_chatPanel->setModelBadgeText(
                QStringLiteral("%1 · %2工具").arg(shortName).arg(m_toolEngine->toolCount()),
                true);
        }
        else
        {
            m_chatPanel->setModelBadgeText(
                QStringLiteral("本地内核引擎 · %1项工具").arg(m_toolEngine->toolCount()),
                false);
        }
    }

    QString MxXiaoMaiWorkbench::triggerQuickAction(const QString& actionKey)
    {
        ensureUiCreated();
        const QString key = actionKey.trimmed().toLower();
        if (key == QLatin1String("llm-config"))
        {
            openConfigDialog();
            return QString();
        }

        if (key == QLatin1String("diagnose") || key == QLatin1String("gate-audit"))
        {
            const QString userDisplay = quickActionDisplayPrompt(key);
            m_chatPanel->addMessage(userDisplay, true);
            recordUserTurnAndSave(userDisplay);
            const AuditReport rep = runGateAuditAndShowCard(-1);
            if (m_mascot && m_mascot->isVisible())
                m_mascot->playAction(XiaoMaiAction::ScanInspect, XiaoMaiExpression::Thinking, 2200);
            return rep.passed
                ? QStringLiteral("求解前检查通过 · 错误 0，警告 %1。").arg(rep.warningCount)
                : QStringLiteral("求解前检查发现 %1 项错误与 %2 项警告，已在对话区生成一键修复卡片。").arg(rep.errorCount).arg(rep.warningCount);
        }

        const QString userDisplay = quickActionDisplayPrompt(key);
        m_chatPanel->addMessage(userDisplay, true);
        recordUserTurnAndSave(userDisplay);

        const bool potentiallyMutating = (key != QLatin1String("diagnose") &&
                                          key != QLatin1String("interpret") &&
                                          key != QLatin1String("focus-peak") &&
                                          key != QLatin1String("report") &&
                                          key != QLatin1String("export-report") &&
                                          key != QLatin1String("mp-schematic"));
        if (potentiallyMutating)
        {
            m_toolEngine->captureWorkspaceSnapshot(userDisplay);
            m_toolEngine->setTurnSnapshotLocked(true);
        }

        bool mutated = false;
        QStringList traces;
        const QString reply = m_toolEngine->tryRunLocalPlaybookOrIntent(key, true, false, &mutated, &traces);
        m_toolEngine->setTurnSnapshotLocked(false);
        syncScriptDrawerUi();
        const QString finalReply = reply.isEmpty()
            ? QStringLiteral("未识别的快捷指令 %1。").arg(key)
            : reply;

        m_chatPanel->addMessage(finalReply, false, mutated, userDisplay, traces);
        recordAssistantTurnAndSave(finalReply, QString(), traces);
        if (m_mainWin)
            m_mainWin->appendLog(QStringLiteral("小迈智能体 · 已执行快捷任务：%1").arg(userDisplay));

        if (m_mascot && m_mascot->isVisible())
        {
            if (key == QLatin1String("diagnose"))
                m_mascot->playAction(XiaoMaiAction::ScanInspect, XiaoMaiExpression::Thinking, 2400);
            else if (key == QLatin1String("solve") || key == QLatin1String("geo-wizard") ||
                     key == QLatin1String("sketch-extrude") || key == QLatin1String("rigid-to-flex"))
                m_mascot->playAction(XiaoMaiAction::CelebrateJump, XiaoMaiExpression::StarEyes, 2400);
            else
                m_mascot->playAction(XiaoMaiAction::HeadNod, XiaoMaiExpression::Happy, 1800);
        }
        return finalReply;
    }

    QString MxXiaoMaiWorkbench::submitUserPrompt(const QString& prompt, bool attachViewport)
    {
        ensureUiCreated();
        const QString clean = prompt.trimmed();
        if (clean.isEmpty())
            return QString();

        if (m_llmBusy.load())
        {
            m_chatPanel->addMessage(QStringLiteral("上一轮请求仍在执行，可点击 **停止** 后重新发送。"), false);
            return QString();
        }

        const QString userBubble = attachViewport
            ? QStringLiteral("%1 · 已附带三维视口快照").arg(clean)
            : clean;
        m_chatPanel->addMessage(userBubble, true);
        recordUserTurnAndSave(userBubble);

        // 先检查是否命中显式斜杠指令或快捷剧本名
        if (clean.startsWith(QLatin1Char('/')))
        {
            const QString slashKey = clean.mid(1).trimmed().toLower();
            m_toolEngine->captureWorkspaceSnapshot(clean);
            m_toolEngine->setTurnSnapshotLocked(true);
            bool mutated = false;
            QStringList traces;
            const QString localOut = m_toolEngine->tryRunLocalPlaybookOrIntent(slashKey, true, true, &mutated, &traces);
            m_toolEngine->setTurnSnapshotLocked(false);
            m_chatPanel->addMessage(localOut, false, mutated, clean, traces);
            recordAssistantTurnAndSave(localOut, QString(), traces);
            return localOut;
        }

        const LlmProviderConfig cfg = LlmConfigStore::load();
        if (!cfg.isConfigured())
        {
            m_toolEngine->captureWorkspaceSnapshot(clean);
            m_toolEngine->setTurnSnapshotLocked(true);
            bool mutated = false;
            QStringList traces;
            const QString localReply = m_toolEngine->tryRunLocalPlaybookOrIntent(clean, false, true, &mutated, &traces);
            m_toolEngine->setTurnSnapshotLocked(false);
            m_chatPanel->addMessage(localReply, false, mutated, clean, traces);
            recordAssistantTurnAndSave(localReply, QString(), traces);
            if (m_mainWin)
                m_mainWin->appendLog(QStringLiteral("小迈离线引擎 · 已响应指令：%1").arg(clean));
            if (m_mascot && m_mascot->isVisible())
                m_mascot->playAction(mutated ? XiaoMaiAction::CelebrateJump : XiaoMaiAction::HeadNod,
                                     mutated ? XiaoMaiExpression::StarEyes : XiaoMaiExpression::Happy,
                                     2000);
            return localReply;
        }

        QImage vpSnap;
        if (attachViewport && m_mainWin && m_mainWin->primaryViewport())
            vpSnap = m_mainWin->primaryViewport()->grabFramebufferImage();

        startOnlineMultiRoundStream(cfg, clean, vpSnap);
        return QString();
    }

    void MxXiaoMaiWorkbench::cancelActiveStream()
    {
        if (m_lifeToken)
        {
            m_lifeToken->cancel.store(true);
            std::lock_guard<std::mutex> lk(m_lifeToken->hitlMutex);
            if (m_lifeToken->cancelPendingHitl)
            {
                auto fn = std::move(m_lifeToken->cancelPendingHitl);
                fn(HitlDecision::Cancelled);
            }
        }
    }

    void MxXiaoMaiWorkbench::startLocalMcpBridge()
    {
        if (!m_mcpBridge || m_mcpBridge->isRunning())
            return;

        uint16_t preferredPort = 0;
        const QStringList args = QCoreApplication::arguments();
        for (int i = 1; i + 1 < args.size(); ++i)
        {
            if (args[i] == QLatin1String("--mcp-port"))
            {
                preferredPort = static_cast<uint16_t>(std::clamp(args[i + 1].toInt(), 0, 65535));
                break;
            }
        }

        QString err;
        const bool ok = m_mcpBridge->start(
            preferredPort,
            [this]() -> QJsonArray {
                QJsonArray out;
                auto work = [this, &out] {
                    if (m_toolEngine) out = m_toolEngine->mcpToolDefinitions();
                };
                if (QThread::currentThread() == this->thread())
                    work();
                else
                    QMetaObject::invokeMethod(this, work, Qt::BlockingQueuedConnection);
                return out;
            },
            [this](const QString& toolName, const QJsonObject& toolArgs, bool autoApproveHeader) -> QJsonObject {
                QJsonObject out;
                auto work = [this, &toolName, &toolArgs, autoApproveHeader, &out] {
                    if (!m_toolEngine)
                    {
                        out = QJsonObject{{QStringLiteral("ok"), false}, {QStringLiteral("error"), QStringLiteral("ToolEngine unavailable")}};
                        return;
                    }
                    const ToolRiskLevel risk = MxXiaoMaiWorkflowState::classifyToolRisk(toolName, toolArgs);
                    const LlmProviderConfig cfg = LlmConfigStore::load();
                    const bool mayAutoRunL2 = m_mcpAutoApproveOverride || (autoApproveHeader && cfg.allowMcpAutoApprove);
                    if (risk == ToolRiskLevel::L2_HighRiskConfirm && !mayAutoRunL2)
                    {
                        const HitlProposal prop = MxXiaoMaiHitlCards::buildProposalFromToolCall(
                            QStringLiteral("mcp_%1").arg(toolName), toolName, toolArgs);
                        MxXiaoMaiHitlCards::previewProposalHighlight(m_mainWin, prop);
                        out = QJsonObject{
                            {QStringLiteral("ok"), false},
                            {QStringLiteral("requiresUserConfirmation"), true},
                            {QStringLiteral("riskLevel"), MxXiaoMaiWorkflowState::riskLevelLabel(risk)},
                            {QStringLiteral("error"), QStringLiteral("模型变更工具需在桌面确认，或启用本机 MCP 自动授权并携带 X-MxSim-AutoApprove: 1")}
                        };
                        return;
                    }
                    bool mutated = false;
                    QString trace;
                    out = m_toolEngine->executeTool(toolName, toolArgs, &mutated, &trace);
                    if (mutated)
                        syncScriptDrawerUi();
                };
                if (QThread::currentThread() == this->thread())
                    work();
                else
                    QMetaObject::invokeMethod(this, work, Qt::BlockingQueuedConnection);
                return out;
            },
            &err);

        if (m_mainWin)
        {
            if (ok)
                m_mainWin->appendLog(QStringLiteral("小迈 MCP 桥接 · 已静默启动本地 MCP 服务：%1 · 发现文件：%2")
                                         .arg(m_mcpBridge->endpointUrl(), m_mcpBridge->discoveryFilePath()));
            else
                m_mainWin->appendLog(QStringLiteral("小迈 MCP 桥接 · 启动未就绪：%1").arg(err));
        }
    }

    void MxXiaoMaiWorkbench::syncScriptDrawerUi()
    {
        if (m_chatPanel && m_toolEngine)
        {
            m_chatPanel->refreshScriptDrawer(
                m_toolEngine->undoAudit().scriptEntries(),
                m_toolEngine->undoAudit().undoDepth());
        }
    }

    AuditReport MxXiaoMaiWorkbench::runGateAuditAndShowCard(int scenarioId)
    {
        ensureUiCreated();
        m_workflowState.setActiveStage(MbdSopStage::Stage3_Audit, true);
        const AuditReport rep = MxXiaoMaiVerifier::runGateAudit(m_mainWin, scenarioId);
        m_workflowState.markStageStatus(MbdSopStage::Stage3_Audit,
            (rep.passed && rep.icConverged) ? StageStepStatus::Done : StageStepStatus::Blocked);
        m_chatPanel->setSopStages(m_workflowState.stages(), true);

        QWidget* card = MxXiaoMaiHitlCards::createAuditCardWidget(
            rep,
            m_chatPanel,
            [this](const QJsonArray& ents) {
                HitlProposal hl;
                hl.proposalId = QStringLiteral("audit_focus");
                for (const auto& ev : ents)
                {
                    const auto eo = ev.toObject();
                    const QString col = eo.value(QStringLiteral("collection")).toString();
                    const int id = eo.value(QStringLiteral("id")).toInt(-1);
                    if (col == QLatin1String("bodies") && id >= 0)
                        hl.warningBodyIds.push_back(id);
                    else if (col == QLatin1String("joints") && m_toolEngine)
                        m_toolEngine->focusEntityByLink(QStringLiteral("joint"), id);
                    else if (col == QLatin1String("drives") && m_toolEngine)
                        m_toolEngine->focusEntityByLink(QStringLiteral("drive"), id);
                }
                if (!hl.warningBodyIds.isEmpty())
                    MxXiaoMaiHitlCards::previewProposalHighlight(m_mainWin, hl);
            },
            [this, scenarioId](const QJsonObject& fixPayload) {
                bool mutated = false;
                QString trace;
                const QJsonObject r = m_toolEngine->executeTool(QStringLiteral("motion_apply_audit_fix"), fixPayload, &mutated, &trace);
                syncScriptDrawerUi();
                if (r.value(QStringLiteral("ok")).toBool())
                {
                    const QString summary = r.value(QStringLiteral("data")).toObject().value(QStringLiteral("summary")).toString();
                    m_chatPanel->addMessage(QStringLiteral("已执行自动修复：**%1**，正在重新运行求解前检查...").arg(summary), false);
                    runGateAuditAndShowCard(scenarioId);
                }
            });
        m_chatPanel->addEmbeddedCard(card);
        recordCardTurnAndSave(
            ChatItemKind::AuditSummaryCard,
            rep.passed ? QStringLiteral("求解前模型检查通过") : QStringLiteral("求解前模型检查未通过"),
            QStringLiteral("有效自由度 %1 · 错误 %2 · 警告 %3")
                .arg(rep.dofSummary.value(QStringLiteral("effectiveDofs")).toInt(0))
                .arg(rep.errorCount)
                .arg(rep.warningCount),
            QString(),
            !rep.passed);
        return rep;
    }

    SolverDiagnosticReport MxXiaoMaiWorkbench::showDiagnosticCardForError(const QString& solverError, int scenarioId)
    {
        ensureUiCreated();
        m_workflowState.setActiveStage(MbdSopStage::Stage4_Solve, false);
        m_workflowState.markStageStatus(MbdSopStage::Stage4_Solve, StageStepStatus::Blocked);
        m_chatPanel->setSopStages(m_workflowState.stages(), true);

        const SolverDiagnosticReport diag = MxXiaoMaiVerifier::diagnoseSolverFailure(m_mainWin, solverError, scenarioId);
        QWidget* card = MxXiaoMaiHitlCards::createDiagnosticCardWidget(
            diag,
            m_chatPanel,
            [this, scenarioId](const QJsonObject& fixPayload) {
                bool mutated = false;
                QString trace;
                const QJsonObject r = m_toolEngine->executeTool(QStringLiteral("motion_apply_audit_fix"), fixPayload, &mutated, &trace);
                syncScriptDrawerUi();
                if (r.value(QStringLiteral("ok")).toBool())
                {
                    m_chatPanel->addMessage(QStringLiteral("已应用修复方案，正在重新求解。"), false);
                    const QJsonObject solveRes = m_toolEngine->executeTool(
                        QStringLiteral("motion_solve"),
                        QJsonObject{{QStringLiteral("scenarioId"), scenarioId}});
                    if (solveRes.value(QStringLiteral("ok")).toBool())
                    {
                        m_workflowState.markStageStatus(MbdSopStage::Stage4_Solve, StageStepStatus::Done);
                        m_chatPanel->setSopStages(m_workflowState.stages(), true);
                        m_chatPanel->addMessage(QStringLiteral("复算收敛成功，可点击 **建模流程** 中的 **5 校核** 查看结果极值与曲线。"), false);
                    }
                    else
                    {
                        showDiagnosticCardForError(solveRes.value(QStringLiteral("error")).toString(), scenarioId);
                    }
                }
            });
        m_chatPanel->addEmbeddedCard(card);
        recordCardTurnAndSave(
            ChatItemKind::DiagSummaryCard,
            QStringLiteral("求解器故障诊断：%1").arg(diag.rootCauseId.isEmpty() ? QStringLiteral("收敛异常") : diag.rootCauseId),
            diag.summary,
            solverError,
            true);
        return diag;
    }

    void MxXiaoMaiWorkbench::showProposalCardInteractive(const HitlProposal& proposal,
                                                         std::function<void(HitlDecision)> onDecision)
    {
        ensureUiCreated();
        MxXiaoMaiHitlCards::previewProposalHighlight(m_mainWin, proposal);
        QWidget* card = MxXiaoMaiHitlCards::createProposalCardWidget(
            proposal,
            m_chatPanel,
            [this, proposal] {
                MxXiaoMaiHitlCards::previewProposalHighlight(m_mainWin, proposal);
            },
            [this, onDecision](HitlDecision d) {
                MxXiaoMaiHitlCards::clearProposalHighlight(m_mainWin);
                if (onDecision) onDecision(d);
            });
        m_chatPanel->addEmbeddedCard(card);
        recordCardTurnAndSave(
            ChatItemKind::HitlSummaryCard,
            proposal.title,
            proposal.rationale,
            proposal.toolName,
            false);
    }

    void MxXiaoMaiWorkbench::handleSopStageClicked(int stageIdx)
    {
        if (stageIdx < 0 || stageIdx > 5)
            return;
        const auto stage = static_cast<MbdSopStage>(stageIdx);
        m_workflowState.setActiveStage(stage, false);
        if (m_toolEngine)
            m_toolEngine->setActiveAuditStage(m_workflowState.activeStageId());
        if (m_chatPanel)
            m_chatPanel->setSopStages(m_workflowState.stages(), true);

        if (stage == MbdSopStage::Stage1_Intake)
        {
            const QJsonObject r = m_toolEngine->executeTool(QStringLiteral("geo_get_workspace_summary"), QJsonObject());
            m_workflowState.markStageStatus(MbdSopStage::Stage1_Intake, StageStepStatus::Done);
            m_chatPanel->setSopStages(m_workflowState.stages(), true);
            m_chatPanel->addMessage(
                QStringLiteral("### 阶段 1 · 模型语义感知\n当前工作区概览：%1\n可点击 2.机构工况 扫描同轴孔配合面并自动生成运动副方案。")
                    .arg(compactJsonText(r.value(QStringLiteral("data")).toObject())),
                false);
        }
        else if (stage == MbdSopStage::Stage2_MechanismSetup)
        {
            triggerQuickAction(QStringLiteral("cad-to-motion"));
            m_workflowState.markStageStatus(MbdSopStage::Stage2_MechanismSetup, StageStepStatus::Done);
            m_chatPanel->setSopStages(m_workflowState.stages(), true);
        }
        else if (stage == MbdSopStage::Stage3_Audit)
        {
            runGateAuditAndShowCard(-1);
        }
        else if (stage == MbdSopStage::Stage4_Solve)
        {
            auto* wb = m_mainWin->motionWorkbench();
            int sid = wb ? wb->activeScenarioId() : -1;
            if (wb && sid < 0) {
                const auto scenarios = wb->motionDocument().collection("scenarios");
                if (scenarios.size() > 1) {
                    m_chatPanel->addMessage(QStringLiteral("存在多个方案，请先激活要计算的方案。"), false);
                    return;
                }
                if (scenarios.size() == 1) sid = scenarios.first().toObject().value("id").toInt(-1);
            }
            const AuditReport pre = MxXiaoMaiVerifier::runGateAudit(m_mainWin, sid);
            if (!pre.passed)
            {
                runGateAuditAndShowCard(sid);
                return;
            }
            const QJsonObject solveRes = m_toolEngine->executeTool(QStringLiteral("motion_solve"), QJsonObject{{QStringLiteral("scenarioId"), sid}});
            if (solveRes.value(QStringLiteral("ok")).toBool())
            {
                m_workflowState.markStageStatus(MbdSopStage::Stage4_Solve, StageStepStatus::Done);
                m_chatPanel->setSopStages(m_workflowState.stages(), true);
                const auto result = solveRes.value("data").toObject();
                m_chatPanel->addMessage(QStringLiteral("方案 #%1 求解完成，共 %2 帧、%3 条响应通道。")
                    .arg(result.value("scenarioId").toInt()).arg(result.value("frames").toInt())
                    .arg(result.value("channels").toInt()), false);
            }
            else
            {
                showDiagnosticCardForError(solveRes.value(QStringLiteral("error")).toString(), sid);
            }
        }
        else if (stage == MbdSopStage::Stage5_Verify)
        {
            triggerQuickAction(QStringLiteral("interpret"));
            m_workflowState.markStageStatus(MbdSopStage::Stage5_Verify, StageStepStatus::Done);
            m_chatPanel->setSopStages(m_workflowState.stages(), true);
        }
        else if (stage == MbdSopStage::Stage6_Report)
        {
            triggerQuickAction(QStringLiteral("report"));
            m_workflowState.markStageStatus(MbdSopStage::Stage6_Report, StageStepStatus::Done);
            m_chatPanel->setSopStages(m_workflowState.stages(), true);
        }
    }

    void MxXiaoMaiWorkbench::exportReproducibleScriptDialog()
    {
        if (!m_toolEngine)
            return;
        const QString py = m_toolEngine->undoAudit().buildReproduciblePythonScript();
        const QString path = QFileDialog::getSaveFileName(
            m_mainWin,
            QStringLiteral("导出小迈可复现 Python MCP 宏脚本"),
            QStringLiteral("xiaomai_reproducible_macro.py"),
            QStringLiteral("Python 脚本 (*.py)"));
        if (path.isEmpty())
            return;
        QFile f(path);
        if (f.open(QIODevice::WriteOnly | QIODevice::Truncate | QIODevice::Text))
        {
            f.write(py.toUtf8());
            f.close();
            if (m_chatPanel)
                m_chatPanel->addMessage(QStringLiteral("已导出可复现 Python MCP 宏脚本：%1").arg(path), false);
        }
    }

    void MxXiaoMaiWorkbench::startOnlineMultiRoundStream(const LlmProviderConfig& cfg,
                                                         const QString& rawPrompt,
                                                         const QImage& optionalViewportImage)
    {
        m_toolEngine->captureWorkspaceSnapshot(rawPrompt);
        m_toolEngine->setTurnSnapshotLocked(true);

        QJsonObject userMsg;
        if (!optionalViewportImage.isNull())
        {
            QString visErr;
            userMsg = LlmClient::makeVisionUserMessageFromImage(rawPrompt, optionalViewportImage, &visErr);
        }
        if (userMsg.isEmpty())
        {
            userMsg = QJsonObject{
                {QStringLiteral("role"),    QStringLiteral("user")},
                {QStringLiteral("content"), rawPrompt}
            };
        }

        m_llmConversation.push_back(userMsg);
        while (m_llmConversation.size() > 24)
            m_llmConversation.removeFirst();

        // 准备可选云端脱敏映射器（仅当开启脱敏且非本机/内网地址时生效）
        const bool useAnonymize = cfg.anonymizeExternal && !cfg.isLocalEndpoint();
        AnonymizationMapper anonMapper;
        if (useAnonymize)
            anonMapper.buildFromWorkspace(m_mainWin);

        // 在主线程提取当前工作区实时摘要，注入系统上下文，减少多余探查轮次
        QJsonObject liveSummary = m_toolEngine->executeTool(
            QStringLiteral("geo_get_workspace_summary"), QJsonObject()).value(QStringLiteral("data")).toObject();
        if (useAnonymize)
            liveSummary = anonMapper.anonymizeJson(liveSummary).toObject();

        const QString fullSysPrompt = LlmConfigStore::ensureFullStackSystemPrompt(cfg.systemPrompt) +
            QStringLiteral("\n\n当前工作区实时快照 JSON：\n") + compactJsonText(liveSummary);

        QJsonArray reqMessages;
        reqMessages.push_back(QJsonObject{
            {QStringLiteral("role"),    QStringLiteral("system")},
            {QStringLiteral("content"), fullSysPrompt}
        });
        for (const auto& mv : m_llmConversation)
            reqMessages.push_back(useAnonymize ? anonMapper.anonymizeJson(mv) : mv);

        const int activeDomain = m_chatPanel ? m_chatPanel->activeDomainIndex() : 0;
        QStringList selectedToolNames;
        QJsonArray toolSchemas = m_workflowState.selectToolSchemasForTurn(
            m_toolEngine->catalog(), rawPrompt, activeDomain, cfg.dynamicToolPruning, &selectedToolNames);

        m_llmBusy.store(true);
        m_lifeToken->cancel.store(false);
        m_chatPanel->beginStreamingTurn(
            QStringLiteral("正在连接 %1 · %2 · %3/%4 项动态工具%5 规划工程步骤...")
                .arg(cfg.providerName, cfg.model)
                .arg(toolSchemas.size())
                .arg(m_toolEngine->toolCount())
                .arg(useAnonymize ? QStringLiteral(" · 已脱敏") : QString()));
        if (m_mascot && m_mascot->isVisible())
            m_mascot->setMood(XiaoMaiMood::Thinking);

        std::shared_ptr<AsyncLifeToken> token = m_lifeToken;
        QPointer<MxXiaoMaiWorkbench> weakSelf(this);
        const bool initialAutoApproveAll = m_autoApproveHitlOverride;

        std::thread([weakSelf, token, cfg, reqMessages, toolSchemas, rawPrompt, activeDomain, useAnonymize, anonMapper, initialAutoApproveAll]() mutable {
            struct LiveUiSyncState
            {
                std::mutex mtx;
                QString status;
                QString content;
                QStringList steps;
                bool reportStatusBar = false;
                QString statusBarText;
                std::atomic<bool> inFlight{false};
            };
            auto uiSync = std::make_shared<LiveUiSyncState>();

            auto postCoalescedUi = [weakSelf, token, uiSync](const QString& status,
                                                             const QString& content,
                                                             const QStringList& steps,
                                                             bool forceImmediate,
                                                             const QString& statusBarStage = QString()) {
                if (!token->alive.load() || !weakSelf)
                    return;
                {
                    std::lock_guard<std::mutex> lk(uiSync->mtx);
                    uiSync->status = status;
                    uiSync->content = content;
                    uiSync->steps = steps;
                    if (!statusBarStage.isEmpty())
                    {
                        uiSync->reportStatusBar = true;
                        uiSync->statusBarText   = statusBarStage;
                    }
                }
                if (!forceImmediate && uiSync->inFlight.exchange(true))
                    return;
                uiSync->inFlight.store(true);
                QObject* targetObj = weakSelf.data();
                if (!targetObj)
                {
                    uiSync->inFlight.store(false);
                    return;
                }
                QMetaObject::invokeMethod(targetObj, [weakSelf, token, uiSync] {
                    uiSync->inFlight.store(false);
                    if (!token->alive.load() || !weakSelf || !weakSelf->m_chatPanel)
                        return;
                    QString st, ct, barTxt;
                    QStringList sp;
                    bool updateBar = false;
                    {
                        std::lock_guard<std::mutex> lk(uiSync->mtx);
                        st = uiSync->status;
                        ct = uiSync->content;
                        sp = uiSync->steps;
                        updateBar = uiSync->reportStatusBar;
                        barTxt    = uiSync->statusBarText;
                        uiSync->reportStatusBar = false;
                    }
                    weakSelf->m_chatPanel->updateStreamingTurn(st, ct, sp);
                    if (updateBar && !barTxt.isEmpty())
                        MxUi::MxAsyncTaskRunner::reportStatusProgress(true, 0, true, barTxt);
                }, Qt::QueuedConnection);
            };

            // 在主线程安全同步执行 lambda（零栈引用跨线程，且支持 cancelPendingHitl 随时唤醒防退出死锁）
            auto runOnGuiThreadCancelSafe = [weakSelf, token](std::function<void(MxXiaoMaiWorkbench*)> fn) -> bool {
                if (!token->alive.load() || token->cancel.load() || !weakSelf)
                    return false;
                auto prom = std::make_shared<std::promise<bool>>();
                auto fut  = prom->get_future();
                auto settled = std::make_shared<std::atomic<bool>>(false);
                auto resolveBool = [prom, settled](bool ok) {
                    if (!settled->exchange(true))
                        prom->set_value(ok);
                };
                {
                    std::lock_guard<std::mutex> lk(token->hitlMutex);
                    if (!token->alive.load() || token->cancel.load())
                        return false;
                    token->cancelPendingHitl = [resolveBool](HitlDecision) { resolveBool(false); };
                }
                QObject* targetObj = weakSelf.data();
                if (!targetObj)
                {
                    std::lock_guard<std::mutex> lk(token->hitlMutex);
                    token->cancelPendingHitl = nullptr;
                    return false;
                }
                QMetaObject::invokeMethod(targetObj, [weakSelf, token, fn = std::move(fn), resolveBool] {
                    if (!token->alive.load() || !weakSelf)
                    {
                        resolveBool(false);
                        return;
                    }
                    try
                    {
                        fn(weakSelf.data());
                        resolveBool(true);
                    }
                    catch (...)
                    {
                        resolveBool(false);
                    }
                }, Qt::QueuedConnection);

                const bool completed = fut.get();
                {
                    std::lock_guard<std::mutex> lk(token->hitlMutex);
                    token->cancelPendingHitl = nullptr;
                }
                return completed;
            };

            QString totalReasoning;
            QString finalReply;
            QStringList executedTraces;
            bool anyWorkspaceMutated = false;
            bool allOk = true;
            bool autoApprovedAllL2ForTurn = initialAutoApproveAll;
            constexpr int kMaxRounds = 16;

            for (int round = 0; round < kMaxRounds; ++round)
            {
                if (!token->alive.load() || token->cancel.load() || !weakSelf)
                    break;

                if (round > 0)
                {
                    const QString roundWaitMsg = QStringLiteral("第 %1 轮推演：正在请求 %2 规划下一步工程操作...")
                        .arg(round + 1).arg(cfg.model);
                    postCoalescedUi(roundWaitMsg, QString(), executedTraces, true,
                                    QStringLiteral("小迈 · ") + roundWaitMsg);
                }
                else
                {
                    postCoalescedUi(
                        QStringLiteral("正在连接 %1 · %2 规划工程步骤...").arg(cfg.providerName, cfg.model),
                        QString(), executedTraces, true,
                        QStringLiteral("小迈 · 正在连接 %1 规划工程方案...").arg(cfg.model));
                }

                QString roundContent;
                QElapsedTimer deltaThrottle;
                deltaThrottle.start();

                LlmStreamCallbacks cb;
                cb.cancelFlag = &token->cancel;
                cb.onReasoningDelta = [&totalReasoning, &roundContent, &executedTraces, &deltaThrottle, &postCoalescedUi, token](const QString& delta) {
                    if (!token->alive.load() || delta.isEmpty()) return;
                    totalReasoning += delta;
                    if (deltaThrottle.elapsed() < 55) return;
                    deltaThrottle.restart();
                    postCoalescedUi(QStringLiteral("小迈正在深度推演几何与动力学逻辑..."), roundContent, executedTraces, false);
                };
                cb.onContentDelta = [&roundContent, &executedTraces, &deltaThrottle, &postCoalescedUi, token](const QString& delta) {
                    if (!token->alive.load() || delta.isEmpty()) return;
                    roundContent += delta;
                    if (deltaThrottle.elapsed() < 55) return;
                    deltaThrottle.restart();
                    postCoalescedUi(QStringLiteral("小迈正在流式输出方案..."), roundContent, executedTraces, false);
                };
                cb.onToolCallStart = [&roundContent, &executedTraces, &postCoalescedUi, token](const QString& toolName) {
                    if (!token->alive.load()) return;
                    postCoalescedUi(QStringLiteral("正在准备调用内核工具 %1...").arg(toolName), roundContent, executedTraces, false);
                };

                const LlmChatResponse resp = LlmClient::chatWithTools(cfg, reqMessages, toolSchemas, cb);
                if (!token->alive.load() || !weakSelf)
                    return;

                if (!resp.reasoning.isEmpty() && totalReasoning.isEmpty())
                    totalReasoning = resp.reasoning;

                if (!resp.ok)
                {
                    allOk = false;
                    finalReply = token->cancel.load()
                        ? QStringLiteral("已按你的请求停止本轮流式生成。")
                        : QStringLiteral("**大模型调用未成功**：%1\n\n提示：你仍可直接点击上方领域快捷按钮离线执行全部 %2 项内核几何、网格与多体工具。")
                              .arg(resp.error).arg(54);
                    break;
                }

                if (resp.toolCalls.isEmpty())
                {
                    finalReply = resp.content.trimmed().isEmpty() ? roundContent.trimmed() : resp.content.trimmed();
                    break;
                }

                // 追加 assistant tool_calls 消息
                QJsonArray tcJsonArr;
                for (const LlmToolCall& tc : resp.toolCalls)
                {
                    tcJsonArr.push_back(QJsonObject{
                        {QStringLiteral("id"),   tc.id},
                        {QStringLiteral("type"), QStringLiteral("function")},
                        {QStringLiteral("function"), QJsonObject{
                            {QStringLiteral("name"),      tc.name},
                            {QStringLiteral("arguments"), tc.rawArguments.isEmpty() ? compactJsonText(tc.arguments) : tc.rawArguments}
                        }}
                    });
                }
                reqMessages.push_back(QJsonObject{
                    {QStringLiteral("role"),       QStringLiteral("assistant")},
                    {QStringLiteral("content"),    resp.content},
                    {QStringLiteral("tool_calls"), tcJsonArr}
                });

                // 逐项按 L0/L1/L2 风险分级在 Qt GUI 主线程确定性执行三维几何/草图/网格/多体工具（全程值拷贝，彻底杜绝跨线程悬垂引用）
                const int batchCount = resp.toolCalls.size();
                for (int tcIdx = 0; tcIdx < batchCount; ++tcIdx)
                {
                    if (!token->alive.load() || token->cancel.load() || !weakSelf)
                        break;

                    const LlmToolCall& tc = resp.toolCalls[tcIdx];
                    const QString tcName = tc.name;
                    const QString tcId   = tc.id;
                    const QJsonObject realArgs = useAnonymize
                        ? anonMapper.deanonymizeJson(tc.arguments).toObject()
                        : tc.arguments;

                    // 元工具动态扩容：即时解锁目标领域工具供下一轮调用
                    if (tcName == QLatin1String("request_domain_tools"))
                    {
                        const QString dom = realArgs.value(QStringLiteral("domain")).toString();
                        struct DomainExpandPacket
                        {
                            QJsonObject expRes;
                            QJsonArray nextSchemas;
                        };
                        auto pkt = std::make_shared<DomainExpandPacket>();
                        const bool dynPrune = cfg.dynamicToolPruning;
                        if (!runOnGuiThreadCancelSafe([pkt, tcName, realArgs, dom, rawPrompt, activeDomain, dynPrune](MxXiaoMaiWorkbench* wbSelf) {
                                wbSelf->m_workflowState.expandDomain(dom);
                                pkt->expRes = wbSelf->m_toolEngine->executeTool(tcName, realArgs);
                                pkt->nextSchemas = wbSelf->m_workflowState.selectToolSchemasForTurn(
                                    wbSelf->m_toolEngine->catalog(), rawPrompt, activeDomain, dynPrune);
                            }))
                        {
                            break;
                        }
                        toolSchemas = pkt->nextSchemas;
                        executedTraces.push_back(QStringLiteral("动态扩容工具域 %1 · 当前可用 %2 项").arg(dom).arg(toolSchemas.size()));
                        reqMessages.push_back(QJsonObject{
                            {QStringLiteral("role"),         QStringLiteral("tool")},
                            {QStringLiteral("tool_call_id"), tcId},
                            {QStringLiteral("name"),         tcName},
                            {QStringLiteral("content"),      compactJsonText(pkt->expRes)}
                        });
                        continue;
                    }

                    // L2 高风险/批量写操作：挂起当前工作线程并弹出 3D 高亮提案卡等待工程师确认（零阻塞 UI）
                    const ToolRiskLevel risk = MxXiaoMaiWorkflowState::classifyToolRisk(tcName, realArgs);
                    if (risk == ToolRiskLevel::L2_HighRiskConfirm && !autoApprovedAllL2ForTurn)
                    {
                        auto prom = std::make_shared<std::promise<HitlDecision>>();
                        auto fut  = prom->get_future();
                        auto settled = std::make_shared<std::atomic<bool>>(false);
                        auto resolveOnce = [prom, settled](HitlDecision d) {
                            if (!settled->exchange(true))
                                prom->set_value(d);
                        };
                        {
                            std::lock_guard<std::mutex> lk(token->hitlMutex);
                            if (!token->alive.load() || token->cancel.load())
                                break;
                            token->cancelPendingHitl = resolveOnce;
                        }
                        const HitlProposal prop = MxXiaoMaiHitlCards::buildProposalFromToolCall(
                            QStringLiteral("prop_%1_%2").arg(round).arg(tcId), tcName, realArgs);

                        postCoalescedUi(
                            QStringLiteral("等待确认工程操作 %1，可点击 确认执行 或 全部确认...").arg(tcName),
                            QString(), executedTraces, true,
                            QStringLiteral("小迈 · 等待确认操作：%1").arg(tcName));

                        QObject* targetObj = weakSelf.data();
                        if (!targetObj)
                        {
                            resolveOnce(HitlDecision::Cancelled);
                        }
                        else
                        {
                            QMetaObject::invokeMethod(targetObj, [weakSelf, token, prop, resolveOnce] {
                                if (!token->alive.load() || !weakSelf)
                                {
                                    resolveOnce(HitlDecision::Cancelled);
                                    return;
                                }
                                weakSelf->showProposalCardInteractive(prop, resolveOnce);
                            }, Qt::QueuedConnection);
                        }

                        const HitlDecision decision = fut.get();
                        {
                            std::lock_guard<std::mutex> lk(token->hitlMutex);
                            token->cancelPendingHitl = nullptr;
                        }
                        if (decision == HitlDecision::ConfirmedAll)
                            autoApprovedAllL2ForTurn = true;
                        if (decision == HitlDecision::Rejected || decision == HitlDecision::Cancelled)
                        {
                            const QJsonObject rej{
                                {QStringLiteral("ok"), false},
                                {QStringLiteral("cancelledByUser"), true},
                                {QStringLiteral("error"), QStringLiteral("用户在三维确认卡片中拒绝或取消了该模型变更操作")}
                            };
                            executedTraces.push_back(QStringLiteral("%1 -> 用户取消/拒绝").arg(tcName));
                            reqMessages.push_back(QJsonObject{
                                {QStringLiteral("role"),         QStringLiteral("tool")},
                                {QStringLiteral("tool_call_id"), tcId},
                                {QStringLiteral("name"),         tcName},
                                {QStringLiteral("content"),      compactJsonText(rej)}
                            });
                            continue;
                        }
                    }

                    postCoalescedUi(
                        QStringLiteral("正在执行内核工具 %1 · %2/%3...").arg(tcName).arg(tcIdx + 1).arg(batchCount),
                        QString(), executedTraces, true,
                        QStringLiteral("小迈 · 正在执行 %1 · %2/%3...").arg(tcName).arg(tcIdx + 1).arg(batchCount));

                    struct ToolExecPacket
                    {
                        QJsonObject toolResult;
                        bool stepMut = false;
                        QString stepTrace;
                    };
                    auto pkt = std::make_shared<ToolExecPacket>();
                    const bool ranOk = runOnGuiThreadCancelSafe([pkt, tcName, realArgs](MxXiaoMaiWorkbench* wbSelf) {
                        try
                        {
                            // 调用 motion_solve 前自动运行 Gate A~D 拦截检查
                            if (tcName == QLatin1String("motion_solve"))
                            {
                                auto* wb = wbSelf->m_mainWin->motionWorkbench();
                                const int sid = realArgs.value(QStringLiteral("scenarioId")).toInt(wb ? wb->activeScenarioId() : -1);
                                const AuditReport pre = MxXiaoMaiVerifier::runGateAudit(wbSelf->m_mainWin, sid);
                                if (!pre.passed)
                                {
                                    wbSelf->runGateAuditAndShowCard(sid);
                                    pkt->toolResult = QJsonObject{
                                        {QStringLiteral("ok"), false},
                                        {QStringLiteral("blockedByAuditGate"), true},
                                        {QStringLiteral("audit"), pre.toJson()},
                                        {QStringLiteral("error"), QStringLiteral("求解前模型检查发现 %1 项错误，请先修复后再求解").arg(pre.errorCount)}
                                    };
                                    pkt->stepTrace = QStringLiteral("求解前模型检查未通过 · %1 项错误").arg(pre.errorCount);
                                    return;
                                }
                            }

                            pkt->toolResult = wbSelf->m_toolEngine->executeTool(tcName, realArgs, &pkt->stepMut, &pkt->stepTrace);
                            const bool okStep = pkt->toolResult.value(QStringLiteral("ok")).toBool(false);

                            // 求解失败时自动弹出诊断树卡片
                            if (tcName == QLatin1String("motion_solve") && !okStep)
                            {
                                const auto diag = wbSelf->showDiagnosticCardForError(
                                    pkt->toolResult.value(QStringLiteral("error")).toString(),
                                    realArgs.value(QStringLiteral("scenarioId")).toInt(-1));
                                pkt->toolResult.insert(QStringLiteral("diagnostic"), diag.toJson());
                            }
                            if (pkt->stepMut)
                                wbSelf->syncScriptDrawerUi();
                            wbSelf->m_workflowState.advanceStageFromToolExecution(
                                tcName, okStep,
                                pkt->toolResult.value(QStringLiteral("data")).toObject().value(QStringLiteral("passed")).toBool(true));
                            if (wbSelf->m_chatPanel)
                                wbSelf->m_chatPanel->setSopStages(wbSelf->m_workflowState.stages(), true);
                        }
                        catch (const std::exception& ex)
                        {
                            pkt->toolResult = QJsonObject{
                                {QStringLiteral("ok"), false},
                                {QStringLiteral("error"), QStringLiteral("内核执行异常: %1").arg(QString::fromUtf8(ex.what()))}
                            };
                        }
                        catch (...)
                        {
                            pkt->toolResult = QJsonObject{
                                {QStringLiteral("ok"), false},
                                {QStringLiteral("error"), QStringLiteral("内核执行捕获未知异常")}
                            };
                        }
                    });
                    if (!ranOk)
                        break;

                    if (pkt->stepMut)
                        anyWorkspaceMutated = true;
                    const bool stepOk = pkt->toolResult.value(QStringLiteral("ok")).toBool(false);
                    executedTraces.push_back(pkt->stepTrace.isEmpty()
                        ? QStringLiteral("%1 · %2 · %3").arg(tcName, compactJsonText(realArgs), stepOk ? QStringLiteral("成功") : QStringLiteral("失败"))
                        : QStringLiteral("%1 · %2").arg(pkt->stepTrace, stepOk ? QStringLiteral("成功") : QStringLiteral("失败")));

                    postCoalescedUi(
                        QStringLiteral("已执行内核工具 %1，正在汇总反馈...").arg(tcName),
                        QString(),
                        executedTraces,
                        true);

                    const QJsonObject outgoingToolResult = useAnonymize
                        ? anonMapper.anonymizeJson(pkt->toolResult).toObject()
                        : pkt->toolResult;
                    reqMessages.push_back(QJsonObject{
                        {QStringLiteral("role"),         QStringLiteral("tool")},
                        {QStringLiteral("tool_call_id"), tcId},
                        {QStringLiteral("name"),         tcName},
                        {QStringLiteral("content"),      compactJsonText(outgoingToolResult)}
                    });
                }

                if (round + 1 == kMaxRounds && finalReply.isEmpty())
                    finalReply = QStringLiteral("已完成 %1 轮连续工程内核工具调用，请查看上方工具轨迹与三维视口结果。").arg(kMaxRounds);
            }

            if (!token->alive.load() || !weakSelf)
                return;

            const QString restoredReply = useAnonymize ? anonMapper.deanonymizeText(finalReply) : finalReply;
            QObject* finishTarget = weakSelf.data();
            if (!finishTarget)
                return;
            QMetaObject::invokeMethod(finishTarget, [weakSelf, token, restoredReply, totalReasoning, executedTraces, anyWorkspaceMutated, allOk, rawPrompt] {
                if (!token->alive.load() || !weakSelf)
                    return;
                MxUi::MxAsyncTaskRunner::reportStatusProgress(false, 0, false, QString());
                weakSelf->m_toolEngine->setTurnSnapshotLocked(false);
                weakSelf->m_llmBusy.store(false);
                weakSelf->syncScriptDrawerUi();
                const QString safeReply = restoredReply.isEmpty()
                    ? QStringLiteral("已完成请求处理。")
                    : restoredReply;
                if (allOk && !safeReply.isEmpty())
                {
                    weakSelf->m_llmConversation.push_back(QJsonObject{
                        {QStringLiteral("role"),    QStringLiteral("assistant")},
                        {QStringLiteral("content"), safeReply}
                    });
                }
                if (weakSelf->m_chatPanel)
                    weakSelf->m_chatPanel->finishStreamingTurn(safeReply, totalReasoning, executedTraces, anyWorkspaceMutated, rawPrompt);
                weakSelf->recordAssistantTurnAndSave(safeReply, totalReasoning, executedTraces);
                if (weakSelf->m_mascot && weakSelf->m_mascot->isVisible())
                    weakSelf->m_mascot->setMood(allOk ? XiaoMaiMood::Happy : XiaoMaiMood::Alert);
            }, Qt::QueuedConnection);
        }).detach();
    }

    void MxXiaoMaiWorkbench::compositeFloatingOverlays(QPainter& painter,
                                                       const QPoint& hostTopLeftGlobal,
                                                       int hostLogicalWidth) const
    {
        if (!m_dockedMode && m_mascot)
            m_mascot->compositeOnto(painter, hostTopLeftGlobal, hostLogicalWidth);
    }
} // namespace MxXiaoMai
