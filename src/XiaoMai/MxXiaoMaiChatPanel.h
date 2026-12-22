#pragma once

#include "XiaoMai/MxXiaoMaiLlmClient.h"
#include "XiaoMai/MxXiaoMaiSessionStore.h"
#include "XiaoMai/MxXiaoMaiUndoAndAudit.h"
#include "XiaoMai/MxXiaoMaiWorkflowState.h"

#include <QPixmap>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QWidget>

#include <functional>

class QComboBox;
class QFrame;
class QGridLayout;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QScrollArea;
class QToolButton;
class QVBoxLayout;

namespace XiaoMaiUi { class MessageView; }

namespace MxXiaoMai
{
    using AutoFitEngineeringBubble = XiaoMaiUi::MessageView;

    // =========================================================================
    // MxXiaoMaiChatPanel — 可无缝挂载于“悬浮伴侣卡片”或“QtADS 右侧停靠副驾驶窗”的统一对话面板
    // 遵循 MxSim 工程界面规范与克制中性灰蓝层级（支持浅色 / 深色 / 护眼三主题与全领域分段快捷操作）
    // =========================================================================
    class MxXiaoMaiChatPanel final : public QWidget
    {
        Q_OBJECT
    public:
        explicit MxXiaoMaiChatPanel(const QPixmap& avatar, QWidget* parent = nullptr);
        ~MxXiaoMaiChatPanel() override = default;

        void syncThemeFromPalette();
        void setDockedPresentation(bool docked);
        bool isDockedPresentation() const { return m_dockedPresentation; }

        void setWidePresentation(bool wide);
        bool isWidePresentation() const { return m_widePresentation; }

        void setModelBadgeText(const QString& statusText, bool onlineConfigured);
        void setToolCountBadge(int toolCount);

        bool attachViewportSnapshotEnabled() const;
        void setAttachViewportSnapshotEnabled(bool on);

        void addMessage(const QString& markdownOrPlain,
                        bool isUser,
                        bool offerUndo = false,
                        const QString& undoSummary = QString(),
                        const QStringList& stepTraces = {});

        void beginStreamingTurn(const QString& statusText);
        void updateStreamingTurn(const QString& statusText,
                                 const QString& liveMarkdown = QString(),
                                 const QStringList& liveStepTraces = {});
        void finishStreamingTurn(const QString& finalMarkdown,
                                 const QString& reasoningTrace = QString(),
                                 const QStringList& stepTraces = {},
                                 bool offerUndo = false,
                                 const QString& undoSummary = QString());

        void clearConversation();
        void focusInput();
        void rebalanceBubbleWidths();
        void selectDomainTab(int domainIndex) { rebuildQuickChipsForDomain(domainIndex); }
        int activeDomainIndex() const { return m_activeDomainIndex; }

        // v2: 6 阶段 SOP 进度条、结构化交互卡片与底部可折叠专家脚本审计抽屉
        void setSopStages(const QVector<SopStageInfo>& stages, bool visible = true);
        void addEmbeddedCard(QWidget* cardWidget);
        void refreshScriptDrawer(const QVector<ScriptAuditEntry>& entries, int undoDepth);
        void setScriptDrawerExpanded(bool expanded);
        bool isScriptDrawerExpanded() const;
        int embeddedCardCount() const { return m_embeddedCards.size(); }

        // v3: 多 AI 配置档一键快切 & 历史对话记录 / 多会话管理器
        void setProfileChoices(const QVector<LlmProviderProfile>& profiles, const QString& activeProfileId);
        void setSessionIndexEntries(const QVector<SessionIndexEntry>& entries,
                                    const QString& activeSessionId,
                                    const QString& activeTitle);
        void setSessionDrawerExpanded(bool expanded);
        bool isSessionDrawerExpanded() const;
        void renderRestoredSession(const XiaoMaiChatSession& session);
        void addHistoryTraceFold(const QString& reasoningTrace, const QStringList& stepTraces);
        void addRestoredSummaryCard(ChatItemKind kind,
                                    const QString& cardTitle,
                                    const QString& summaryText,
                                    const QString& detailCode,
                                    bool blockedOrError);

        QComboBox* profileQuickCombo() const { return m_profileQuickCombo; }
        QListWidget* sessionListWidget() const { return m_sessionListWidget; }
        QLineEdit* sessionSearchEdit() const { return m_sessionSearchEdit; }
        QFrame* headerBandFrame() const { return m_headerFrame; }

