#pragma execution_character_set("utf-8")
#include "MotionLlmClient.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QMap>
#include <QSet>
#include <QStandardPaths>
#include <QUrl>
#include <QtGlobal>
#include <algorithm>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>
#endif

namespace MxMotionExt {

namespace {

QString defaultEngineeringSystemPrompt()
{
    return QString::fromUtf8(
        "你是 MxSim.Motion（多体系统动力学与机电液耦合仿真平台）的行业专用工程智能体“小迈”。\n"
        "你拥有确定性的多体工程工具，可直接查询、修改、求解当前多体模型并运行内置 Python 3.7 批处理命令流：\n"
        "- 模型查询：`motion_get_model_info`、`motion_list_entities`、`motion_get_param`\n"
        "- 建模修改：`motion_set_param`、`motion_add_entity`、`motion_delete_entity`、`motion_clone_scenario`\n"
        "- 求解分析：`motion_solve`、`motion_list_channels`、`motion_get_channel`、`motion_run_python`\n"
        "- 交付与联动：`motion_export_csv`、`motion_export_report`、`motion_focus_entity`\n"
        "请严格遵守以下工程行为准则：\n"
        "1. 回答结构清晰，善用 Markdown（加粗结论、分点列表、前后对比表）。提及具体运动体或运动副时请写为 `运动体 #2` 或 `运动副 #1`，用户点击后软件会自动在三维视口中聚焦高亮。\n"
        "2. 零幻觉原则：凡涉及质量、刚度、阻尼、接触力峰值、位移、速度、自由度或仿真结果，必须先调用对应工具获取真实数据，严禁估算或编造数字。\n"
        "3. 参数扫描与复杂后处理：当用户要求多组参数扫描、频谱统计或批处理计算时，可调用 `motion_run_python` 直接执行内嵌 Python 3.7 + numpy 脚本并返回精确计算表。\n"
        "4. 修改前系统已自动备份快照（支持一键撤销），修改参数后请简要说明变更明细与求解指标对比。");
}

struct HttpRawResult {
    bool transportOk = false;
    int httpStatus = 0;
    QString contentType;
    QByteArray body;
    QString error;
    int latencyMs = 0;
};

// Streaming inline <think>...</think> splitter so DeepSeek/Qwen style think blocks stream cleanly into reasoning vs content
class ThinkStreamSplitter {
public:
    void feed(const QString& delta,
              const std::function<void(const QString&)>& onReason,
              const std::function<void(const QString&)>& onContent)
    {
        if (delta.isEmpty()) return;
        buf_ += delta;
        for (;;) {
            if (!inThink_) {
                const int idx = buf_.indexOf("<think>", 0, Qt::CaseInsensitive);
                if (idx >= 0) {
                    const QString before = buf_.left(idx);
                    if (!before.isEmpty() && onContent) onContent(before);
                    buf_.remove(0, idx + 7);
                    inThink_ = true;
                    continue;
                }
                // Hold back trailing partial prefix of "<think>"
                const int hold = partialSuffixLen(buf_, QStringLiteral("<think>"));
                const int emitLen = buf_.size() - hold;
                if (emitLen > 0) {
                    const QString chunk = buf_.left(emitLen);
                    buf_.remove(0, emitLen);
                    if (onContent) onContent(chunk);
                }
                break;
            } else {
                const int idx = buf_.indexOf("</think>", 0, Qt::CaseInsensitive);
                if (idx >= 0) {
                    const QString inner = buf_.left(idx);
                    if (!inner.isEmpty() && onReason) onReason(inner);
                    buf_.remove(0, idx + 8);
                    inThink_ = false;
                    continue;
                }
                const int hold = partialSuffixLen(buf_, QStringLiteral("</think>"));
                const int emitLen = buf_.size() - hold;
                if (emitLen > 0) {
                    const QString chunk = buf_.left(emitLen);
                    buf_.remove(0, emitLen);
                    if (onReason) onReason(chunk);
                }
                break;
            }
        }
    }

    void flush(const std::function<void(const QString&)>& onReason,
               const std::function<void(const QString&)>& onContent)
    {
        if (buf_.isEmpty()) return;
        const QString rem = buf_;
        buf_.clear();
        if (inThink_) { if (onReason) onReason(rem); }
        else { if (onContent) onContent(rem); }
    }

private:
    static int partialSuffixLen(const QString& s, const QString& tag)
    {
        const int maxLen = std::min(s.size(), tag.size() - 1);
        for (int len = maxLen; len >= 1; --len) {
            if (s.rightRef(len).compare(tag.leftRef(len), Qt::CaseInsensitive) == 0) {
                return len;
            }
        }
        return 0;
    }

    bool inThink_ = false;
    QString buf_;
};

#ifdef _WIN32
HttpRawResult winHttpRequestJson(const QString& method, const QString& urlStr, const QString& apiKey, const QByteArray& jsonBody, int timeoutMs)
{
    HttpRawResult res;
    QElapsedTimer timer;
    timer.start();

    const QUrl url(urlStr);
    if (!url.isValid() || url.host().isEmpty()) {
        res.error = QString::fromUtf8("无效的 API URL: %1").arg(urlStr);
        return res;
    }

    const bool useTls = (url.scheme().compare("https", Qt::CaseInsensitive) == 0);
    const int port = (url.port() > 0) ? url.port() : (useTls ? INTERNET_DEFAULT_HTTPS_PORT : INTERNET_DEFAULT_HTTP_PORT);
    QString path = url.path();
    if (path.isEmpty()) path = "/";
    if (url.hasQuery()) path += "?" + url.query();

    const std::wstring wMethod = method.toStdWString();
    const std::wstring wHost = url.host().toStdWString();
    const std::wstring wPath = path.toStdWString();

    HINTERNET hSession = WinHttpOpen(L"MxSim.Motion/1.0",
                                     WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                     WINHTTP_NO_PROXY_NAME,
                                     WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) {
        res.error = QString("WinHttpOpen failed (err=%1)").arg(GetLastError());
        return res;
    }

    const int effTimeout = std::max(5000, timeoutMs);
    WinHttpSetTimeouts(hSession, std::min(15000, effTimeout), std::min(15000, effTimeout), effTimeout, effTimeout);

    HINTERNET hConnect = WinHttpConnect(hSession, wHost.c_str(), static_cast<INTERNET_PORT>(port), 0);
    if (!hConnect) {
        res.error = QString("WinHttpConnect failed for %1 (err=%2)").arg(url.host()).arg(GetLastError());
        WinHttpCloseHandle(hSession);
        return res;
    }

    const DWORD flags = useTls ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hRequest = WinHttpOpenRequest(hConnect, wMethod.c_str(), wPath.c_str(), nullptr,
                                            WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!hRequest) {
        res.error = QString("WinHttpOpenRequest failed (err=%1)").arg(GetLastError());
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return res;
    }

    QString headers = "Accept: application/json\r\n";
    if (!jsonBody.isEmpty()) headers += "Content-Type: application/json\r\n";
    if (!apiKey.trimmed().isEmpty()) {
        headers += "Authorization: Bearer " + apiKey.trimmed() + "\r\n";
    }
    const std::wstring wHeaders = headers.toStdWString();

    LPVOID bodyPtr = jsonBody.isEmpty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(jsonBody.constData());
    const DWORD bodyLen = static_cast<DWORD>(jsonBody.size());
    BOOL sent = WinHttpSendRequest(hRequest,
                                   wHeaders.c_str(), static_cast<DWORD>(wHeaders.size()),
                                   bodyPtr, bodyLen, bodyLen, 0);
    if (!sent) {
        res.error = QString("WinHttpSendRequest failed (err=%1) — 请检查网络/代理或中转站地址").arg(GetLastError());
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return res;
    }

    if (!WinHttpReceiveResponse(hRequest, nullptr)) {
        res.error = QString("WinHttpReceiveResponse failed (err=%1)").arg(GetLastError());
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return res;
    }

    DWORD statusCode = 0;
    DWORD statusSize = sizeof(statusCode);
    WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX);
    res.httpStatus = static_cast<int>(statusCode);

