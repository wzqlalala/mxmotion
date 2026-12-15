#pragma once

#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>

#include <atomic>
#include <functional>

namespace MxXiaoMai
{
    struct LlmProviderConfig
    {
        QString providerName = QStringLiteral("OpenAI Compatible");
        QString baseUrl      = QStringLiteral("https://api.openai.com/v1");
        QString apiKey;
        QString model        = QStringLiteral("gpt-4o-mini");
        QString apiMode      = QStringLiteral("auto"); // "auto" | "chat_completions" | "responses"
        double  temperature  = 0.2;
        int     maxTokens    = 4096;
        int     timeoutMs    = 90000;
        bool    anonymizeExternal   = false;
        bool    allowMcpAutoApprove = false;
        bool    dynamicToolPruning  = true;
        bool    forceOfflineEngine  = false;
        QString systemPrompt;

        bool isLocalEndpoint() const
        {
            const QString u = baseUrl.trimmed().toLower();
            return u.contains(QLatin1String("://127.0.0.1")) ||
                   u.contains(QLatin1String("://localhost")) ||
                   u.contains(QLatin1String("://192.168.")) ||
                   u.contains(QLatin1String("://10.")) ||
                   u.contains(QLatin1String("://172."));
        }

        bool isConfigured() const
        {
            if (forceOfflineEngine)
                return false;
            if (baseUrl.trimmed().isEmpty() || model.trimmed().isEmpty())
                return false;
            return !apiKey.trimmed().isEmpty() || isLocalEndpoint();
        }

        QString maskedApiKey() const;
        QJsonObject toJson(bool maskKey = false) const;
        static LlmProviderConfig fromJson(const QJsonObject& obj);
    };

    struct LlmProviderPreset
    {
        QString presetKind;
        QString title;
        QString defaultDisplayName;
        QString providerName;
        QString baseUrl;
        QString defaultModel;
        QString apiMode;
        bool    forceOffline = false;
    };

    struct LlmProviderProfile
    {
        QString profileId;
        QString displayName;
        QString presetKind = QStringLiteral("openai");
        LlmProviderConfig config;
        qint64 updatedAtEpochMs = 0;

        QJsonObject toJson(bool maskKey = false) const;
        static LlmProviderProfile fromJson(const QJsonObject& obj);
    };

    struct LlmProfileRegistry
    {
        int schemaVersion = 2;
        QString activeProfileId;
        QVector<LlmProviderProfile> profiles;

        const LlmProviderProfile* findProfile(const QString& id) const;
        LlmProviderProfile* findProfileMutable(const QString& id);
        const LlmProviderProfile* activeProfile() const;
    };

    class LlmConfigStore
    {
    public:
        static QString defaultFullStackSystemPrompt();
        static QString ensureFullStackSystemPrompt(const QString& rawPrompt);

        // 支持测试沙箱重定向（传空字符串恢复标准用户配置目录）
        static void setStorageRootForTesting(const QString& customRootDir);
        static QString storageDirectoryPath();
        static QString configFilePath();
        static QString profilesFilePath();

        // 8 类内置服务商与离线预设模板 + 多配置档增删改查/复制/激活切换
        static QVector<LlmProviderPreset> providerPresets();
        static LlmProviderProfile makeProfileFromPreset(const QString& presetKind,
                                                        const QString& customDisplayName = QString());

        static LlmProfileRegistry loadRegistry();
        static bool saveRegistry(const LlmProfileRegistry& registry, QString* errorOut = nullptr);

        static LlmProviderProfile activeProfile();
        static bool setActiveProfileId(const QString& profileId, QString* errorOut = nullptr);
        static QString upsertProfile(const LlmProviderProfile& profile,
                                     bool makeActive = false,
                                     QString* errorOut = nullptr);
        static QString duplicateProfile(const QString& sourceProfileId, QString* errorOut = nullptr);
        static bool deleteProfile(const QString& profileId, QString* errorOut = nullptr);

        // 保持 100% 向后兼容：load() 返回当前激活配置档，save() 更新当前激活配置档并同步写回注册表
        static LlmProviderConfig load();
        static bool save(const LlmProviderConfig& cfg, QString* errorOut = nullptr);
    };

    struct LlmToolCall
    {
        QString id;
        QString name;
        QJsonObject arguments;
        QString rawArguments;
    };

    struct LlmChatResponse
    {
        bool ok = false;
        QString content;
        QString reasoning;
        QVector<LlmToolCall> toolCalls;
        QString endpointUsed;
        int httpStatus = 0;
        int latencyMs = 0;
        QString error;
    };

    struct LlmStreamCallbacks
    {
        std::function<void(const QString& reasoningDelta)> onReasoningDelta;
        std::function<void(const QString& contentDelta)>   onContentDelta;
        std::function<void(const QString& toolName)>       onToolCallStart;
        std::atomic<bool>* cancelFlag = nullptr;

        bool hasAny() const
        {
            return static_cast<bool>(onReasoningDelta) ||
                   static_cast<bool>(onContentDelta) ||
                   static_cast<bool>(onToolCallStart);
        }
    };

    class LlmClient
    {
    public:
        static QString buildEndpointUrl(const QString& baseUrl, const QString& endpointSuffix);

        static bool fetchModels(const LlmProviderConfig& cfg,
                                QStringList& outModels,
                                QString* endpointUsedOut = nullptr,
                                int* latencyMsOut = nullptr,
                                QString* errorOut = nullptr);

        static bool testConnection(const LlmProviderConfig& cfg,
                                   QString* replyPreviewOut = nullptr,
                                   QString* endpointUsedOut = nullptr,
                                   int* latencyMsOut = nullptr,
                                   QString* errorOut = nullptr);

        static LlmChatResponse chatWithTools(const LlmProviderConfig& cfg,
                                             const QJsonArray& messages,
                                             const QJsonArray& tools = QJsonArray(),
                                             const LlmStreamCallbacks& streamCb = LlmStreamCallbacks());

        static QJsonObject makeVisionUserMessageFromImage(const QString& textPrompt,
                                                          const QImage& image,
                                                          QString* errorOut = nullptr);

        static QJsonObject makeVisionUserMessage(const QString& textPrompt,
                                                 const QString& imagePath,
                                                 QString* errorOut = nullptr);
    };
} // namespace MxXiaoMai
