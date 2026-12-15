#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>

namespace MxXiaoMai
{
    enum class ChatItemKind : int
    {
        UserPrompt       = 0,
        AssistantReply   = 1,
        AuditSummaryCard = 2,
        DiagSummaryCard  = 3,
        HitlSummaryCard  = 4
    };

    struct ChatHistoryItem
    {
        ChatItemKind kind = ChatItemKind::AssistantReply;
        QString text;
        QString reasoningTrace;
        QStringList stepTraces;
        QString cardTitle;
        QString cardDetail;
        bool cardBlockedOrError = false;
        qint64 timestampEpochMs = 0;

        QJsonObject toJson() const;
        static ChatHistoryItem fromJson(const QJsonObject& obj);
    };

    struct XiaoMaiChatSession
    {
        QString sessionId;
        QString title;
        bool titleLockedByUser = false;
        bool pinned = false;
        qint64 createdAtEpochMs = 0;
        qint64 updatedAtEpochMs = 0;
        QString lastProfileId;
        int activeDomainIndex = 0;
        QVector<ChatHistoryItem> items;
        QJsonArray llmConversation;

        QString buildPreviewSnippet() const;
        QJsonObject toJson() const;
        static XiaoMaiChatSession fromJson(const QJsonObject& obj);
    };

    struct SessionIndexEntry
    {
        QString sessionId;
        QString title;
        QString previewSnippet;
        int messageCount = 0;
        bool pinned = false;
        qint64 createdAtEpochMs = 0;
        qint64 updatedAtEpochMs = 0;

        QJsonObject toJson() const;
        static SessionIndexEntry fromJson(const QJsonObject& obj);
    };

    // =========================================================================
    // MxXiaoMaiSessionStore — 小迈智能体历史对话记录与多会话磁盘原子持久化管理器
    // 支持：自动创建/命名、置顶、重命名、模糊搜索索引、跨进程重启恢复及 Markdown / JSON 导出
    // =========================================================================
    class MxXiaoMaiSessionStore
    {
    public:
        static QString sessionsDirectoryPath();
        static QString indexFilePath();
        static QString sessionFilePath(const QString& sessionId);

        static QVector<SessionIndexEntry> loadIndex(QString* outLastActiveSessionId = nullptr);
        static bool saveIndex(const QVector<SessionIndexEntry>& entries,
                              const QString& activeSessionId,
                              QString* errorOut = nullptr);

        static XiaoMaiChatSession loadSession(const QString& sessionId, bool* outOk = nullptr);
        static bool saveSession(const XiaoMaiChatSession& session,
                                bool setAsLastActive = true,
                                QString* errorOut = nullptr);

        static XiaoMaiChatSession createNewSession(const QString& initialProfileId = QString(),
                                                   const QString& customTitle = QString());
        static bool renameSession(const QString& sessionId,
                                  const QString& newTitle,
                                  QString* errorOut = nullptr);
        static bool setSessionPinned(const QString& sessionId,
                                     bool pinned,
                                     QString* errorOut = nullptr);
        static bool clearSessionMessages(const QString& sessionId,
                                         QString* errorOut = nullptr);
        static bool deleteSession(const QString& sessionId,
                                  QString* outNextActiveSessionId = nullptr,
                                  QString* errorOut = nullptr);

        static QString makeAutoTitleFromPrompt(const QString& prompt);
        static QJsonArray sanitizeLlmConversationForDisk(const QJsonArray& rawConversation);

        static bool exportSessionToMarkdown(const XiaoMaiChatSession& session,
                                            const QString& filePath,
                                            QString* errorOut = nullptr);
        static bool exportSessionToJson(const XiaoMaiChatSession& session,
                                        const QString& filePath,
                                        QString* errorOut = nullptr);
    };
} // namespace MxXiaoMai