        // 宿主交互钩子
        std::function<void(const QString& text, bool attachViewport)> onSendPrompt;
        std::function<void(const QString& actionKey)> onQuickAction;
        std::function<void()> onToggleDockMode;
        std::function<void(bool wide)> onToggleWideMode;
        std::function<void()> onOpenConfig;
        std::function<void(const QString& profileId)> onSelectProfile;
        std::function<void()> onNewSessionRequested;
        std::function<void(const QString& sessionId)> onSwitchSessionRequested;
        std::function<void(const QString& sessionId)> onRenameSessionRequested;
        std::function<void(const QString& sessionId, bool pinned)> onPinSessionRequested;
        std::function<void(const QString& sessionId)> onDeleteSessionRequested;
        std::function<void(bool asMarkdown)> onExportSessionRequested;
        std::function<void()> onClearHistory;
        std::function<void()> onCancelStream;
        std::function<void()> onUndoWorkspace;
        std::function<void(const QString& txId)> onUndoToTxId;
        std::function<void()> onExportScriptRequested;
        std::function<void(int stageIndex)> onSopStageClicked;
        std::function<void(const QString& scheme, int id)> onEntityLinkClicked;
        std::function<void()> onCloseRequested;

    protected:
        bool eventFilter(QObject* watched, QEvent* event) override;

    private:
        void rebuildQuickChipsForDomain(int domainIndex);
        void clearMessageWidgetsOnly();
        void updateActionVisibility();
        void rebuildFilteredSessionList();
        int bubbleMaxWidth() const;
        void scrollToBottomDeferred();
        void handleAnchorUrl(const QString& href);

        QFrame* m_cardFrame   = nullptr;
        QFrame* m_headerFrame = nullptr;
        QLabel* m_titleLbl    = nullptr;

        QPushButton* m_btnReport   = nullptr;
        QPushButton* m_btnDockMode = nullptr;
        QPushButton* m_btnWideMode = nullptr;
        QPushButton* m_btnConfig   = nullptr;
        QToolButton* m_btnClose    = nullptr;

        // v3: 会话与多配置快捷栏 + 折叠式历史会话抽屉
        QFrame*      m_sessionBarFrame    = nullptr;
        QPushButton* m_btnSessionDrawer   = nullptr;
        QPushButton* m_btnNewSession      = nullptr;
        QComboBox*   m_profileQuickCombo  = nullptr;
        QPushButton* m_btnSessionMore     = nullptr;

        QFrame*      m_sessionDrawerFrame = nullptr;
        QLineEdit*   m_sessionSearchEdit  = nullptr;
        QListWidget* m_sessionListWidget  = nullptr;
        QVector<SessionIndexEntry> m_cachedSessionEntries;
        QString      m_activeSessionId;
        QString      m_activeSessionTitle;

        QWidget* m_actionBar = nullptr;
        QComboBox* m_domainCombo = nullptr;
        QPushButton* m_quickToggle = nullptr;
        QPushButton* m_sopToggle = nullptr;
        QLabel* m_emptySessions = nullptr;
        int m_activeDomainIndex = 0;
        QWidget* m_chipHost = nullptr;
        QGridLayout* m_chipGrid = nullptr;
        QVector<QPushButton*> m_chipButtons;

        // v2 顶部 6 阶段 MBD SOP 进度条与底部专家脚本抽屉
        QFrame* m_sopBarFrame = nullptr;
        QVector<QPushButton*> m_sopStageButtons;
        QVector<QWidget*> m_embeddedCards;
        QFrame* m_scriptDrawerFrame = nullptr;
        QPushButton* m_scriptDrawerToggle = nullptr;
        QPushButton* m_btnExportScript = nullptr;
        QWidget* m_scriptDrawerBody = nullptr;
        QVBoxLayout* m_scriptListLayout = nullptr;
        QVector<ScriptAuditEntry> m_cachedScripts;
        int m_cachedUndoDepth = 0;

        QScrollArea* m_scrollArea = nullptr;
        QWidget*     m_msgHost    = nullptr;
        QVBoxLayout* m_msgLayout  = nullptr;

        QWidget* m_pendingRow = nullptr;
        QLabel*  m_pendingStatusLbl = nullptr;
        QLabel*  m_pendingStepsLbl  = nullptr;
        AutoFitEngineeringBubble* m_pendingReplyBubble = nullptr;

        QVector<AutoFitEngineeringBubble*> m_richBubbles;
        QVector<QPair<AutoFitEngineeringBubble*, QString>> m_markdownHistory;

        QFrame*      m_composerFrame = nullptr;
        QPushButton* m_btnSlash      = nullptr;
        QPushButton* m_btnVisionSnap = nullptr;
        QLineEdit*   m_inputEdit     = nullptr;
        QPushButton* m_btnSend       = nullptr;

        QString m_idleBadgeText = QStringLiteral("本地工具");
        bool m_dockedPresentation = false;
        bool m_widePresentation   = false;
        bool m_streaming          = false;
        int  m_toolCount          = 28;
    };
} // namespace MxXiaoMai