    QByteArray outBuf;
    for (;;) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(hRequest, &avail) || avail == 0) break;
        QByteArray chunk(static_cast<int>(avail), '\0');
        DWORD readBytes = 0;
        if (!WinHttpReadData(hRequest, chunk.data(), avail, &readBytes) || readBytes == 0) break;
        outBuf.append(chunk.constData(), static_cast<int>(readBytes));
    }

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);

    res.transportOk = true;
    res.body = outBuf;
    res.latencyMs = static_cast<int>(timer.elapsed());
    return res;
}
#else
HttpRawResult winHttpRequestJson(const QString&, const QString&, const QString&, const QByteArray&, int)
{
    HttpRawResult res;
    res.error = "WinHTTP is only supported on Windows.";
    return res;
}
#endif

HttpRawResult winHttpPostJson(const QString& urlStr, const QString& apiKey, const QByteArray& jsonBody, int timeoutMs)
{
    return winHttpRequestJson("POST", urlStr, apiKey, jsonBody, timeoutMs);
}

#ifdef _WIN32
HttpRawResult winHttpPostSseStream(const QString& urlStr,
                                   const QString& apiKey,
                                   const QByteArray& jsonBody,
                                   int timeoutMs,
                                   const std::function<void(const QString& eventName, const QByteArray& dataPayload)>& onSseEvent,
                                   bool* wasSseOut,
                                   std::atomic<bool>* cancelFlag = nullptr)
{
    HttpRawResult res;
    if (wasSseOut) *wasSseOut = false;
    QElapsedTimer timer;
    timer.start();

    const QUrl url(urlStr);
    if (!url.isValid() || url.host().isEmpty()) {
        res.error = QString::fromUtf8("无效的 API URL: %1").arg(urlStr);
        return res;
    }

    const bool useTls = (url.scheme().compare("https", Qt::CaseInsensitive) == 0);
    const int port = (url.port() > 0) ? url.port() : (useTls ? INTERNET_DEFAULT_HTTPS_PORT : INTERNET_DEFAULT_HTTP_PORT);
    QString path = url.path();
    if (path.isEmpty()) path = "/";
    if (url.hasQuery()) path += "?" + url.query();

    const std::wstring wHost = url.host().toStdWString();
    const std::wstring wPath = path.toStdWString();

    HINTERNET hSession = WinHttpOpen(L"MxSim.Motion/1.0",
                                     WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                     WINHTTP_NO_PROXY_NAME,
                                     WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) {
        res.error = QString("WinHttpOpen failed (err=%1)").arg(GetLastError());
        return res;
    }

    const int effTimeout = std::max(30000, timeoutMs);
    WinHttpSetTimeouts(hSession, std::min(15000, effTimeout), std::min(15000, effTimeout), effTimeout, effTimeout);

    HINTERNET hConnect = WinHttpConnect(hSession, wHost.c_str(), static_cast<INTERNET_PORT>(port), 0);
    if (!hConnect) {
        res.error = QString("WinHttpConnect failed for %1 (err=%2)").arg(url.host()).arg(GetLastError());
        WinHttpCloseHandle(hSession);
        return res;
    }

    const DWORD flags = useTls ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"POST", wPath.c_str(), nullptr,
                                            WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!hRequest) {
        res.error = QString("WinHttpOpenRequest failed (err=%1)").arg(GetLastError());
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return res;
    }

    QString headers = "Accept: text/event-stream, application/json\r\nContent-Type: application/json\r\nCache-Control: no-cache\r\n";
    if (!apiKey.trimmed().isEmpty()) {
        headers += "Authorization: Bearer " + apiKey.trimmed() + "\r\n";
    }
    const std::wstring wHeaders = headers.toStdWString();

    LPVOID bodyPtr = jsonBody.isEmpty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(jsonBody.constData());
    const DWORD bodyLen = static_cast<DWORD>(jsonBody.size());
    if (!WinHttpSendRequest(hRequest,
                            wHeaders.c_str(), static_cast<DWORD>(wHeaders.size()),
                            bodyPtr, bodyLen, bodyLen, 0)) {
        res.error = QString("WinHttpSendRequest failed (err=%1) — 请检查网络/代理或中转站地址").arg(GetLastError());
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return res;
    }

    if (!WinHttpReceiveResponse(hRequest, nullptr)) {
        res.error = QString("WinHttpReceiveResponse failed (err=%1)").arg(GetLastError());
        WinHttpCloseHandle(hRequest);
        WinHttpCloseHandle(hConnect);
        WinHttpCloseHandle(hSession);
        return res;
    }

    DWORD statusCode = 0;
    DWORD statusSize = sizeof(statusCode);
    WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX);
    res.httpStatus = static_cast<int>(statusCode);

    DWORD ctBytes = 0;
    WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_CONTENT_TYPE, WINHTTP_HEADER_NAME_BY_INDEX,
                        WINHTTP_NO_OUTPUT_BUFFER, &ctBytes, WINHTTP_NO_HEADER_INDEX);
    if (ctBytes > 0) {
        std::wstring ctBuf(ctBytes / sizeof(wchar_t) + 1, L'\0');
        if (WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_CONTENT_TYPE, WINHTTP_HEADER_NAME_BY_INDEX,
                                &ctBuf[0], &ctBytes, WINHTTP_NO_HEADER_INDEX)) {
            res.contentType = QString::fromWCharArray(ctBuf.c_str()).trimmed();
        }
    }

    const bool headerSaysSse = res.contentType.contains("text/event-stream", Qt::CaseInsensitive);
    const bool okHttp = (res.httpStatus >= 200 && res.httpStatus < 300);
    bool decidedMode = headerSaysSse || !okHttp;
    bool isSse = okHttp && headerSaysSse;

    QByteArray lineBuf;
    QByteArray rawFallback;
    QString currentEvent;
    QByteArray currentData;

    auto dispatchBufferedEvent = [&]() {
        if (currentData.isEmpty()) {
            currentEvent.clear();
            return;
        }
        if (onSseEvent) onSseEvent(currentEvent, currentData);
        currentEvent.clear();
        currentData.clear();
    };

    auto processSseLine = [&](QByteArray line) {
        if (line.endsWith('\r')) line.chop(1);
        if (line.isEmpty()) {
            dispatchBufferedEvent();
            return;
        }
        if (line.startsWith(':')) return; // SSE comment / keepalive
        if (line.startsWith("event:")) {
            currentEvent = QString::fromUtf8(line.mid(6).trimmed());
            return;
        }
        if (line.startsWith("data:")) {
            QByteArray payload = line.mid(5);
            if (payload.startsWith(' ')) payload.remove(0, 1);
            if (!currentData.isEmpty()) currentData.append('\n');
            currentData.append(payload);
            return;
        }
    };

    bool cancelled = false;
    for (;;) {
        if (cancelFlag && cancelFlag->load()) { cancelled = true; break; }
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(hRequest, &avail) || avail == 0) break;
        if (cancelFlag && cancelFlag->load()) { cancelled = true; break; }
        const DWORD toRead = std::min<DWORD>(avail, 4096);
        QByteArray chunk(static_cast<int>(toRead), '\0');
        DWORD readBytes = 0;
        if (!WinHttpReadData(hRequest, chunk.data(), toRead, &readBytes) || readBytes == 0) break;
        chunk.truncate(static_cast<int>(readBytes));

        if (!decidedMode) {
            rawFallback.append(chunk);
            const QByteArray trimmed = rawFallback.trimmed();
            if (trimmed.isEmpty()) continue;
            if (trimmed.startsWith("data:") || trimmed.startsWith("event:") || trimmed.startsWith(":")) {
                isSse = true;
                decidedMode = true;
                lineBuf.append(rawFallback);
                rawFallback.clear();
            } else if (trimmed.startsWith('{') || trimmed.startsWith('[')) {
                isSse = false;
                decidedMode = true;
                continue;
            } else {
                continue;
            }
        } else if (!isSse) {
            rawFallback.append(chunk);
            continue;
        } else {
            lineBuf.append(chunk);
        }

        // Drain complete lines immediately for live token streaming
        int nl = -1;
        while ((nl = lineBuf.indexOf('\n')) >= 0) {
            const QByteArray line = lineBuf.left(nl);
            lineBuf.remove(0, nl + 1);
            processSseLine(line);
        }
    }

    if (isSse) {
        if (!lineBuf.isEmpty()) processSseLine(lineBuf);
        dispatchBufferedEvent();
    } else {
        res.body = rawFallback;
    }

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);

    if (wasSseOut) *wasSseOut = isSse;
    if (cancelled) {
        res.transportOk = false;
        res.error = QString::fromUtf8("已由用户中止当前推理。");
        res.latencyMs = static_cast<int>(timer.elapsed());
        return res;
    }
    res.transportOk = true;
    res.latencyMs = static_cast<int>(timer.elapsed());
    return res;
}
#else
HttpRawResult winHttpPostSseStream(const QString&, const QString&, const QByteArray&, int,
                                   const std::function<void(const QString&, const QByteArray&)>&, bool* wasSseOut,
                                   std::atomic<bool>* = nullptr)
{
    if (wasSseOut) *wasSseOut = false;
    HttpRawResult res;
    res.error = "WinHTTP is only supported on Windows.";
    return res;
}
#endif

