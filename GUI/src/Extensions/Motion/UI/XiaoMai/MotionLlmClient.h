#pragma once
#pragma execution_character_set("utf-8")
#include "MotionBaseCompat.h"


#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QVector>
#include <atomic>
#include <functional>

namespace MxMotionExt {

struct LlmProviderConfig {
    QString providerName = "OpenAI Compatible";
    QString baseUrl      = "https://api.openai.com";
    QString apiKey;
    QString model        = "gpt-4o-mini";
    QString apiMode      = "auto"; // "auto" | "chat_completions" | "responses"
    double temperature   = 0.2;
    int maxTokens        = 4096;
    int timeoutMs        = 90000;
    QString systemPrompt;

    bool isLocalEndpoint() const
    {
        const QString u = baseUrl.trimmed().toLower();
        return u.contains("://127.0.0.1") || u.contains("://localhost")
            || u.contains("://192.168.") || u.contains("://10.") || u.contains("://172.");
    }
    bool isConfigured() const
    {
        if (baseUrl.trimmed().isEmpty() || model.trimmed().isEmpty()) return false;
        return !apiKey.trimmed().isEmpty() || isLocalEndpoint();
    }
    QString maskedApiKey() const;
    QJsonObject toJson(bool maskKey = false) const;
    static LlmProviderConfig fromJson(const QJsonObject& obj);
};

class MX_EXT_MOTION_EXPORT LlmConfigStore {
public:
    static QString configFilePath();
    static LlmProviderConfig load();
    static bool save(const LlmProviderConfig& cfg, QString* errorOut = nullptr);
};

struct LlmToolCall {
    QString id;
    QString name;
    QJsonObject arguments;
    QString rawArguments;
};

struct LlmChatResponse {
    bool ok = false;
    QString content;
    QString reasoning; // Optional chain-of-thought / reasoning summary returned by model
    QVector<LlmToolCall> toolCalls;
    QString endpointUsed;
    int httpStatus = 0;
    int latencyMs = 0;
    QString error;
};

struct LlmStreamCallbacks {
    std::function<void(const QString& reasoningDelta)> onReasoningDelta;
    std::function<void(const QString& contentDelta)> onContentDelta;
    std::function<void(const QString& toolName)> onToolCallStart;
    std::atomic<bool>* cancelFlag = nullptr;

    bool hasAny() const { return static_cast<bool>(onReasoningDelta) || static_cast<bool>(onContentDelta) || static_cast<bool>(onToolCallStart); }
};

class MX_EXT_MOTION_EXPORT LlmClient {
public:
    // Normalize baseUrl + suffix ("/v1/chat/completions", "/v1/responses", "/v1/models") cleanly without duplicating /v1
    static QString buildEndpointUrl(const QString& baseUrl, const QString& endpointSuffix);

    // Fetch available model IDs from OpenAI-compatible GET /v1/models endpoint
    static bool fetchModels(const LlmProviderConfig& cfg,
                            QStringList& outModels,
                            QString* endpointUsedOut = nullptr,
                            int* latencyMsOut = nullptr,
                            QString* errorOut = nullptr,
                            std::atomic<bool>* cancelFlag = nullptr);

    // Quick connectivity & authentication check against the configured OpenAI-compatible relay
    static bool testConnection(const LlmProviderConfig& cfg,
                               QString* replyPreviewOut = nullptr,
                               QString* endpointUsedOut = nullptr,
                               int* latencyMsOut = nullptr,
                               QString* errorOut = nullptr,
                               std::atomic<bool>* cancelFlag = nullptr);

    // Send OpenAI-format messages (role: system/user/assistant/tool) + optional OpenAI tools schema array.
    // Supports both /v1/chat/completions and /v1/responses (auto-fallback in "auto" mode).
    // When streamCb.hasAny() is true, uses WinHTTP incremental SSE streaming with automatic non-SSE fallback.
    static LlmChatResponse chatWithTools(const LlmProviderConfig& cfg,
                                         const QJsonArray& messages,
                                         const QJsonArray& tools = QJsonArray(),
                                         const LlmStreamCallbacks& streamCb = LlmStreamCallbacks());

    // Build an OpenAI multimodal Vision user message (text + base64 PNG/JPEG) for ISO drawing / field photo parsing
    static QJsonObject makeVisionUserMessage(const QString& textPrompt,
                                             const QString& imagePath,
                                             QString* errorOut = nullptr);

    // Extract structured DesignBasis JSON from an ISO single-line drawing or field photo using configured Vision LLM
    static bool extractIsoDesignBasis(const LlmProviderConfig& cfg,
                                      const QString& imagePath,
                                      QJsonObject& outSpec,
                                      QString* errorOut = nullptr);
};

} // namespace MxMotionExt
