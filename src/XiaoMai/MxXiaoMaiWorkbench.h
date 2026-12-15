#pragma once

#include "PluginBridge/MxHostProviders.h"
#include "XiaoMai/MxXiaoMaiChatPanel.h"
#include "XiaoMai/MxXiaoMaiHitlCards.h"
#include "XiaoMai/MxXiaoMaiLlmClient.h"
#include "XiaoMai/MxXiaoMaiMascot.h"
#include "XiaoMai/MxXiaoMaiMcpBridge.h"
#include "XiaoMai/MxXiaoMaiSessionStore.h"
#include "XiaoMai/MxXiaoMaiToolEngine.h"
#include "XiaoMai/MxXiaoMaiVerifier.h"
#include "XiaoMai/MxXiaoMaiWorkflowState.h"

#include <QJsonArray>
#include <QObject>
#include <QPainter>
#include <QPoint>
#include <QPointer>
#include <QString>

#include <atomic>
#include <functional>
#include <future>
#include <memory>
#include <mutex>

class QMainWindow;
class QVBoxLayout;
class QWidget;

namespace ads
{
    class CDockWidget;
}

namespace MxUi
{
    class MxMainWindow;
}

namespace MxXiaoMai
{
    // =========================================================================
    // MxXiaoMaiWorkbench — 新一代工作台解耦模块 ("MxSim.XiaoMai.Agent")
    // 统一编排：
    //   1. 6 关节灵动悬浮精灵态 <-> 右侧 QtADS 常驻副驾驶停靠窗态（一键零丢帧切换）；
    //   2. 几何建模 + 参数约束草图 + 自研四面体有限元网格 + 多体机电液 28 项内核工具；
    //   3. 离线确定性工程剧本 & 多轮流式 Function-Calling + 三维视口多模态视觉问答；
    //   4. 全工作区原子快照一键撤销与回复实体链接三维聚焦高亮。
    // =========================================================================
    class MxXiaoMaiWorkbench final : public QObject,
                                     public MechCommon::IWorkbenchModule
    {
        Q_OBJECT
    public:
        explicit MxXiaoMaiWorkbench(MxUi::MxMainWindow* mainWindow, QObject* parent = nullptr);
        ~MxXiaoMaiWorkbench() override;

        // --- MechCommon::IWorkbenchModule ---
        QString moduleId() const override { return QStringLiteral("MxSim.XiaoMai.Agent"); }
        void onMainWindowCreated(QMainWindow* mainWindow,
                                 MechMainWindow::IRibbonHost* ribbonHost) override;

        // --- 双模式展示与主题同步 ---
        void showFloatingCompanion(bool openChatDrawer = true, int focusDomainTab = -1);
        void showDockedCopilot(int focusDomainTab = -1);
        void toggleDockAndFloatMode();
        void toggleVisibility();

        bool isDockedMode() const { return m_dockedMode; }
        bool isAssistantActive() const;
        bool isChatVisible() const;

        void openConfigDialog();
        void syncTheme();
        void refreshModelBadge();
        void teardownUi();

        // --- 编程式与交互式统一指令入口（返回同步剧本回复文本，或启动异步流式大模型会话） ---
        QString triggerQuickAction(const QString& actionKey);
        QString submitUserPrompt(const QString& prompt, bool attachViewport = false);
        void cancelActiveStream();

        // --- 截图透明合成支持（悬浮精灵、气泡与悬浮对话卡片） ---
        void compositeFloatingOverlays(QPainter& painter,
                                       const QPoint& hostTopLeftGlobal,
                                       int hostLogicalWidth) const;

        // --- 子组件访问器（供主窗口布局管理与自动化回归测试使用） ---
        MxXiaoMaiToolEngine* toolEngine() const { return m_toolEngine.get(); }
        MxXiaoMaiChatPanel* chatPanel() const { return m_chatPanel; }
        MxXiaoMaiMascot* mascot() const { return m_mascot; }
        MxXiaoMaiMcpBridge* mcpBridge() const { return m_mcpBridge.get(); }
        MxXiaoMaiWorkflowState& workflowState() { return m_workflowState; }
        const MxXiaoMaiWorkflowState& workflowState() const { return m_workflowState; }
        ads::CDockWidget* copilotDock();

        // v2 工程级闭环操作（供 UI 与自动化验收统一调用）
        AuditReport runGateAuditAndShowCard(int scenarioId = -1);
        SolverDiagnosticReport showDiagnosticCardForError(const QString& solverError, int scenarioId = -1);
        void showProposalCardInteractive(const HitlProposal& proposal,
                                         std::function<void(HitlDecision)> onDecision);
        void syncScriptDrawerUi();
        void setMcpAutoApproveForTesting(bool on) { m_mcpAutoApproveOverride = on; }
        void setAutoApproveHitlForTesting(bool on) { m_autoApproveHitlOverride = on; }

        // v3 多配置档切换与多会话持久化管理接口（供 UI 与回归测试统一驱动）
        QString activeProfileId() const;
        bool switchActiveProfile(const QString& profileId, bool announceInChat = true);
        QString activeSessionId() const { return m_activeSession.sessionId; }
        const XiaoMaiChatSession& activeSession() const { return m_activeSession; }
        QString createNewChatSession(const QString& customTitle = QString());
        bool switchChatSession(const QString& sessionId);
        bool renameChatSession(const QString& sessionId, const QString& newTitle);
        bool setChatSessionPinned(const QString& sessionId, bool pinned);
        bool deleteChatSession(const QString& sessionId);
        void refreshProfileAndSessionBars();
        void reloadFromStorageForTesting();

        std::function<void(bool active)> onActiveStateChanged;

    private:
        struct AsyncLifeToken
        {
            std::atomic<bool> alive{true};
            std::atomic<bool> cancel{false};
            std::mutex hitlMutex;
            std::function<void(HitlDecision)> cancelPendingHitl;
        };

        void ensureUiCreated();
        void ensureCopilotDockCreated();
        void startLocalMcpBridge();
        void notifyActiveState();
        void resetLifeTokenAndAbortStream();
        void loadOrInitPersistentSession();
        void recordUserTurnAndSave(const QString& userText);
        void recordAssistantTurnAndSave(const QString& markdownText,
                                        const QString& reasoningTrace = QString(),
                                        const QStringList& stepTraces = {});
        void recordCardTurnAndSave(ChatItemKind kind,
                                   const QString& cardTitle,
                                   const QString& summaryText,
                                   const QString& detailCode = QString(),
                                   bool blockedOrError = false);
        void renameSessionInteractive(const QString& sessionId);
        void exportActiveSessionInteractive(bool asMarkdown);
        void handleSopStageClicked(int stageIdx);
        void exportReproducibleScriptDialog();
        void startOnlineMultiRoundStream(const LlmProviderConfig& cfg,
                                         const QString& rawPrompt,
                                         const QImage& optionalViewportImage);

        MxUi::MxMainWindow* m_mainWin = nullptr;
        std::unique_ptr<MxXiaoMaiToolEngine> m_toolEngine;
        std::unique_ptr<MxXiaoMaiMcpBridge>  m_mcpBridge;
        MxXiaoMaiWorkflowState m_workflowState;

        QPointer<MxXiaoMaiMascot>    m_mascot;
        QPointer<MxXiaoMaiChatPanel> m_chatPanel;

        ads::CDockWidget* m_copilotDock   = nullptr;
        QWidget*          m_dockHost      = nullptr;
        QVBoxLayout*      m_dockHostLayout = nullptr;

        bool m_dockedMode    = false;
        bool m_switchingMode = false;
        bool m_mcpAutoApproveOverride  = false;
        bool m_autoApproveHitlOverride = false;

        std::shared_ptr<AsyncLifeToken> m_lifeToken;
        std::atomic<bool> m_llmBusy{false};
        QJsonArray m_llmConversation;
        XiaoMaiChatSession m_activeSession;
    };
} // namespace MxXiaoMai