void splitInlineThinkTags(QString& content, QString& reasoningOut)
{
    const int s = content.indexOf("<think>", 0, Qt::CaseInsensitive);
    const int e = content.indexOf("</think>", (s >= 0 ? s + 7 : 0), Qt::CaseInsensitive);
    if (s >= 0 && e > s) {
        const QString th = content.mid(s + 7, e - (s + 7)).trimmed();
        if (!th.isEmpty()) {
            if (!reasoningOut.isEmpty()) reasoningOut += "\n";
            reasoningOut += th;
        }
        content = (content.left(s) + content.mid(e + 8)).trimmed();
    }
}

QString extractApiErrorMessage(const QByteArray& body, int status)
{
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(body, &pe);
    if (pe.error == QJsonParseError::NoError && doc.isObject()) {
        const QJsonObject root = doc.object();
        if (root.contains("error") && root["error"].isObject()) {
            const QString msg = root["error"].toObject()["message"].toString();
            if (!msg.isEmpty()) return QString("HTTP %1: %2").arg(status).arg(msg);
        }
        if (root.contains("message") && root["message"].isString()) {
            return QString("HTTP %1: %2").arg(status).arg(root["message"].toString());
        }
    }
    return QString("HTTP %1: %2").arg(status).arg(QString::fromUtf8(body.left(280)));
}

QJsonObject parseArgumentsObject(const QString& rawArgs)
{
    if (rawArgs.trimmed().isEmpty()) return QJsonObject();
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(rawArgs.toUtf8(), &pe);
    if (pe.error == QJsonParseError::NoError && doc.isObject()) return doc.object();
    return QJsonObject();
}

void parseChatCompletionsJsonBody(const QByteArray& body, LlmChatResponse& out, const LlmStreamCallbacks& streamCb)
{
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(body, &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        out.error = QString::fromUtf8("响应非有效 JSON: %1").arg(QString::fromUtf8(body.left(240)));
        return;
    }
    const QJsonObject root = doc.object();
    const QJsonArray choices = root["choices"].toArray();
    if (choices.isEmpty()) {
        out.error = QString::fromUtf8("返回内容中未包含 choices 字段");
        return;
    }
    const QJsonObject msg = choices.first().toObject()["message"].toObject();
    out.content = msg["content"].toString();
    if (msg.contains("reasoning_content") && msg["reasoning_content"].isString()) {
        out.reasoning = msg["reasoning_content"].toString().trimmed();
    } else if (msg.contains("reasoning") && msg["reasoning"].isString()) {
        out.reasoning = msg["reasoning"].toString().trimmed();
    }
    splitInlineThinkTags(out.content, out.reasoning);
    if (!out.reasoning.isEmpty() && streamCb.onReasoningDelta) streamCb.onReasoningDelta(out.reasoning);
    if (!out.content.isEmpty() && streamCb.onContentDelta) streamCb.onContentDelta(out.content);

    const QJsonArray tcs = msg["tool_calls"].toArray();
    for (const QJsonValue& v : tcs) {
        const QJsonObject tco = v.toObject();
        const QJsonObject fn = tco["function"].toObject();
        LlmToolCall tc;
        tc.id = tco["id"].toString();
        tc.name = fn["name"].toString();
        tc.rawArguments = fn["arguments"].toString();
        tc.arguments = parseArgumentsObject(tc.rawArguments);
        if (!tc.name.isEmpty()) {
            if (streamCb.onToolCallStart) streamCb.onToolCallStart(tc.name);
            out.toolCalls.push_back(tc);
        }
    }
    out.ok = true;
}

LlmChatResponse callChatCompletions(const LlmProviderConfig& cfg,
                                    const QJsonArray& messages,
                                    const QJsonArray& tools,
                                    const LlmStreamCallbacks& streamCb)
{
    LlmChatResponse out;
    out.endpointUsed = LlmClient::buildEndpointUrl(cfg.baseUrl, "/v1/chat/completions");

    const bool useStream = streamCb.hasAny();
    QJsonObject payload;
    payload["model"] = cfg.model.trimmed();
    payload["messages"] = messages;
    payload["temperature"] = cfg.temperature;
    payload["max_tokens"] = cfg.maxTokens;
    payload["stream"] = useStream;
    if (!tools.isEmpty()) {
        payload["tools"] = tools;
        payload["tool_choice"] = "auto";
    }

    const QByteArray reqBytes = QJsonDocument(payload).toJson(QJsonDocument::Compact);

    if (!useStream) {
        const HttpRawResult raw = winHttpPostJson(out.endpointUsed, cfg.apiKey, reqBytes, cfg.timeoutMs);
        out.httpStatus = raw.httpStatus;
        out.latencyMs = raw.latencyMs;
        if (!raw.transportOk) { out.error = raw.error; return out; }
        if (raw.httpStatus < 200 || raw.httpStatus >= 300) {
            out.error = extractApiErrorMessage(raw.body, raw.httpStatus);
            return out;
        }
        parseChatCompletionsJsonBody(raw.body, out, streamCb);
        return out;
    }

    ThinkStreamSplitter thinkSplit;
    QMap<int, LlmToolCall> partialTools;
    QSet<int> announcedTools;
    bool sawAnyChunk = false;
    QString sseError;

    auto emitReason = [&](const QString& d) {
        if (d.isEmpty()) return;
        out.reasoning += d;
        if (streamCb.onReasoningDelta) streamCb.onReasoningDelta(d);
    };
    auto emitContent = [&](const QString& d) {
        if (d.isEmpty()) return;
        out.content += d;
        if (streamCb.onContentDelta) streamCb.onContentDelta(d);
    };

    bool wasSse = false;
    const HttpRawResult raw = winHttpPostSseStream(
        out.endpointUsed, cfg.apiKey, reqBytes, cfg.timeoutMs,
        [&](const QString&, const QByteArray& dataPayload) {
            const QByteArray trimmed = dataPayload.trimmed();
            if (trimmed.isEmpty() || trimmed == "[DONE]") return;
            QJsonParseError pe;
            const QJsonDocument doc = QJsonDocument::fromJson(trimmed, &pe);
            if (pe.error != QJsonParseError::NoError || !doc.isObject()) return;
            const QJsonObject root = doc.object();
            if (root.contains("error") && root["error"].isObject()) {
                const QString m = root["error"].toObject()["message"].toString();
                if (!m.isEmpty()) sseError = m;
                return;
            }
            const QJsonArray choices = root["choices"].toArray();
            if (choices.isEmpty()) return;
            sawAnyChunk = true;
            const QJsonObject delta = choices.first().toObject()["delta"].toObject();

            const QString rDelta = delta.contains("reasoning_content")
                ? delta["reasoning_content"].toString()
                : delta["reasoning"].toString();
            if (!rDelta.isEmpty()) emitReason(rDelta);

            const QString cDelta = delta["content"].toString();
            if (!cDelta.isEmpty()) thinkSplit.feed(cDelta, emitReason, emitContent);

            const QJsonArray tcs = delta["tool_calls"].toArray();
            for (const QJsonValue& tv : tcs) {
                const QJsonObject tco = tv.toObject();
                const int idx = tco["index"].toInt(0);
                LlmToolCall& slot = partialTools[idx];
                if (tco.contains("id") && !tco["id"].toString().isEmpty()) slot.id = tco["id"].toString();
                const QJsonObject fn = tco["function"].toObject();
                if (fn.contains("name") && !fn["name"].toString().isEmpty()) {
                    slot.name += fn["name"].toString();
                    if (!announcedTools.contains(idx)) {
                        announcedTools.insert(idx);
                        if (streamCb.onToolCallStart) streamCb.onToolCallStart(slot.name);
                    }
                }
                if (fn.contains("arguments")) slot.rawArguments += fn["arguments"].toString();
            }
        },
        &wasSse,
        streamCb.cancelFlag);

    thinkSplit.flush(emitReason, emitContent);

    out.httpStatus = raw.httpStatus;
    out.latencyMs = raw.latencyMs;
    if (!raw.transportOk) { out.error = raw.error; return out; }
    if (raw.httpStatus < 200 || raw.httpStatus >= 300) {
        out.error = extractApiErrorMessage(raw.body, raw.httpStatus);
        return out;
    }
    if (!wasSse && !raw.body.isEmpty()) {
        parseChatCompletionsJsonBody(raw.body, out, streamCb);
        return out;
    }
    if (!sseError.isEmpty()) {
        out.error = sseError;
        return out;
    }
    for (auto it = partialTools.begin(); it != partialTools.end(); ++it) {
        LlmToolCall tc = it.value();
        tc.arguments = parseArgumentsObject(tc.rawArguments);
        if (!tc.name.isEmpty()) out.toolCalls.push_back(tc);
    }
    if (!sawAnyChunk && out.content.isEmpty() && out.toolCalls.isEmpty()) {
        out.error = QString::fromUtf8("流式响应结束但未收到有效数据块");
        return out;
    }
    out.reasoning = out.reasoning.trimmed();
    out.ok = true;
    return out;
}

void parseResponsesJsonObject(const QJsonObject& root, LlmChatResponse& out, const LlmStreamCallbacks& streamCb, bool emitCallbacks)
{
    QString combinedText = root["output_text"].toString();
    QString reasoningText;
    for (const QJsonValue& iv : root["output"].toArray()) {
        const QJsonObject item = iv.toObject();
        const QString type = item["type"].toString();
        if (type == "reasoning") {
            for (const QJsonValue& sv : item["summary"].toArray()) {
                const QString st = sv.toObject()["text"].toString().trimmed();
                if (!st.isEmpty()) {
                    if (!reasoningText.isEmpty()) reasoningText += "\n";
                    reasoningText += st;
                }
            }
            for (const QJsonValue& cv : item["content"].toArray()) {
                const QString ct = cv.toObject()["text"].toString().trimmed();
                if (!ct.isEmpty()) {
                    if (!reasoningText.isEmpty()) reasoningText += "\n";
                    reasoningText += ct;
                }
            }
        } else if (type == "function_call") {
            LlmToolCall tc;
            tc.id = item["call_id"].toString();
            if (tc.id.isEmpty()) tc.id = item["id"].toString();
            tc.name = item["name"].toString();
            tc.rawArguments = item["arguments"].toString();
            tc.arguments = parseArgumentsObject(tc.rawArguments);
            if (!tc.name.isEmpty()) {
                if (emitCallbacks && streamCb.onToolCallStart) streamCb.onToolCallStart(tc.name);
                out.toolCalls.push_back(tc);
            }
        } else if (type == "message" && combinedText.isEmpty()) {
            for (const QJsonValue& cv : item["content"].toArray()) {
                const QJsonObject co = cv.toObject();
                if (co["type"].toString() == "output_text" || co.contains("text")) {
                    if (!combinedText.isEmpty()) combinedText += "\n";
                    combinedText += co["text"].toString();
                }
            }
        }
    }
    out.content = combinedText;
    out.reasoning = reasoningText.trimmed();
    splitInlineThinkTags(out.content, out.reasoning);
    if (emitCallbacks) {
        if (!out.reasoning.isEmpty() && streamCb.onReasoningDelta) streamCb.onReasoningDelta(out.reasoning);
        if (!out.content.isEmpty() && streamCb.onContentDelta) streamCb.onContentDelta(out.content);
    }
    out.ok = true;
}

LlmChatResponse callResponsesApi(const LlmProviderConfig& cfg,
                                 const QJsonArray& messages,
                                 const QJsonArray& tools,
                                 const LlmStreamCallbacks& streamCb)
{
    LlmChatResponse out;
    out.endpointUsed = LlmClient::buildEndpointUrl(cfg.baseUrl, "/v1/responses");

    // Convert Chat Completions message history into OpenAI Responses API input items
    QString instructions;
    QJsonArray inputItems;
    for (const QJsonValue& v : messages) {
        const QJsonObject m = v.toObject();
        const QString role = m["role"].toString();
        if (role == "system") {
            if (!instructions.isEmpty()) instructions += "\n";
            instructions += m["content"].toString();
        } else if (role == "tool") {
            QJsonObject item;
            item["type"] = "function_call_output";
            item["call_id"] = m["tool_call_id"].toString();
            item["output"] = m["content"].toString();
            inputItems.push_back(item);
        } else if (role == "assistant" && m.contains("tool_calls")) {
            const QString txt = m["content"].toString();
            if (!txt.isEmpty()) {
                QJsonObject msgItem;
                msgItem["role"] = "assistant";
                msgItem["content"] = txt;
                inputItems.push_back(msgItem);
            }
            for (const QJsonValue& tcv : m["tool_calls"].toArray()) {
                const QJsonObject tco = tcv.toObject();
                const QJsonObject fn = tco["function"].toObject();
                QJsonObject fc;
                fc["type"] = "function_call";
                fc["call_id"] = tco["id"].toString();
                fc["name"] = fn["name"].toString();
                fc["arguments"] = fn["arguments"].toString();
                inputItems.push_back(fc);
            }
        } else {
            QJsonObject msgItem;
            msgItem["role"] = role;
            msgItem["content"] = m["content"].toString();
            inputItems.push_back(msgItem);
        }
    }

    const bool useStream = streamCb.hasAny();
    QJsonObject payload;
    payload["model"] = cfg.model.trimmed();
    if (!instructions.isEmpty()) payload["instructions"] = instructions;
    payload["input"] = inputItems;
    payload["max_output_tokens"] = cfg.maxTokens;
    payload["stream"] = useStream;

    if (!tools.isEmpty()) {
        QJsonArray respTools;
        for (const QJsonValue& tv : tools) {
            const QJsonObject fn = tv.toObject()["function"].toObject();
            QJsonObject rt;
            rt["type"] = "function";
            rt["name"] = fn["name"].toString();
            rt["description"] = fn["description"].toString();
            rt["parameters"] = fn["parameters"].toObject();
            respTools.push_back(rt);
        }
        payload["tools"] = respTools;
    }

    const QByteArray reqBytes = QJsonDocument(payload).toJson(QJsonDocument::Compact);

    if (!useStream) {
        const HttpRawResult raw = winHttpPostJson(out.endpointUsed, cfg.apiKey, reqBytes, cfg.timeoutMs);
        out.httpStatus = raw.httpStatus;
        out.latencyMs = raw.latencyMs;
        if (!raw.transportOk) { out.error = raw.error; return out; }
        if (raw.httpStatus < 200 || raw.httpStatus >= 300) {
            out.error = extractApiErrorMessage(raw.body, raw.httpStatus);
            return out;
        }
        QJsonParseError pe;
        const QJsonDocument doc = QJsonDocument::fromJson(raw.body, &pe);
        if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
            out.error = QString::fromUtf8("Responses API 返回非有效 JSON: %1").arg(QString::fromUtf8(raw.body.left(240)));
            return out;
        }
        parseResponsesJsonObject(doc.object(), out, streamCb, false);
        return out;
    }

    ThinkStreamSplitter thinkSplit;
    QMap<int, LlmToolCall> partialTools;
    QMap<QString, int> itemIdToIndex;
    QSet<int> announcedTools;
    bool sawAnyEvent = false;
    QString sseError;
    QJsonObject completedRespObj;

    auto emitReason = [&](const QString& d) {
        if (d.isEmpty()) return;
        out.reasoning += d;
        if (streamCb.onReasoningDelta) streamCb.onReasoningDelta(d);
    };
    auto emitContent = [&](const QString& d) {
        if (d.isEmpty()) return;
        out.content += d;
        if (streamCb.onContentDelta) streamCb.onContentDelta(d);
    };

    bool wasSse = false;
    const HttpRawResult raw = winHttpPostSseStream(
        out.endpointUsed, cfg.apiKey, reqBytes, cfg.timeoutMs,
        [&](const QString& evName, const QByteArray& dataPayload) {
            const QByteArray trimmed = dataPayload.trimmed();
            if (trimmed.isEmpty() || trimmed == "[DONE]") return;
            QJsonParseError pe;
            const QJsonDocument doc = QJsonDocument::fromJson(trimmed, &pe);
            if (pe.error != QJsonParseError::NoError || !doc.isObject()) return;
            const QJsonObject root = doc.object();
            const QString type = root["type"].toString(evName);
            sawAnyEvent = true;

            if (type == "error" || type == "response.failed") {
                QString m = root["error"].toObject()["message"].toString();
                if (m.isEmpty()) m = root["response"].toObject()["error"].toObject()["message"].toString();
                if (m.isEmpty()) m = root["message"].toString();
                if (!m.isEmpty()) sseError = m;
                return;
            }
            if (type == "response.reasoning_summary_text.delta" ||
                type == "response.reasoning_text.delta" ||
                type == "response.reasoning.delta") {
                const QString d = root["delta"].toString();
                if (!d.isEmpty()) emitReason(d);
                return;
            }
            if (type == "response.output_text.delta") {
                const QString d = root["delta"].toString();
                if (!d.isEmpty()) thinkSplit.feed(d, emitReason, emitContent);
                return;
            }
            if (type == "response.output_item.added" || type == "response.output_item.done") {
                const int outIdx = root["output_index"].toInt(partialTools.size());
                const QJsonObject item = root["item"].toObject();
                if (item["type"].toString() == "function_call") {
                    LlmToolCall& slot = partialTools[outIdx];
                    const QString itemId = item["id"].toString();
                    if (!itemId.isEmpty()) itemIdToIndex[itemId] = outIdx;
                    if (!item["call_id"].toString().isEmpty()) slot.id = item["call_id"].toString();
                    else if (slot.id.isEmpty()) slot.id = itemId;
                    if (!item["name"].toString().isEmpty()) {
                        slot.name = item["name"].toString();
                        if (!announcedTools.contains(outIdx)) {
                            announcedTools.insert(outIdx);
                            if (streamCb.onToolCallStart) streamCb.onToolCallStart(slot.name);
                        }
                    }
                    if (type == "response.output_item.done" && !item["arguments"].toString().isEmpty()) {
                        slot.rawArguments = item["arguments"].toString();
                    }
                }
                return;
            }
            if (type == "response.function_call_arguments.delta") {
                int outIdx = root.contains("output_index") ? root["output_index"].toInt(-1) : -1;
                if (outIdx < 0 && root.contains("item_id")) outIdx = itemIdToIndex.value(root["item_id"].toString(), -1);
                if (outIdx < 0) outIdx = partialTools.isEmpty() ? 0 : partialTools.lastKey();
                partialTools[outIdx].rawArguments += root["delta"].toString();
                return;
            }
            if (type == "response.function_call_arguments.done") {
                int outIdx = root.contains("output_index") ? root["output_index"].toInt(-1) : -1;
                if (outIdx < 0 && root.contains("item_id")) outIdx = itemIdToIndex.value(root["item_id"].toString(), -1);
                if (outIdx < 0) outIdx = partialTools.isEmpty() ? 0 : partialTools.lastKey();
                if (!root["arguments"].toString().isEmpty()) partialTools[outIdx].rawArguments = root["arguments"].toString();
                if (!root["name"].toString().isEmpty()) partialTools[outIdx].name = root["name"].toString();
                return;
            }
            if (type == "response.completed" || type == "response.done") {
                if (root["response"].isObject()) completedRespObj = root["response"].toObject();
                return;
            }
        },
        &wasSse,
        streamCb.cancelFlag);

    thinkSplit.flush(emitReason, emitContent);

    out.httpStatus = raw.httpStatus;
    out.latencyMs = raw.latencyMs;
    if (!raw.transportOk) { out.error = raw.error; return out; }
    if (raw.httpStatus < 200 || raw.httpStatus >= 300) {
        out.error = extractApiErrorMessage(raw.body, raw.httpStatus);
        return out;
    }
    if (!wasSse && !raw.body.isEmpty()) {
        QJsonParseError pe;
        const QJsonDocument doc = QJsonDocument::fromJson(raw.body, &pe);
        if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
            out.error = QString::fromUtf8("Responses API 返回非有效 JSON: %1").arg(QString::fromUtf8(raw.body.left(240)));
            return out;
        }
        parseResponsesJsonObject(doc.object(), out, streamCb, true);
        return out;
    }
    if (!sseError.isEmpty()) {
        out.error = sseError;
        return out;
    }
    for (auto it = partialTools.begin(); it != partialTools.end(); ++it) {
        LlmToolCall tc = it.value();
        tc.arguments = parseArgumentsObject(tc.rawArguments);
        if (!tc.name.isEmpty()) out.toolCalls.push_back(tc);
    }
    // Backfill from response.completed if relay didn't emit granular deltas
    if (!completedRespObj.isEmpty() && out.content.isEmpty() && out.toolCalls.isEmpty()) {
        LlmChatResponse back;
        parseResponsesJsonObject(completedRespObj, back, streamCb, true);
        if (back.ok) {
            if (out.reasoning.isEmpty()) out.reasoning = back.reasoning;
            out.content = back.content;
            out.toolCalls = back.toolCalls;
        }
    }
    if (!sawAnyEvent && out.content.isEmpty() && out.toolCalls.isEmpty()) {
        out.error = QString::fromUtf8("Responses 流式响应结束但未收到有效事件");
        return out;
    }
    out.reasoning = out.reasoning.trimmed();
    out.ok = true;
    return out;
}

} // namespace

QString LlmProviderConfig::maskedApiKey() const
{
    const QString k = apiKey.trimmed();
    if (k.isEmpty()) return QString();
    if (k.size() <= 8) return QString(k.size(), '*');
    return k.left(4) + QString(12, '*') + k.right(4);
}

QJsonObject LlmProviderConfig::toJson(bool maskKey) const
{
    QJsonObject o;
    o["providerName"] = providerName;
    o["baseUrl"]      = baseUrl;
    o["apiKey"]       = maskKey ? maskedApiKey() : apiKey;
    o["model"]        = model;
    o["apiMode"]      = apiMode;
    o["temperature"]  = temperature;
    o["maxTokens"]    = maxTokens;
    o["timeoutMs"]    = timeoutMs;
    o["systemPrompt"] = systemPrompt;
    return o;
}

LlmProviderConfig LlmProviderConfig::fromJson(const QJsonObject& obj)
{
    LlmProviderConfig c;
    if (obj.contains("providerName")) c.providerName = obj["providerName"].toString(c.providerName);
    if (obj.contains("baseUrl"))      c.baseUrl      = obj["baseUrl"].toString(c.baseUrl);
    if (obj.contains("apiKey"))       c.apiKey       = obj["apiKey"].toString();
    if (obj.contains("model"))        c.model        = obj["model"].toString(c.model);
    if (obj.contains("apiMode"))      c.apiMode      = obj["apiMode"].toString(c.apiMode);
    if (obj.contains("temperature"))  c.temperature  = obj["temperature"].toDouble(c.temperature);
    if (obj.contains("maxTokens"))    c.maxTokens    = obj["maxTokens"].toInt(c.maxTokens);
    if (obj.contains("timeoutMs"))    c.timeoutMs    = obj["timeoutMs"].toInt(c.timeoutMs);
    if (obj.contains("systemPrompt")) c.systemPrompt = obj["systemPrompt"].toString();
    if (c.systemPrompt.trimmed().isEmpty()) c.systemPrompt = defaultEngineeringSystemPrompt();
    return c;
}

QString LlmConfigStore::configFilePath()
{
    QString base = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
    if (base.isEmpty()) base = QDir::homePath();
    return QDir::cleanPath(base + "/MxSim/MxSimMotion/llm_config.json");
}

LlmProviderConfig LlmConfigStore::load()
{
    LlmProviderConfig cfg;
    cfg.systemPrompt = defaultEngineeringSystemPrompt();

    QFile f(configFilePath());
    if (!f.exists()) {
        // 兼容迁移：若本机尚未创建 MxSimMotion 专属配置，则平滑读取同套件旧配置免重填 API Key
        QString base = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
        if (base.isEmpty()) base = QDir::homePath();
        const QString legacyPath = QDir::cleanPath(base + "/MxSim/MxSimPipe/llm_config.json");
        if (QFileInfo::exists(legacyPath)) {
            f.setFileName(legacyPath);
        }
    }
    if (f.open(QIODevice::ReadOnly)) {
        const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
        if (doc.isObject()) cfg = LlmProviderConfig::fromJson(doc.object());
    }

    // Optional environment-variable overrides (useful for headless CLI automation)
    const QString envUrl   = qEnvironmentVariable("MXSIM_LLM_BASE_URL", qEnvironmentVariable("OPENAI_BASE_URL"));
    const QString envKey   = qEnvironmentVariable("MXSIM_LLM_API_KEY",  qEnvironmentVariable("OPENAI_API_KEY"));
    const QString envModel = qEnvironmentVariable("MXSIM_LLM_MODEL");
    if (cfg.apiKey.trimmed().isEmpty() && !envKey.trimmed().isEmpty()) cfg.apiKey = envKey.trimmed();
    if (!envUrl.trimmed().isEmpty() && cfg.apiKey == envKey.trimmed()) cfg.baseUrl = envUrl.trimmed();
    if (!envModel.trimmed().isEmpty()) cfg.model = envModel.trimmed();
    return cfg;
}

bool LlmConfigStore::save(const LlmProviderConfig& cfg, QString* errorOut)
{
    const QString path = configFilePath();
    QDir().mkpath(QFileInfo(path).absolutePath());
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        if (errorOut) *errorOut = QString::fromUtf8("无法写入大模型配置文件: %1").arg(path);
        return false;
    }
    f.write(QJsonDocument(cfg.toJson(false)).toJson(QJsonDocument::Indented));
    return true;
}

QString LlmClient::buildEndpointUrl(const QString& baseUrl, const QString& endpointSuffix)
{
    QString u = baseUrl.trimmed();
    while (u.endsWith('/')) u.chop(1);
    if (u.isEmpty()) return endpointSuffix;

    // Strip any pasted chat/responses endpoint suffix when targeting a different path (like /v1/models)
    if (endpointSuffix.endsWith("/models", Qt::CaseInsensitive)) {
        if (u.endsWith("/chat/completions", Qt::CaseInsensitive)) u.chop(17);
        else if (u.endsWith("/responses", Qt::CaseInsensitive)) u.chop(10);
        while (u.endsWith('/')) u.chop(1);
    } else if (u.endsWith("/chat/completions", Qt::CaseInsensitive) || u.endsWith("/responses", Qt::CaseInsensitive)) {
        return u;
    }

    QString suf = endpointSuffix;
    if (u.endsWith("/v1", Qt::CaseInsensitive) && suf.startsWith("/v1/", Qt::CaseInsensitive)) {
        suf = suf.mid(3); // avoid /v1/v1/...
    }
    return u + suf;
}

bool LlmClient::fetchModels(const LlmProviderConfig& cfg,
                            QStringList& outModels,
                            QString* endpointUsedOut,
                            int* latencyMsOut,
                            QString* errorOut)
{
    outModels.clear();
    if (cfg.baseUrl.trimmed().isEmpty()) {
        if (errorOut) *errorOut = QString::fromUtf8("请先填写 API 端点 (Base URL)。");
        return false;
    }

    const QString url = buildEndpointUrl(cfg.baseUrl, "/v1/models");
    if (endpointUsedOut) *endpointUsedOut = url;

    const HttpRawResult raw = winHttpRequestJson("GET", url, cfg.apiKey, QByteArray(),
                                                 std::min(cfg.timeoutMs, 20000));
    if (latencyMsOut) *latencyMsOut = raw.latencyMs;
    if (!raw.transportOk) {
        if (errorOut) *errorOut = raw.error;
        return false;
    }
    if (raw.httpStatus < 200 || raw.httpStatus >= 300) {
        if (errorOut) *errorOut = extractApiErrorMessage(raw.body, raw.httpStatus);
        return false;
    }

    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(raw.body, &pe);
    if (pe.error != QJsonParseError::NoError) {
        if (errorOut) *errorOut = QString::fromUtf8("模型列表响应非有效 JSON: %1").arg(QString::fromUtf8(raw.body.left(200)));
        return false;
    }

    QSet<QString> seen;
    auto collectArr = [&](const QJsonArray& arr) {
        for (const QJsonValue& v : arr) {
            QString id;
            if (v.isString()) id = v.toString().trimmed();
            else if (v.isObject()) {
                const QJsonObject o = v.toObject();
                id = o["id"].toString().trimmed();
                if (id.isEmpty()) id = o["name"].toString().trimmed();
            }
            if (!id.isEmpty() && !seen.contains(id)) {
                seen.insert(id);
                outModels.push_back(id);
            }
        }
    };

    if (doc.isArray()) {
        collectArr(doc.array());
    } else if (doc.isObject()) {
        const QJsonObject root = doc.object();
        if (root["data"].isArray()) collectArr(root["data"].toArray());
        else if (root["models"].isArray()) collectArr(root["models"].toArray());
    }

    std::sort(outModels.begin(), outModels.end(), [](const QString& a, const QString& b) {
        return a.compare(b, Qt::CaseInsensitive) < 0;
    });

    if (outModels.isEmpty()) {
        if (errorOut) *errorOut = QString::fromUtf8("中转站返回成功但模型列表为空。");
        return false;
    }
    return true;
}

bool LlmClient::testConnection(const LlmProviderConfig& cfg,
                               QString* replyPreviewOut,
                               QString* endpointUsedOut,
                               int* latencyMsOut,
                               QString* errorOut)
{
    QJsonArray msgs;
    QJsonObject u;
    u["role"] = "user";
    u["content"] = "Reply with OK and your model name in one short line.";
    msgs.push_back(u);

    LlmProviderConfig testCfg = cfg;
    testCfg.maxTokens = 64;
    testCfg.timeoutMs = std::min(cfg.timeoutMs, 25000);

    const LlmChatResponse r = chatWithTools(testCfg, msgs, QJsonArray());
    if (endpointUsedOut) *endpointUsedOut = r.endpointUsed;
    if (latencyMsOut) *latencyMsOut = r.latencyMs;
    if (!r.ok) {
        if (errorOut) *errorOut = r.error;
        return false;
    }
    if (replyPreviewOut) *replyPreviewOut = r.content.trimmed();
    return true;
}

LlmChatResponse LlmClient::chatWithTools(const LlmProviderConfig& cfg,
                                         const QJsonArray& messages,
                                         const QJsonArray& tools,
                                         const LlmStreamCallbacks& streamCb)
{
    if (!cfg.isConfigured()) {
        LlmChatResponse r;
        r.error = QString::fromUtf8("大模型尚未配置 API 端点、密钥或模型名称。");
        return r;
    }

    const QString mode = cfg.apiMode.trimmed().toLower();
    if (mode == "responses") {
        return callResponsesApi(cfg, messages, tools, streamCb);
    }
    if (mode == "chat_completions") {
        return callChatCompletions(cfg, messages, tools, streamCb);
    }

    // "auto": prefer /v1/chat/completions; if relay rejects with 400/404/405/422 (typical for Codex Responses-only models), fallback to /v1/responses!
    const bool likelyCodexResponses = cfg.model.contains("codex", Qt::CaseInsensitive)
        || cfg.model.contains("-sol", Qt::CaseInsensitive);
    if (likelyCodexResponses) {
        LlmChatResponse rResp = callResponsesApi(cfg, messages, tools, streamCb);
        if (rResp.ok) return rResp;
        LlmChatResponse rChat = callChatCompletions(cfg, messages, tools, streamCb);
        if (rChat.ok) return rChat;
        // Return the richer error
        rResp.error = QString("Responses API (%1) / Chat API (%2)").arg(rResp.error, rChat.error);
        return rResp;
    }

    LlmChatResponse rChat = callChatCompletions(cfg, messages, tools, streamCb);
    if (rChat.ok) return rChat;
    if (rChat.httpStatus == 400 || rChat.httpStatus == 404 || rChat.httpStatus == 405 || rChat.httpStatus == 422) {
        LlmChatResponse rResp = callResponsesApi(cfg, messages, tools, streamCb);
        if (rResp.ok) return rResp;
        rChat.error = QString("Chat API (%1) / Responses API (%2)").arg(rChat.error, rResp.error);
    }
    return rChat;
}

QJsonObject LlmClient::makeVisionUserMessage(const QString& textPrompt,
                                             const QString& imagePath,
                                             QString* errorOut)
{
    QFile f(imagePath);
    if (!f.open(QIODevice::ReadOnly)) {
        if (errorOut) *errorOut = QString::fromUtf8("无法读取图片文件: %1").arg(imagePath);
        return {};
    }
    const QByteArray raw = f.readAll();
    const QString ext = QFileInfo(imagePath).suffix().toLower();
    const QString mime = (ext == "jpg" || ext == "jpeg") ? "image/jpeg"
                       : (ext == "webp" ? "image/webp" : "image/png");
    const QString dataUri = QString("data:%1;base64,%2").arg(mime, QString::fromLatin1(raw.toBase64()));

    QJsonArray content;
    QJsonObject txtPart;
    txtPart["type"] = "text";
    txtPart["text"] = textPrompt;
    content.push_back(txtPart);

    QJsonObject imgUrl;
    imgUrl["url"] = dataUri;
    QJsonObject imgPart;
    imgPart["type"] = "image_url";
    imgPart["image_url"] = imgUrl;
    content.push_back(imgPart);

    QJsonObject msg;
    msg["role"] = "user";
    msg["content"] = content;
    return msg;
}

bool LlmClient::extractIsoDesignBasis(const LlmProviderConfig& cfg,
                                      const QString& imagePath,
                                      QJsonObject& outSpec,
                                      QString* errorOut)
{
    if (!cfg.isConfigured()) {
        if (errorOut) *errorOut = QString::fromUtf8("未配置支持多模态视觉的大模型端点。");
        return false;
    }
    const QString prompt = QString::fromUtf8(
        "请识别这张工业管道 ISO 单线图或现场照片中的工程设计基准信息，仅返回一个严格 JSON 对象（不要加 markdown 围栏），字段如下：\n"
        "{\"line_number\":\"P-101\",\"dn\":200,\"schedule\":\"SCH40\",\"material\":\"A106 Gr.B\","
        "\"operating_temp_c\":220,\"operating_press_kpa\":1600,\"length_x_mm\":12000,\"length_z_mm\":4000,"
        "\"rack_elevation_mm\":4500,\"notes\":\"关键尺寸与支架观察\"}");
    const QJsonObject uMsg = makeVisionUserMessage(prompt, imagePath, errorOut);
    if (uMsg.isEmpty()) return false;

    QJsonArray msgs;
    QJsonObject sys;
    sys["role"] = "system";
    sys["content"] = QString::fromUtf8("你是工业管道工程图纸识别助手，仅输出标准 JSON。");
    msgs.push_back(sys);
    msgs.push_back(uMsg);

    const LlmChatResponse resp = chatWithTools(cfg, msgs);
    if (!resp.ok) {
        if (errorOut) *errorOut = resp.error;
        return false;
    }
    QString raw = resp.content.trimmed();
    const int s = raw.indexOf('{');
    const int e = raw.lastIndexOf('}');
    if (s >= 0 && e > s) raw = raw.mid(s, e - s + 1);
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(raw.toUtf8(), &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        if (errorOut) *errorOut = QString::fromUtf8("视觉模型返回非标准 JSON：%1").arg(resp.content.left(160));
        return false;
    }
    outSpec = doc.object();
    return true;
}

} // namespace MxMotionExt
