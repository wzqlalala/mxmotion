#include "XiaoMai/MxXiaoMaiLlmClient.h"

#include <QBuffer>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QMap>
#include <QSaveFile>
#include <QSet>
#include <QStandardPaths>
#include <QUrl>
#include <QUuid>
#include <QtGlobal>

#include <algorithm>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>
#else
#include <QEventLoop>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#endif

namespace MxXiaoMai
{
    namespace
    {
        struct HttpRawResult
        {
            bool transportOk = false;
            int httpStatus = 0;
            QString contentType;
            QByteArray body;
            QString error;
            int latencyMs = 0;
        };

        class ThinkStreamSplitter
        {
        public:
            void feed(const QString& delta,
                      const std::function<void(const QString&)>& onReason,
                      const std::function<void(const QString&)>& onContent)
            {
                if (delta.isEmpty())
                    return;
                m_buf += delta;
                for (;;)
                {
                    if (!m_inThink)
                    {
                        const int idx = m_buf.indexOf(QLatin1String("<think>"), 0, Qt::CaseInsensitive);
                        if (idx >= 0)
                        {
                            const QString before = m_buf.left(idx);
                            if (!before.isEmpty() && onContent)
                                onContent(before);
                            m_buf.remove(0, idx + 7);
                            m_inThink = true;
                            continue;
                        }
                        const int hold = partialSuffixLen(m_buf, QStringLiteral("<think>"));
                        const int emitLen = m_buf.size() - hold;
                        if (emitLen > 0)
                        {
                            const QString chunk = m_buf.left(emitLen);
                            m_buf.remove(0, emitLen);
                            if (onContent)
                                onContent(chunk);
                        }
                        break;
                    }
                    else
                    {
                        const int idx = m_buf.indexOf(QLatin1String("</think>"), 0, Qt::CaseInsensitive);
                        if (idx >= 0)
                        {
                            const QString inner = m_buf.left(idx);
                            if (!inner.isEmpty() && onReason)
                                onReason(inner);
                            m_buf.remove(0, idx + 8);
                            m_inThink = false;
                            continue;
                        }
                        const int hold = partialSuffixLen(m_buf, QStringLiteral("</think>"));
                        const int emitLen = m_buf.size() - hold;
                        if (emitLen > 0)
                        {
                            const QString chunk = m_buf.left(emitLen);
                            m_buf.remove(0, emitLen);
                            if (onReason)
                                onReason(chunk);
                        }
                        break;
                    }
                }
            }

            void flush(const std::function<void(const QString&)>& onReason,
                       const std::function<void(const QString&)>& onContent)
            {
                if (m_buf.isEmpty())
                    return;
                const QString rem = m_buf;
                m_buf.clear();
                if (m_inThink)
                {
                    if (onReason) onReason(rem);
                }
                else
                {
                    if (onContent) onContent(rem);
                }
            }

        private:
            static int partialSuffixLen(const QString& s, const QString& tag)
            {
                const int maxLen = std::min(s.size(), tag.size() - 1);
                for (int len = maxLen; len >= 1; --len)
                {
                    if (s.rightRef(len).compare(tag.leftRef(len), Qt::CaseInsensitive) == 0)
                        return len;
                }
                return 0;
            }

            bool m_inThink = false;
            QString m_buf;
        };

#ifdef _WIN32
        HttpRawResult winHttpRequestJson(const QString& method,
                                         const QString& urlStr,
                                         const QString& apiKey,
                                         const QByteArray& jsonBody,
                                         int timeoutMs)
        {
            HttpRawResult res;
            QElapsedTimer timer;
            timer.start();

            const QUrl url(urlStr);
            if (!url.isValid() || url.host().isEmpty())
            {
                res.error = QStringLiteral("无效的 API URL: %1").arg(urlStr);
                return res;
            }

            const bool useTls = (url.scheme().compare(QLatin1String("https"), Qt::CaseInsensitive) == 0);
            const int port = (url.port() > 0) ? url.port() : (useTls ? INTERNET_DEFAULT_HTTPS_PORT : INTERNET_DEFAULT_HTTP_PORT);
            QString path = url.path();
            if (path.isEmpty()) path = QStringLiteral("/");
            if (url.hasQuery()) path += QLatin1Char('?') + url.query();

            const std::wstring wMethod = method.toStdWString();
            const std::wstring wHost   = url.host().toStdWString();
            const std::wstring wPath   = path.toStdWString();

            HINTERNET hSession = WinHttpOpen(L"MxSim.Studio/2.0",
                                             WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                             WINHTTP_NO_PROXY_NAME,
                                             WINHTTP_NO_PROXY_BYPASS, 0);
            if (!hSession)
            {
                res.error = QStringLiteral("WinHttpOpen 失败 · 错误码 %1").arg(GetLastError());
                return res;
            }

            const int effTimeout = std::max(5000, timeoutMs);
            WinHttpSetTimeouts(hSession, std::min(15000, effTimeout), std::min(15000, effTimeout), effTimeout, effTimeout);

            HINTERNET hConnect = WinHttpConnect(hSession, wHost.c_str(), static_cast<INTERNET_PORT>(port), 0);
            if (!hConnect)
            {
                res.error = QStringLiteral("WinHttpConnect 连接 %1 失败 · 错误码 %2").arg(url.host()).arg(GetLastError());
                WinHttpCloseHandle(hSession);
                return res;
            }

            const DWORD flags = useTls ? WINHTTP_FLAG_SECURE : 0;
            HINTERNET hRequest = WinHttpOpenRequest(hConnect, wMethod.c_str(), wPath.c_str(), nullptr,
                                                    WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
            if (!hRequest)
            {
                res.error = QStringLiteral("WinHttpOpenRequest 失败 · 错误码 %1").arg(GetLastError());
                WinHttpCloseHandle(hConnect);
                WinHttpCloseHandle(hSession);
                return res;
            }

            QString headers = QStringLiteral("Accept: application/json\r\n");
            if (!jsonBody.isEmpty())
                headers += QStringLiteral("Content-Type: application/json\r\n");
            if (!apiKey.trimmed().isEmpty())
                headers += QStringLiteral("Authorization: Bearer ") + apiKey.trimmed() + QStringLiteral("\r\n");
            const std::wstring wHeaders = headers.toStdWString();

            LPVOID bodyPtr = jsonBody.isEmpty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(jsonBody.constData());
            const DWORD bodyLen = static_cast<DWORD>(jsonBody.size());
            if (!WinHttpSendRequest(hRequest, wHeaders.c_str(), static_cast<DWORD>(wHeaders.size()),
                                    bodyPtr, bodyLen, bodyLen, 0))
            {
                res.error = QStringLiteral("WinHttpSendRequest 失败 · 错误码 %1 · 请检查网络、代理或接口地址").arg(GetLastError());
                WinHttpCloseHandle(hRequest);
                WinHttpCloseHandle(hConnect);
                WinHttpCloseHandle(hSession);
                return res;
            }

            if (!WinHttpReceiveResponse(hRequest, nullptr))
            {
                res.error = QStringLiteral("WinHttpReceiveResponse 失败 · 错误码 %1").arg(GetLastError());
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
            for (;;)
            {
                DWORD avail = 0;
                if (!WinHttpQueryDataAvailable(hRequest, &avail) || avail == 0)
                    break;
                QByteArray chunk(static_cast<int>(avail), '\0');
                DWORD readBytes = 0;
                if (!WinHttpReadData(hRequest, chunk.data(), avail, &readBytes) || readBytes == 0)
                    break;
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

        HttpRawResult winHttpPostSseStream(
            const QString& urlStr,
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
            if (!url.isValid() || url.host().isEmpty())
            {
                res.error = QStringLiteral("无效的 API URL: %1").arg(urlStr);
                return res;
            }

            const bool useTls = (url.scheme().compare(QLatin1String("https"), Qt::CaseInsensitive) == 0);
            const int port = (url.port() > 0) ? url.port() : (useTls ? INTERNET_DEFAULT_HTTPS_PORT : INTERNET_DEFAULT_HTTP_PORT);
            QString path = url.path();
            if (path.isEmpty()) path = QStringLiteral("/");
            if (url.hasQuery()) path += QLatin1Char('?') + url.query();

            const std::wstring wHost = url.host().toStdWString();
            const std::wstring wPath = path.toStdWString();

            HINTERNET hSession = WinHttpOpen(L"MxSim.Studio/2.0",
                                             WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                             WINHTTP_NO_PROXY_NAME,
                                             WINHTTP_NO_PROXY_BYPASS, 0);
            if (!hSession)
            {
                res.error = QStringLiteral("WinHttpOpen 失败 · 错误码 %1").arg(GetLastError());
                return res;
            }

            const int effTimeout = std::max(30000, timeoutMs);
            WinHttpSetTimeouts(hSession, std::min(15000, effTimeout), std::min(15000, effTimeout), effTimeout, effTimeout);

            HINTERNET hConnect = WinHttpConnect(hSession, wHost.c_str(), static_cast<INTERNET_PORT>(port), 0);
            if (!hConnect)
            {
                res.error = QStringLiteral("WinHttpConnect 连接 %1 失败 · 错误码 %2").arg(url.host()).arg(GetLastError());
                WinHttpCloseHandle(hSession);
                return res;
            }

            const DWORD flags = useTls ? WINHTTP_FLAG_SECURE : 0;
            HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"POST", wPath.c_str(), nullptr,
                                                    WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
            if (!hRequest)
            {
                res.error = QStringLiteral("WinHttpOpenRequest 失败 · 错误码 %1").arg(GetLastError());
                WinHttpCloseHandle(hConnect);
                WinHttpCloseHandle(hSession);
                return res;
            }

            QString headers = QStringLiteral(
                "Accept: text/event-stream, application/json\r\n"
                "Content-Type: application/json\r\n"
                "Cache-Control: no-cache\r\n");
            if (!apiKey.trimmed().isEmpty())
                headers += QStringLiteral("Authorization: Bearer ") + apiKey.trimmed() + QStringLiteral("\r\n");
            const std::wstring wHeaders = headers.toStdWString();

            LPVOID bodyPtr = jsonBody.isEmpty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(jsonBody.constData());
            const DWORD bodyLen = static_cast<DWORD>(jsonBody.size());
            if (!WinHttpSendRequest(hRequest, wHeaders.c_str(), static_cast<DWORD>(wHeaders.size()),
                                    bodyPtr, bodyLen, bodyLen, 0))
            {
                res.error = QStringLiteral("WinHttpSendRequest 失败 · 错误码 %1 · 请检查网络、代理或接口地址").arg(GetLastError());
                WinHttpCloseHandle(hRequest);
                WinHttpCloseHandle(hConnect);
                WinHttpCloseHandle(hSession);
                return res;
            }

            if (!WinHttpReceiveResponse(hRequest, nullptr))
            {
                res.error = QStringLiteral("WinHttpReceiveResponse 失败 · 错误码 %1").arg(GetLastError());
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
            if (ctBytes > 0)
            {
                std::wstring ctBuf(ctBytes / sizeof(wchar_t) + 1, L'\0');
                if (WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_CONTENT_TYPE, WINHTTP_HEADER_NAME_BY_INDEX,
                                        &ctBuf[0], &ctBytes, WINHTTP_NO_HEADER_INDEX))
                {
                    res.contentType = QString::fromWCharArray(ctBuf.c_str()).trimmed();
                }
            }

            const bool headerSaysSse = res.contentType.contains(QLatin1String("text/event-stream"), Qt::CaseInsensitive);
            const bool okHttp = (res.httpStatus >= 200 && res.httpStatus < 300);
            bool decidedMode = headerSaysSse || !okHttp;
            bool isSse = okHttp && headerSaysSse;

            QByteArray lineBuf;
            QByteArray rawFallback;
            QString currentEvent;
            QByteArray currentData;

            auto dispatchBufferedEvent = [&]() {
                if (currentData.isEmpty())
                {
                    currentEvent.clear();
                    return;
                }
                if (onSseEvent)
                    onSseEvent(currentEvent, currentData);
                currentEvent.clear();
                currentData.clear();
            };

            auto processSseLine = [&](QByteArray line) {
                if (line.endsWith('\r')) line.chop(1);
                if (line.isEmpty())
                {
                    dispatchBufferedEvent();
                    return;
                }
                if (line.startsWith(':')) return;
                if (line.startsWith("event:"))
                {
                    currentEvent = QString::fromUtf8(line.mid(6).trimmed());
                    return;
                }
                if (line.startsWith("data:"))
                {
                    QByteArray payload = line.mid(5);
                    if (payload.startsWith(' ')) payload.remove(0, 1);
                    if (!currentData.isEmpty()) currentData.append('\n');
                    currentData.append(payload);
                }
            };

            bool cancelled = false;
            for (;;)
            {
                if (cancelFlag && cancelFlag->load()) { cancelled = true; break; }
                DWORD avail = 0;
                if (!WinHttpQueryDataAvailable(hRequest, &avail) || avail == 0)
                    break;
                if (cancelFlag && cancelFlag->load()) { cancelled = true; break; }
                const DWORD toRead = std::min<DWORD>(avail, 4096);
                QByteArray chunk(static_cast<int>(toRead), '\0');
                DWORD readBytes = 0;
                if (!WinHttpReadData(hRequest, chunk.data(), toRead, &readBytes) || readBytes == 0)
                    break;
                chunk.truncate(static_cast<int>(readBytes));

                if (!decidedMode)
                {
                    rawFallback.append(chunk);
                    const QByteArray trimmed = rawFallback.trimmed();
                    if (trimmed.isEmpty()) continue;
                    if (trimmed.startsWith("data:") || trimmed.startsWith("event:") || trimmed.startsWith(":"))
                    {
                        isSse = true;
                        decidedMode = true;
                        lineBuf.append(rawFallback);
                        rawFallback.clear();
                    }
                    else if (trimmed.startsWith('{') || trimmed.startsWith('['))
                    {
                        isSse = false;
                        decidedMode = true;
                        continue;
                    }
                    else
                    {
                        continue;
                    }
                }
                else if (!isSse)
                {
                    rawFallback.append(chunk);
                    continue;
                }
                else
                {
                    lineBuf.append(chunk);
                }

                int nl = -1;
                while ((nl = lineBuf.indexOf('\n')) >= 0)
                {
                    const QByteArray line = lineBuf.left(nl);
                    lineBuf.remove(0, nl + 1);
                    processSseLine(line);
                }
            }

            if (isSse)
            {
                if (!lineBuf.isEmpty()) processSseLine(lineBuf);
                dispatchBufferedEvent();
            }
            else
            {
                res.body = rawFallback;
            }

            WinHttpCloseHandle(hRequest);
            WinHttpCloseHandle(hConnect);
            WinHttpCloseHandle(hSession);

            if (wasSseOut) *wasSseOut = isSse;
            if (cancelled)
            {
                res.transportOk = false;
                res.error = QStringLiteral("已中止当前推理。");
                res.latencyMs = static_cast<int>(timer.elapsed());
                return res;
            }
            res.transportOk = true;
            res.latencyMs = static_cast<int>(timer.elapsed());
            return res;
        }
#else
        // 银河麒麟、统信 UOS 与 openEuler 等 Linux 平台采用 Qt5 Network 实现同步与增量 SSE 流式传输
        void configureQtNetworkRedirect(QNetworkRequest& req)
        {
#if QT_VERSION >= QT_VERSION_CHECK(5, 9, 0)
            req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
#else
            req.setAttribute(QNetworkRequest::FollowRedirectsAttribute, true);
#endif
        }

        HttpRawResult winHttpRequestJson(const QString& method,
                                         const QString& urlStr,
                                         const QString& apiKey,
                                         const QByteArray& jsonBody,
                                         int timeoutMs)
        {
            HttpRawResult res;
            QElapsedTimer timer;
            timer.start();

            const QUrl url(urlStr);
            if (!url.isValid() || url.host().isEmpty())
            {
                res.error = QStringLiteral("无效的接口地址: %1").arg(urlStr);
                return res;
            }

            QNetworkAccessManager nam;
            QNetworkRequest req(url);
            configureQtNetworkRedirect(req);
            req.setRawHeader("User-Agent", "MxSim.Studio/2.0");
            req.setRawHeader("Accept", "application/json");
            if (!jsonBody.isEmpty())
                req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
            if (!apiKey.trimmed().isEmpty())
                req.setRawHeader("Authorization", QByteArray("Bearer ") + apiKey.trimmed().toUtf8());

            QNetworkReply* reply = nullptr;
            if (method.compare(QLatin1String("GET"), Qt::CaseInsensitive) == 0)
                reply = nam.get(req);
            else if (method.compare(QLatin1String("POST"), Qt::CaseInsensitive) == 0)
                reply = nam.post(req, jsonBody);
            else
                reply = nam.sendCustomRequest(req, method.toUtf8(), jsonBody);

            const int effTimeout = std::max(5000, timeoutMs);
            bool timedOut = false;
            QEventLoop loop;
            QTimer timeoutTimer;
            timeoutTimer.setSingleShot(true);
            QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
            QObject::connect(&timeoutTimer, &QTimer::timeout, &loop, [&]() {
                timedOut = true;
                if (reply && reply->isRunning())
                    reply->abort();
                loop.quit();
            });
            timeoutTimer.start(effTimeout);
            if (!reply->isFinished())
                loop.exec(QEventLoop::ExcludeUserInputEvents);
            timeoutTimer.stop();

            const QVariant statusAttr = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
            res.httpStatus  = statusAttr.isValid() ? statusAttr.toInt() : 0;
            res.contentType = reply->header(QNetworkRequest::ContentTypeHeader).toString().trimmed();
            res.body        = reply->readAll();
            res.latencyMs   = static_cast<int>(timer.elapsed());

            if (timedOut)
            {
                res.transportOk = false;
                res.error = QStringLiteral("网络请求超时 · %1 ms").arg(effTimeout);
            }
            else if (res.httpStatus > 0)
            {
                res.transportOk = true;
            }
            else if (reply->error() != QNetworkReply::NoError)
            {
                res.transportOk = false;
                res.error = QStringLiteral("网络请求失败：%1").arg(reply->errorString());
            }
            else
            {
                res.transportOk = true;
            }

            delete reply;
            return res;
        }

        HttpRawResult winHttpPostSseStream(
            const QString& urlStr,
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
            if (!url.isValid() || url.host().isEmpty())
            {
                res.error = QStringLiteral("无效的接口地址: %1").arg(urlStr);
                return res;
            }

            QNetworkAccessManager nam;
            QNetworkRequest req(url);
            configureQtNetworkRedirect(req);
            req.setRawHeader("User-Agent", "MxSim.Studio/2.0");
            req.setRawHeader("Accept", "text/event-stream, application/json");
            req.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
            req.setRawHeader("Cache-Control", "no-cache");
            if (!apiKey.trimmed().isEmpty())
                req.setRawHeader("Authorization", QByteArray("Bearer ") + apiKey.trimmed().toUtf8());

            QNetworkReply* reply = nam.post(req, jsonBody);

            const int effTimeout = std::max(30000, timeoutMs);
            bool timedOut = false;
            bool cancelled = false;
            bool headersInspected = false;
            bool decidedMode = false;
            bool isSse = false;

            QByteArray lineBuf;
            QByteArray rawFallback;
            QString currentEvent;
            QByteArray currentData;

            auto dispatchBufferedEvent = [&]() {
                if (currentData.isEmpty())
                {
                    currentEvent.clear();
                    return;
                }
                if (onSseEvent)
                    onSseEvent(currentEvent, currentData);
                currentEvent.clear();
                currentData.clear();
            };

            auto processSseLine = [&](QByteArray line) {
                if (line.endsWith('\r')) line.chop(1);
                if (line.isEmpty())
                {
                    dispatchBufferedEvent();
                    return;
                }
                if (line.startsWith(':')) return;
                if (line.startsWith("event:"))
                {
                    currentEvent = QString::fromUtf8(line.mid(6).trimmed());
                    return;
                }
                if (line.startsWith("data:"))
                {
                    QByteArray payload = line.mid(5);
                    if (payload.startsWith(' ')) payload.remove(0, 1);
                    if (!currentData.isEmpty()) currentData.append('\n');
                    currentData.append(payload);
                }
            };

            auto inspectHeadersOnce = [&]() {
                if (headersInspected)
                    return;
                const QVariant statusAttr = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute);
                if (!statusAttr.isValid())
                    return;
                headersInspected = true;
                res.httpStatus   = statusAttr.toInt();
                res.contentType  = reply->header(QNetworkRequest::ContentTypeHeader).toString().trimmed();
                const bool headerSaysSse = res.contentType.contains(QLatin1String("text/event-stream"), Qt::CaseInsensitive);
                const bool okHttp = (res.httpStatus >= 200 && res.httpStatus < 300);
                decidedMode = headerSaysSse || !okHttp;
                isSse = okHttp && headerSaysSse;
            };

            auto consumeChunk = [&](const QByteArray& chunk) {
                if (chunk.isEmpty())
                    return;
                inspectHeadersOnce();
                if (!decidedMode)
                {
                    rawFallback.append(chunk);
                    const QByteArray trimmed = rawFallback.trimmed();
                    if (trimmed.isEmpty())
                        return;
                    if (trimmed.startsWith("data:") || trimmed.startsWith("event:") || trimmed.startsWith(":"))
                    {
                        isSse = true;
                        decidedMode = true;
                        lineBuf.append(rawFallback);
                        rawFallback.clear();
                    }
                    else if (trimmed.startsWith('{') || trimmed.startsWith('['))
                    {
                        isSse = false;
                        decidedMode = true;
                        return;
                    }
                    else
                    {
                        return;
                    }
                }
                else if (!isSse)
                {
                    rawFallback.append(chunk);
                    return;
                }
                else
                {
                    lineBuf.append(chunk);
                }

                int nl = -1;
                while ((nl = lineBuf.indexOf('\n')) >= 0)
                {
                    const QByteArray line = lineBuf.left(nl);
                    lineBuf.remove(0, nl + 1);
                    processSseLine(line);
                }
            };

            QEventLoop loop;
            QTimer timeoutTimer;
            timeoutTimer.setSingleShot(true);
            QTimer cancelPollTimer;
            cancelPollTimer.setInterval(40);

            QObject::connect(reply, &QIODevice::readyRead, &loop, [&]() {
                if (cancelFlag && cancelFlag->load())
                {
                    cancelled = true;
                    if (reply->isRunning())
                        reply->abort();
                    loop.quit();
                    return;
                }
                timeoutTimer.start(effTimeout);
                consumeChunk(reply->readAll());
            });
            QObject::connect(reply, &QNetworkReply::finished, &loop, [&]() {
                inspectHeadersOnce();
                const QByteArray rem = reply->readAll();
                if (!rem.isEmpty())
                    consumeChunk(rem);
                loop.quit();
            });
            QObject::connect(&timeoutTimer, &QTimer::timeout, &loop, [&]() {
                timedOut = true;
                if (reply && reply->isRunning())
                    reply->abort();
                loop.quit();
            });
            if (cancelFlag)
            {
                QObject::connect(&cancelPollTimer, &QTimer::timeout, &loop, [&]() {
                    if (cancelFlag->load())
                    {
                        cancelled = true;
                        if (reply && reply->isRunning())
                            reply->abort();
                        loop.quit();
                    }
                });
                cancelPollTimer.start();
            }

            timeoutTimer.start(effTimeout);
            if (!reply->isFinished())
                loop.exec(QEventLoop::ExcludeUserInputEvents);
            timeoutTimer.stop();
            cancelPollTimer.stop();

            inspectHeadersOnce();
            if (isSse)
            {
                if (!lineBuf.isEmpty()) processSseLine(lineBuf);
                dispatchBufferedEvent();
            }
            else
            {
                res.body = rawFallback;
            }

            if (wasSseOut) *wasSseOut = isSse;
            res.latencyMs = static_cast<int>(timer.elapsed());

            if (cancelled)
            {
                res.transportOk = false;
                res.error = QStringLiteral("已中止当前推理。");
            }
            else if (timedOut)
            {
                res.transportOk = false;
                res.error = QStringLiteral("流式网络请求超时 · %1 ms").arg(effTimeout);
            }
            else if (res.httpStatus > 0)
            {
                res.transportOk = true;
            }
            else if (reply->error() != QNetworkReply::NoError)
            {
                res.transportOk = false;
                res.error = QStringLiteral("网络流式请求失败：%1").arg(reply->errorString());
            }
            else
            {
                res.transportOk = true;
            }

            delete reply;
            return res;
        }
#endif

        HttpRawResult winHttpPostJson(const QString& urlStr, const QString& apiKey, const QByteArray& jsonBody, int timeoutMs)
        {
            return winHttpRequestJson(QStringLiteral("POST"), urlStr, apiKey, jsonBody, timeoutMs);
        }

        void splitInlineThinkTags(QString& content, QString& reasoningOut)
        {
            const int s = content.indexOf(QLatin1String("<think>"), 0, Qt::CaseInsensitive);
            const int e = content.indexOf(QLatin1String("</think>"), (s >= 0 ? s + 7 : 0), Qt::CaseInsensitive);
            if (s >= 0 && e > s)
            {
                const QString th = content.mid(s + 7, e - (s + 7)).trimmed();
                if (!th.isEmpty())
                {
                    if (!reasoningOut.isEmpty()) reasoningOut += QLatin1Char('\n');
                    reasoningOut += th;
                }
                content = (content.left(s) + content.mid(e + 8)).trimmed();
            }
        }

        QString extractApiErrorMessage(const QByteArray& body, int status)
        {
            QJsonParseError pe;
            const QJsonDocument doc = QJsonDocument::fromJson(body, &pe);
            if (pe.error == QJsonParseError::NoError && doc.isObject())
            {
                const QJsonObject root = doc.object();
                if (root.contains(QStringLiteral("error")) && root.value(QStringLiteral("error")).isObject())
                {
                    const QString msg = root.value(QStringLiteral("error")).toObject().value(QStringLiteral("message")).toString();
                    if (!msg.isEmpty())
                        return QStringLiteral("HTTP %1: %2").arg(status).arg(msg);
                }
                if (root.contains(QStringLiteral("message")) && root.value(QStringLiteral("message")).isString())
                    return QStringLiteral("HTTP %1: %2").arg(status).arg(root.value(QStringLiteral("message")).toString());
            }
            return QStringLiteral("HTTP %1: %2").arg(status).arg(QString::fromUtf8(body.left(280)));
        }

        QJsonObject parseArgumentsObject(const QString& rawArgs)
        {
            if (rawArgs.trimmed().isEmpty())
                return QJsonObject();
            QJsonParseError pe;
            const QJsonDocument doc = QJsonDocument::fromJson(rawArgs.toUtf8(), &pe);
            if (pe.error == QJsonParseError::NoError && doc.isObject())
                return doc.object();
            return QJsonObject();
        }

        void parseChatCompletionsJsonBody(const QByteArray& body, LlmChatResponse& out, const LlmStreamCallbacks& streamCb)
        {
            QJsonParseError pe;
            const QJsonDocument doc = QJsonDocument::fromJson(body, &pe);
            if (pe.error != QJsonParseError::NoError || !doc.isObject())
            {
                out.error = QStringLiteral("响应非有效 JSON: %1").arg(QString::fromUtf8(body.left(240)));
                return;
            }
            const QJsonObject root = doc.object();
            const QJsonArray choices = root.value(QStringLiteral("choices")).toArray();
            if (choices.isEmpty())
            {
                out.error = QStringLiteral("返回内容未包含 choices 字段");
                return;
            }
            const QJsonObject msg = choices.first().toObject().value(QStringLiteral("message")).toObject();
            out.content = msg.value(QStringLiteral("content")).toString();
            if (msg.contains(QStringLiteral("reasoning_content")))
                out.reasoning = msg.value(QStringLiteral("reasoning_content")).toString().trimmed();
            else if (msg.contains(QStringLiteral("reasoning")))
                out.reasoning = msg.value(QStringLiteral("reasoning")).toString().trimmed();

            splitInlineThinkTags(out.content, out.reasoning);
            if (!out.reasoning.isEmpty() && streamCb.onReasoningDelta) streamCb.onReasoningDelta(out.reasoning);
            if (!out.content.isEmpty() && streamCb.onContentDelta)     streamCb.onContentDelta(out.content);

            const QJsonArray tcs = msg.value(QStringLiteral("tool_calls")).toArray();
            for (const QJsonValue& v : tcs)
            {
                const QJsonObject tco = v.toObject();
                const QJsonObject fn  = tco.value(QStringLiteral("function")).toObject();
                LlmToolCall tc;
                tc.id           = tco.value(QStringLiteral("id")).toString();
                tc.name         = fn.value(QStringLiteral("name")).toString();
                tc.rawArguments = fn.value(QStringLiteral("arguments")).toString();
                tc.arguments    = parseArgumentsObject(tc.rawArguments);
                if (!tc.name.isEmpty())
                {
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
            out.endpointUsed = LlmClient::buildEndpointUrl(cfg.baseUrl, QStringLiteral("/v1/chat/completions"));

            const bool useStream = streamCb.hasAny();
            QJsonObject payload{
                {QStringLiteral("model"),       cfg.model.trimmed()},
                {QStringLiteral("messages"),    messages},
                {QStringLiteral("temperature"), cfg.temperature},
                {QStringLiteral("max_tokens"),  cfg.maxTokens},
                {QStringLiteral("stream"),      useStream}
            };
            if (!tools.isEmpty())
            {
                payload.insert(QStringLiteral("tools"), tools);
                payload.insert(QStringLiteral("tool_choice"), QStringLiteral("auto"));
            }

            const QByteArray reqBytes = QJsonDocument(payload).toJson(QJsonDocument::Compact);

            if (!useStream)
            {
                const HttpRawResult raw = winHttpPostJson(out.endpointUsed, cfg.apiKey, reqBytes, cfg.timeoutMs);
                out.httpStatus = raw.httpStatus;
                out.latencyMs  = raw.latencyMs;
                if (!raw.transportOk) { out.error = raw.error; return out; }
                if (raw.httpStatus < 200 || raw.httpStatus >= 300)
                {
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
                    if (root.contains(QStringLiteral("error")) && root.value(QStringLiteral("error")).isObject())
                    {
                        const QString m = root.value(QStringLiteral("error")).toObject().value(QStringLiteral("message")).toString();
                        if (!m.isEmpty()) sseError = m;
                        return;
                    }
                    const QJsonArray choices = root.value(QStringLiteral("choices")).toArray();
                    if (choices.isEmpty()) return;
                    sawAnyChunk = true;
                    const QJsonObject delta = choices.first().toObject().value(QStringLiteral("delta")).toObject();

                    const QString rDelta = delta.contains(QStringLiteral("reasoning_content"))
                        ? delta.value(QStringLiteral("reasoning_content")).toString()
                        : delta.value(QStringLiteral("reasoning")).toString();
                    if (!rDelta.isEmpty()) emitReason(rDelta);

                    const QString cDelta = delta.value(QStringLiteral("content")).toString();
                    if (!cDelta.isEmpty()) thinkSplit.feed(cDelta, emitReason, emitContent);

                    const QJsonArray tcs = delta.value(QStringLiteral("tool_calls")).toArray();
                    for (const QJsonValue& tv : tcs)
                    {
                        const QJsonObject tco = tv.toObject();
                        const int idx = tco.value(QStringLiteral("index")).toInt(0);
                        LlmToolCall& slot = partialTools[idx];
                        if (!tco.value(QStringLiteral("id")).toString().isEmpty())
                            slot.id = tco.value(QStringLiteral("id")).toString();
                        const QJsonObject fn = tco.value(QStringLiteral("function")).toObject();
                        if (!fn.value(QStringLiteral("name")).toString().isEmpty())
                        {
                            slot.name += fn.value(QStringLiteral("name")).toString();
                            if (!announcedTools.contains(idx))
                            {
                                announcedTools.insert(idx);
                                if (streamCb.onToolCallStart) streamCb.onToolCallStart(slot.name);
                            }
                        }
                        if (fn.contains(QStringLiteral("arguments")))
                            slot.rawArguments += fn.value(QStringLiteral("arguments")).toString();
                    }
                },
                &wasSse,
                streamCb.cancelFlag);

            thinkSplit.flush(emitReason, emitContent);

            out.httpStatus = raw.httpStatus;
            out.latencyMs  = raw.latencyMs;
            if (!raw.transportOk) { out.error = raw.error; return out; }
            if (raw.httpStatus < 200 || raw.httpStatus >= 300)
            {
                out.error = extractApiErrorMessage(raw.body, raw.httpStatus);
                return out;
            }
            if (!wasSse && !raw.body.isEmpty())
            {
                parseChatCompletionsJsonBody(raw.body, out, streamCb);
                return out;
            }
            if (!sseError.isEmpty()) { out.error = sseError; return out; }

            for (auto it = partialTools.begin(); it != partialTools.end(); ++it)
            {
                LlmToolCall tc = it.value();
                tc.arguments = parseArgumentsObject(tc.rawArguments);
                if (!tc.name.isEmpty())
                    out.toolCalls.push_back(tc);
            }
            if (!sawAnyChunk && out.content.isEmpty() && out.toolCalls.isEmpty())
            {
                out.error = QStringLiteral("流式响应结束但未收到有效数据块");
                return out;
            }
            out.reasoning = out.reasoning.trimmed();
            out.ok = true;
            return out;
        }

        void parseResponsesJsonObject(const QJsonObject& root,
                                      LlmChatResponse& out,
                                      const LlmStreamCallbacks& streamCb,
                                      bool emitCallbacks)
        {
            QString combinedText = root.value(QStringLiteral("output_text")).toString();
            QString reasoningText;
            for (const QJsonValue& iv : root.value(QStringLiteral("output")).toArray())
            {
                const QJsonObject item = iv.toObject();
                const QString type = item.value(QStringLiteral("type")).toString();
                if (type == QLatin1String("reasoning"))
                {
                    for (const QJsonValue& sv : item.value(QStringLiteral("summary")).toArray())
                    {
                        const QString st = sv.toObject().value(QStringLiteral("text")).toString().trimmed();
                        if (!st.isEmpty())
                        {
                            if (!reasoningText.isEmpty()) reasoningText += QLatin1Char('\n');
                            reasoningText += st;
                        }
                    }
                    for (const QJsonValue& cv : item.value(QStringLiteral("content")).toArray())
                    {
                        const QString ct = cv.toObject().value(QStringLiteral("text")).toString().trimmed();
                        if (!ct.isEmpty())
                        {
                            if (!reasoningText.isEmpty()) reasoningText += QLatin1Char('\n');
                            reasoningText += ct;
                        }
                    }
                }
                else if (type == QLatin1String("function_call"))
                {
                    LlmToolCall tc;
                    tc.id = item.value(QStringLiteral("call_id")).toString();
                    if (tc.id.isEmpty()) tc.id = item.value(QStringLiteral("id")).toString();
                    tc.name = item.value(QStringLiteral("name")).toString();
                    tc.rawArguments = item.value(QStringLiteral("arguments")).toString();
                    tc.arguments = parseArgumentsObject(tc.rawArguments);
                    if (!tc.name.isEmpty())
                    {
                        if (emitCallbacks && streamCb.onToolCallStart) streamCb.onToolCallStart(tc.name);
                        out.toolCalls.push_back(tc);
                    }
                }
                else if (type == QLatin1String("message") && combinedText.isEmpty())
                {
                    for (const QJsonValue& cv : item.value(QStringLiteral("content")).toArray())
                    {
                        const QJsonObject co = cv.toObject();
                        if (co.value(QStringLiteral("type")).toString() == QLatin1String("output_text") ||
                            co.contains(QStringLiteral("text")))
                        {
                            if (!combinedText.isEmpty()) combinedText += QLatin1Char('\n');
                            combinedText += co.value(QStringLiteral("text")).toString();
                        }
                    }
                }
            }
            out.content = combinedText;
            out.reasoning = reasoningText.trimmed();
            splitInlineThinkTags(out.content, out.reasoning);
            if (emitCallbacks)
            {
                if (!out.reasoning.isEmpty() && streamCb.onReasoningDelta) streamCb.onReasoningDelta(out.reasoning);
                if (!out.content.isEmpty() && streamCb.onContentDelta)     streamCb.onContentDelta(out.content);
            }
            out.ok = true;
        }

        LlmChatResponse callResponsesApi(const LlmProviderConfig& cfg,
                                         const QJsonArray& messages,
                                         const QJsonArray& tools,
                                         const LlmStreamCallbacks& streamCb)
        {
            LlmChatResponse out;
            out.endpointUsed = LlmClient::buildEndpointUrl(cfg.baseUrl, QStringLiteral("/v1/responses"));

            QString instructions;
            QJsonArray inputItems;
            for (const QJsonValue& v : messages)
            {
                const QJsonObject m = v.toObject();
                const QString role = m.value(QStringLiteral("role")).toString();
                if (role == QLatin1String("system"))
                {
                    if (!instructions.isEmpty()) instructions += QLatin1Char('\n');
                    instructions += m.value(QStringLiteral("content")).toString();
                }
                else if (role == QLatin1String("tool"))
                {
                    inputItems.push_back(QJsonObject{
                        {QStringLiteral("type"),    QStringLiteral("function_call_output")},
                        {QStringLiteral("call_id"), m.value(QStringLiteral("tool_call_id")).toString()},
                        {QStringLiteral("output"),  m.value(QStringLiteral("content")).toString()}
                    });
                }
                else if (role == QLatin1String("assistant") && m.contains(QStringLiteral("tool_calls")))
                {
                    const QString txt = m.value(QStringLiteral("content")).toString();
                    if (!txt.isEmpty())
                    {
                        inputItems.push_back(QJsonObject{
                            {QStringLiteral("role"),    QStringLiteral("assistant")},
                            {QStringLiteral("content"), txt}
                        });
                    }
                    for (const QJsonValue& tcv : m.value(QStringLiteral("tool_calls")).toArray())
                    {
                        const QJsonObject tco = tcv.toObject();
                        const QJsonObject fn  = tco.value(QStringLiteral("function")).toObject();
                        inputItems.push_back(QJsonObject{
                            {QStringLiteral("type"),      QStringLiteral("function_call")},
                            {QStringLiteral("call_id"),   tco.value(QStringLiteral("id")).toString()},
                            {QStringLiteral("name"),      fn.value(QStringLiteral("name")).toString()},
                            {QStringLiteral("arguments"), fn.value(QStringLiteral("arguments")).toString()}
                        });
                    }
                }
                else
                {
                    inputItems.push_back(QJsonObject{
                        {QStringLiteral("role"),    role},
                        {QStringLiteral("content"), m.value(QStringLiteral("content"))}
                    });
                }
            }

            const bool useStream = streamCb.hasAny();
            QJsonObject payload{
                {QStringLiteral("model"),             cfg.model.trimmed()},
                {QStringLiteral("input"),             inputItems},
                {QStringLiteral("max_output_tokens"), cfg.maxTokens},
                {QStringLiteral("stream"),            useStream}
            };
            if (!instructions.isEmpty())
                payload.insert(QStringLiteral("instructions"), instructions);

            if (!tools.isEmpty())
            {
                QJsonArray respTools;
                for (const QJsonValue& tv : tools)
                {
                    const QJsonObject fn = tv.toObject().value(QStringLiteral("function")).toObject();
                    respTools.push_back(QJsonObject{
                        {QStringLiteral("type"),        QStringLiteral("function")},
                        {QStringLiteral("name"),        fn.value(QStringLiteral("name")).toString()},
                        {QStringLiteral("description"), fn.value(QStringLiteral("description")).toString()},
                        {QStringLiteral("parameters"),  fn.value(QStringLiteral("parameters")).toObject()}
                    });
                }
                payload.insert(QStringLiteral("tools"), respTools);
            }

            const QByteArray reqBytes = QJsonDocument(payload).toJson(QJsonDocument::Compact);

            if (!useStream)
            {
                const HttpRawResult raw = winHttpPostJson(out.endpointUsed, cfg.apiKey, reqBytes, cfg.timeoutMs);
                out.httpStatus = raw.httpStatus;
                out.latencyMs  = raw.latencyMs;
                if (!raw.transportOk) { out.error = raw.error; return out; }
                if (raw.httpStatus < 200 || raw.httpStatus >= 300)
                {
                    out.error = extractApiErrorMessage(raw.body, raw.httpStatus);
                    return out;
                }
                QJsonParseError pe;
                const QJsonDocument doc = QJsonDocument::fromJson(raw.body, &pe);
                if (pe.error != QJsonParseError::NoError || !doc.isObject())
                {
                    out.error = QStringLiteral("Responses API 返回非有效 JSON: %1").arg(QString::fromUtf8(raw.body.left(240)));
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
                    const QString type = root.value(QStringLiteral("type")).toString(evName);
                    sawAnyEvent = true;

                    if (type == QLatin1String("error") || type == QLatin1String("response.failed"))
                    {
                        QString m = root.value(QStringLiteral("error")).toObject().value(QStringLiteral("message")).toString();
                        if (m.isEmpty())
                            m = root.value(QStringLiteral("response")).toObject().value(QStringLiteral("error")).toObject().value(QStringLiteral("message")).toString();
                        if (m.isEmpty())
                            m = root.value(QStringLiteral("message")).toString();
                        if (!m.isEmpty()) sseError = m;
                        return;
                    }
                    if (type == QLatin1String("response.reasoning_summary_text.delta") ||
                        type == QLatin1String("response.reasoning_text.delta") ||
                        type == QLatin1String("response.reasoning.delta"))
                    {
                        const QString d = root.value(QStringLiteral("delta")).toString();
                        if (!d.isEmpty()) emitReason(d);
                        return;
                    }
                    if (type == QLatin1String("response.output_text.delta"))
                    {
                        const QString d = root.value(QStringLiteral("delta")).toString();
                        if (!d.isEmpty()) thinkSplit.feed(d, emitReason, emitContent);
                        return;
                    }
                    if (type == QLatin1String("response.output_item.added") ||
                        type == QLatin1String("response.output_item.done"))
                    {
                        const int outIdx = root.value(QStringLiteral("output_index")).toInt(partialTools.size());
                        const QJsonObject item = root.value(QStringLiteral("item")).toObject();
                        if (item.value(QStringLiteral("type")).toString() == QLatin1String("function_call"))
                        {
                            LlmToolCall& slot = partialTools[outIdx];
                            const QString itemId = item.value(QStringLiteral("id")).toString();
                            if (!itemId.isEmpty()) itemIdToIndex[itemId] = outIdx;
                            if (!item.value(QStringLiteral("call_id")).toString().isEmpty())
                                slot.id = item.value(QStringLiteral("call_id")).toString();
                            else if (slot.id.isEmpty())
                                slot.id = itemId;
                            if (!item.value(QStringLiteral("name")).toString().isEmpty())
                            {
                                slot.name = item.value(QStringLiteral("name")).toString();
                                if (!announcedTools.contains(outIdx))
                                {
                                    announcedTools.insert(outIdx);
                                    if (streamCb.onToolCallStart) streamCb.onToolCallStart(slot.name);
                                }
                            }
                            if (type == QLatin1String("response.output_item.done") &&
                                !item.value(QStringLiteral("arguments")).toString().isEmpty())
                            {
                                slot.rawArguments = item.value(QStringLiteral("arguments")).toString();
                            }
                        }
                        return;
                    }
                    if (type == QLatin1String("response.function_call_arguments.delta"))
                    {
                        int outIdx = root.contains(QStringLiteral("output_index")) ? root.value(QStringLiteral("output_index")).toInt(-1) : -1;
                        if (outIdx < 0 && root.contains(QStringLiteral("item_id")))
                            outIdx = itemIdToIndex.value(root.value(QStringLiteral("item_id")).toString(), -1);
                        if (outIdx < 0) outIdx = partialTools.isEmpty() ? 0 : partialTools.lastKey();
                        partialTools[outIdx].rawArguments += root.value(QStringLiteral("delta")).toString();
                        return;
                    }
                    if (type == QLatin1String("response.function_call_arguments.done"))
                    {
                        int outIdx = root.contains(QStringLiteral("output_index")) ? root.value(QStringLiteral("output_index")).toInt(-1) : -1;
                        if (outIdx < 0 && root.contains(QStringLiteral("item_id")))
                            outIdx = itemIdToIndex.value(root.value(QStringLiteral("item_id")).toString(), -1);
                        if (outIdx < 0) outIdx = partialTools.isEmpty() ? 0 : partialTools.lastKey();
                        if (!root.value(QStringLiteral("arguments")).toString().isEmpty())
                            partialTools[outIdx].rawArguments = root.value(QStringLiteral("arguments")).toString();
                        if (!root.value(QStringLiteral("name")).toString().isEmpty())
                            partialTools[outIdx].name = root.value(QStringLiteral("name")).toString();
                        return;
                    }
                    if (type == QLatin1String("response.completed") || type == QLatin1String("response.done"))
                    {
                        if (root.value(QStringLiteral("response")).isObject())
                            completedRespObj = root.value(QStringLiteral("response")).toObject();
                    }
                },
                &wasSse,
                streamCb.cancelFlag);

            thinkSplit.flush(emitReason, emitContent);

            out.httpStatus = raw.httpStatus;
            out.latencyMs  = raw.latencyMs;
            if (!raw.transportOk) { out.error = raw.error; return out; }
            if (raw.httpStatus < 200 || raw.httpStatus >= 300)
            {
                out.error = extractApiErrorMessage(raw.body, raw.httpStatus);
                return out;
            }
            if (!wasSse && !raw.body.isEmpty())
            {
                QJsonParseError pe;
                const QJsonDocument doc = QJsonDocument::fromJson(raw.body, &pe);
                if (pe.error != QJsonParseError::NoError || !doc.isObject())
                {
                    out.error = QStringLiteral("Responses API 返回非有效 JSON: %1").arg(QString::fromUtf8(raw.body.left(240)));
                    return out;
                }
                parseResponsesJsonObject(doc.object(), out, streamCb, true);
                return out;
            }
            if (!sseError.isEmpty()) { out.error = sseError; return out; }

            for (auto it = partialTools.begin(); it != partialTools.end(); ++it)
            {
                LlmToolCall tc = it.value();
                tc.arguments = parseArgumentsObject(tc.rawArguments);
                if (!tc.name.isEmpty())
                    out.toolCalls.push_back(tc);
            }
            if (!completedRespObj.isEmpty() && out.content.isEmpty() && out.toolCalls.isEmpty())
            {
                LlmChatResponse back;
                parseResponsesJsonObject(completedRespObj, back, streamCb, true);
                if (back.ok)
                {
                    if (out.reasoning.isEmpty()) out.reasoning = back.reasoning;
                    out.content   = back.content;
                    out.toolCalls = back.toolCalls;
                }
            }
            if (!sawAnyEvent && out.content.isEmpty() && out.toolCalls.isEmpty())
            {
                out.error = QStringLiteral("Responses 流式响应结束但未收到有效事件");
                return out;
            }
            out.reasoning = out.reasoning.trimmed();
            out.ok = true;
            return out;
        }
    } // namespace

    QString LlmConfigStore::defaultFullStackSystemPrompt()
    {
        return QStringLiteral(
            "你是 MxSim.Studio 三维几何造型、约束草图、有限元网格剖分与多体机电液系统耦合仿真一体化平台的工程智能体小迈。\n"
            "你拥有覆盖全工作台生命周期的确定性内核工具集，统一单位制为长度 mm、质量 kg、时间 s、力 N、应力与压力 MPa、角度 °：\n"
            "1. 几何与装配造型：geo_get_workspace_summary、geo_list_parts、geo_create_primitive、geo_boolean_operation、"
            "geo_modify_edge_feature、geo_shell_hollow、geo_pattern_or_mirror、geo_transform_or_appearance、"
            "geo_create_datum_or_hole、geo_measure_or_io\n"
            "2. 二维与三维参数化草图及扫掠：sketch_create_2d_profile、sketch_extrude_or_revolve、sketch_sweep_3d_pipe、workspace_reset_or_showcase\n"
            "3. 自研有限元网格与耦合：mesh_generate、mesh_create_rbe_or_export\n"
            "4. 多体动力学、柔性体、机电液与后处理：motion_get_model_info、motion_auto_build_from_cad、motion_list_entities、"
            "motion_get_param、motion_set_param、motion_add_entity、motion_delete_entity、motion_convert_rigid_to_flex、"
            "motion_diagnose_and_clone、motion_solve、motion_query_channels_and_sweep、motion_view_and_export、"
            "geo_query_semantic_features、motion_run_audit_gates、motion_diagnose_solver_failure、"
            "motion_apply_audit_fix、ui_preview_proposal_highlight、request_domain_tools\n\n"
            "工程行为准则：\n"
            "- 零幻觉原则：凡涉及几何尺寸、体积质量、网格单元数、自由度、固有频率或仿真响应极值，必须先调用工具读取真实内核数据，严禁臆测。\n"
            "- 求解前必检：调用 motion_solve 前应先调用 motion_run_audit_gates 运行求解前模型检查；若求解失败须调用 motion_diagnose_solver_failure 定位根因。\n"
            "- 跨领域扩容：若当前裁剪工具集中缺少目标领域工具，请先调用 request_domain_tools 按需扩容。\n"
            "- 三维联动标记：在回复中提及具体实体时，请直接使用 零件 #1、草图 #0、运动体 #1、柔性体 #0、运动副 #0，用户点击后软件会自动在三维视口定位高亮并打开参数面板。\n"
            "- 闭环执行：当用户要求从零建模并仿真时，按几何或草图拉伸、网格或柔性体、运动体与运动副驱动力元及机电液、自由度诊断与求解、峰值结果汇总顺序自动串联工具完成，并用简洁清晰的 Markdown 表格汇报关键指标。\n"
            "- 回复文案保持工业软件严谨简洁风格，严禁使用括号、引号、书名号或反引号包裹中文名称与术语。");
    }

    QString LlmConfigStore::ensureFullStackSystemPrompt(const QString& rawPrompt)
    {
        const QString p = rawPrompt.trimmed();
        if (p.isEmpty())
            return defaultFullStackSystemPrompt();
        if (!p.contains(QLatin1String("geo_create_primitive")) && !p.contains(QLatin1String("sketch_create_2d_profile")))
            return p + QStringLiteral("\n\n全栈扩展工具集补充\n") + defaultFullStackSystemPrompt();
        return p;
    }

    QString LlmProviderConfig::maskedApiKey() const
    {
        const QString k = apiKey.trimmed();
        if (k.isEmpty()) return QString();
        if (k.size() <= 8) return QString(k.size(), QLatin1Char('*'));
        return k.left(4) + QString(12, QLatin1Char('*')) + k.right(4);
    }

    QJsonObject LlmProviderConfig::toJson(bool maskKey) const
    {
        return QJsonObject{
            {QStringLiteral("providerName"), providerName},
            {QStringLiteral("baseUrl"),      baseUrl},
            {QStringLiteral("apiKey"),       maskKey ? maskedApiKey() : apiKey},
            {QStringLiteral("model"),        model},
            {QStringLiteral("apiMode"),      apiMode},
            {QStringLiteral("temperature"),  temperature},
            {QStringLiteral("maxTokens"),    maxTokens},
            {QStringLiteral("timeoutMs"),    timeoutMs},
            {QStringLiteral("anonymizeExternal"),   anonymizeExternal},
            {QStringLiteral("allowMcpAutoApprove"), allowMcpAutoApprove},
            {QStringLiteral("dynamicToolPruning"),  dynamicToolPruning},
            {QStringLiteral("forceOfflineEngine"),  forceOfflineEngine},
            {QStringLiteral("systemPrompt"), systemPrompt}
        };
    }

    LlmProviderConfig LlmProviderConfig::fromJson(const QJsonObject& obj)
    {
        LlmProviderConfig c;
        if (obj.contains(QStringLiteral("providerName"))) c.providerName = obj.value(QStringLiteral("providerName")).toString(c.providerName);
        if (obj.contains(QStringLiteral("baseUrl")))      c.baseUrl      = obj.value(QStringLiteral("baseUrl")).toString(c.baseUrl);
        if (obj.contains(QStringLiteral("apiKey")))       c.apiKey       = obj.value(QStringLiteral("apiKey")).toString();
        if (obj.contains(QStringLiteral("model")))        c.model        = obj.value(QStringLiteral("model")).toString(c.model);
        if (obj.contains(QStringLiteral("apiMode")))      c.apiMode      = obj.value(QStringLiteral("apiMode")).toString(c.apiMode);
        if (obj.contains(QStringLiteral("temperature")))  c.temperature  = obj.value(QStringLiteral("temperature")).toDouble(c.temperature);
        if (obj.contains(QStringLiteral("maxTokens")))    c.maxTokens    = obj.value(QStringLiteral("maxTokens")).toInt(c.maxTokens);
        if (obj.contains(QStringLiteral("timeoutMs")))    c.timeoutMs    = obj.value(QStringLiteral("timeoutMs")).toInt(c.timeoutMs);
        if (obj.contains(QStringLiteral("anonymizeExternal")))   c.anonymizeExternal   = obj.value(QStringLiteral("anonymizeExternal")).toBool(c.anonymizeExternal);
        if (obj.contains(QStringLiteral("allowMcpAutoApprove"))) c.allowMcpAutoApprove = obj.value(QStringLiteral("allowMcpAutoApprove")).toBool(c.allowMcpAutoApprove);
        if (obj.contains(QStringLiteral("dynamicToolPruning")))  c.dynamicToolPruning  = obj.value(QStringLiteral("dynamicToolPruning")).toBool(c.dynamicToolPruning);
        if (obj.contains(QStringLiteral("forceOfflineEngine")))  c.forceOfflineEngine  = obj.value(QStringLiteral("forceOfflineEngine")).toBool(c.forceOfflineEngine);
        if (obj.contains(QStringLiteral("systemPrompt"))) c.systemPrompt = obj.value(QStringLiteral("systemPrompt")).toString();
        c.systemPrompt = LlmConfigStore::ensureFullStackSystemPrompt(c.systemPrompt);
        return c;
    }

    QJsonObject LlmProviderProfile::toJson(bool maskKey) const
    {
        return QJsonObject{
            {QStringLiteral("profileId"),        profileId},
            {QStringLiteral("displayName"),      displayName},
            {QStringLiteral("presetKind"),       presetKind},
            {QStringLiteral("updatedAtEpochMs"), updatedAtEpochMs},
            {QStringLiteral("config"),           config.toJson(maskKey)}
        };
    }

    LlmProviderProfile LlmProviderProfile::fromJson(const QJsonObject& obj)
    {
        LlmProviderProfile p;
        p.profileId        = obj.value(QStringLiteral("profileId")).toString().trimmed();
        p.displayName      = obj.value(QStringLiteral("displayName")).toString().trimmed();
        p.presetKind       = obj.value(QStringLiteral("presetKind")).toString(QStringLiteral("custom")).trimmed();
        p.updatedAtEpochMs = static_cast<qint64>(obj.value(QStringLiteral("updatedAtEpochMs")).toDouble(0.0));
        if (obj.value(QStringLiteral("config")).isObject())
            p.config = LlmProviderConfig::fromJson(obj.value(QStringLiteral("config")).toObject());
        else
            p.config = LlmProviderConfig::fromJson(obj);
        if (p.profileId.isEmpty())
            p.profileId = QStringLiteral("prof_") + QUuid::createUuid().toString(QUuid::Id128).left(12);
        if (p.displayName.isEmpty())
            p.displayName = p.config.providerName.isEmpty() ? QStringLiteral("自定义模型配置") : p.config.providerName;
        return p;
    }

    const LlmProviderProfile* LlmProfileRegistry::findProfile(const QString& id) const
    {
        for (const auto& p : profiles)
        {
            if (p.profileId == id)
                return &p;
        }
        return nullptr;
    }

    LlmProviderProfile* LlmProfileRegistry::findProfileMutable(const QString& id)
    {
        for (auto& p : profiles)
        {
            if (p.profileId == id)
                return &p;
        }
        return nullptr;
    }

    const LlmProviderProfile* LlmProfileRegistry::activeProfile() const
    {
        if (const auto* hit = findProfile(activeProfileId))
            return hit;
        return profiles.isEmpty() ? nullptr : &profiles.front();
    }

    namespace
    {
        QString& customStorageRootSlot()
        {
            static QString s_customRoot;
            return s_customRoot;
        }

        LlmProviderConfig applyEnvironmentFallback(LlmProviderConfig cfg)
        {
            if (cfg.forceOfflineEngine)
                return cfg;
            const QString envUrl   = qEnvironmentVariable("MXSIM_LLM_BASE_URL", qEnvironmentVariable("OPENAI_BASE_URL"));
            const QString envKey   = qEnvironmentVariable("MXSIM_LLM_API_KEY",  qEnvironmentVariable("OPENAI_API_KEY"));
            const QString envModel = qEnvironmentVariable("MXSIM_LLM_MODEL");
            if (cfg.apiKey.trimmed().isEmpty() && !envKey.trimmed().isEmpty())
                cfg.apiKey = envKey.trimmed();
            if (!envUrl.trimmed().isEmpty() && (cfg.apiKey == envKey.trimmed() || cfg.baseUrl.isEmpty()))
                cfg.baseUrl = envUrl.trimmed();
            if (!envModel.trimmed().isEmpty() && cfg.apiKey == envKey.trimmed())
                cfg.model = envModel.trimmed();
            cfg.systemPrompt = LlmConfigStore::ensureFullStackSystemPrompt(cfg.systemPrompt);
            return cfg;
        }

        bool writeAtomicJsonFile(const QString& filePath, const QJsonObject& rootObj, QString* errorOut)
        {
            QDir().mkpath(QFileInfo(filePath).absolutePath());
            QSaveFile sf(filePath);
            if (!sf.open(QIODevice::WriteOnly | QIODevice::Truncate))
            {
                if (errorOut)
                    *errorOut = QStringLiteral("无法打开配置文件写入: %1").arg(filePath);
                return false;
            }
            sf.write(QJsonDocument(rootObj).toJson(QJsonDocument::Indented));
            if (!sf.commit())
            {
                if (errorOut)
                    *errorOut = QStringLiteral("无法原子提交配置文件: %1").arg(filePath);
                return false;
            }
            return true;
        }
    } // namespace

    void LlmConfigStore::setStorageRootForTesting(const QString& customRootDir)
    {
        customStorageRootSlot() = customRootDir.trimmed();
    }

    QString LlmConfigStore::storageDirectoryPath()
    {
        const QString custom = customStorageRootSlot();
        if (!custom.isEmpty())
            return QDir::cleanPath(custom);
        QString base = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
        if (base.isEmpty())
            base = QDir::homePath();
        return QDir::cleanPath(base + QStringLiteral("/MxSim/MxSimMotion"));
    }

    QString LlmConfigStore::configFilePath()
    {
        return QDir::cleanPath(storageDirectoryPath() + QStringLiteral("/llm_config.json"));
    }

    QString LlmConfigStore::profilesFilePath()
    {
        return QDir::cleanPath(storageDirectoryPath() + QStringLiteral("/llm_profiles.json"));
    }

    QVector<LlmProviderPreset> LlmConfigStore::providerPresets()
    {
        return {
            {QStringLiteral("offline_local"),
             QStringLiteral("本地离线内核引擎 · 免密钥"),
             QStringLiteral("本地离线内核引擎"),
             QStringLiteral("MxSim Local Kernel"),
             QString(),
             QStringLiteral("local-deterministic-v2"),
             QStringLiteral("auto"),
             true},
            {QStringLiteral("deepseek"),
             QStringLiteral("DeepSeek 云端接口"),
             QStringLiteral("DeepSeek-V3 / R1"),
             QStringLiteral("DeepSeek"),
             QStringLiteral("https://api.deepseek.com/v1"),
             QStringLiteral("deepseek-chat"),
             QStringLiteral("chat_completions"),
             false},
            {QStringLiteral("qwen"),
             QStringLiteral("通义千问 DashScope"),
             QStringLiteral("通义千问 Qwen-Plus"),
             QStringLiteral("DashScope Qwen"),
             QStringLiteral("https://dashscope.aliyuncs.com/compatible-mode/v1"),
             QStringLiteral("qwen-plus"),
             QStringLiteral("chat_completions"),
             false},
            {QStringLiteral("siliconflow"),
             QStringLiteral("硅基流动 SiliconFlow"),
             QStringLiteral("SiliconFlow 云端"),
             QStringLiteral("SiliconFlow"),
             QStringLiteral("https://api.siliconflow.cn/v1"),
             QStringLiteral("deepseek-ai/DeepSeek-V3"),
             QStringLiteral("chat_completions"),
             false},
            {QStringLiteral("openai"),
             QStringLiteral("OpenAI 标准兼容接口"),
             QStringLiteral("OpenAI 兼容云端"),
             QStringLiteral("OpenAI Compatible"),
             QStringLiteral("https://api.openai.com/v1"),
             QStringLiteral("gpt-4o-mini"),
             QStringLiteral("auto"),
             false},
            {QStringLiteral("ollama"),
             QStringLiteral("本地 Ollama · 离线私有"),
             QStringLiteral("本地 Ollama"),
             QStringLiteral("Ollama Local"),
             QStringLiteral("http://127.0.0.1:11434/v1"),
             QStringLiteral("qwen2.5:14b"),
             QStringLiteral("chat_completions"),
             false},
            {QStringLiteral("vllm"),
             QStringLiteral("企业内网 vLLM / SGLang"),
             QStringLiteral("企业内网 vLLM"),
             QStringLiteral("Intranet vLLM"),
             QStringLiteral("http://127.0.0.1:8000/v1"),
             QStringLiteral("Qwen2.5-32B-Instruct"),
             QStringLiteral("chat_completions"),
             false},
            {QStringLiteral("custom"),
             QStringLiteral("自定义兼容服务"),
             QStringLiteral("自定义模型配置"),
             QStringLiteral("Custom LLM"),
             QStringLiteral("https://api.openai.com/v1"),
             QStringLiteral("gpt-4o-mini"),
             QStringLiteral("auto"),
             false}
        };
    }

    LlmProviderProfile LlmConfigStore::makeProfileFromPreset(const QString& presetKind,
                                                             const QString& customDisplayName)
    {
        const auto presets = providerPresets();
        LlmProviderPreset chosen = presets.last();
        for (const auto& pr : presets)
        {
            if (pr.presetKind == presetKind)
            {
                chosen = pr;
                break;
            }
        }

        LlmProviderProfile prof;
        prof.profileId = (chosen.presetKind == QLatin1String("offline_local"))
            ? QStringLiteral("builtin_offline_local")
            : (QStringLiteral("prof_") + QUuid::createUuid().toString(QUuid::Id128).left(12));
        prof.presetKind       = chosen.presetKind;
        prof.displayName      = customDisplayName.trimmed().isEmpty() ? chosen.defaultDisplayName : customDisplayName.trimmed();
        prof.updatedAtEpochMs = QDateTime::currentMSecsSinceEpoch();
        prof.config.providerName       = chosen.providerName;
        prof.config.baseUrl            = chosen.baseUrl;
        prof.config.model              = chosen.defaultModel;
        prof.config.apiMode            = chosen.apiMode;
        prof.config.forceOfflineEngine = chosen.forceOffline;
        prof.config.systemPrompt       = defaultFullStackSystemPrompt();
        return prof;
    }

    LlmProfileRegistry LlmConfigStore::loadRegistry()
    {
        LlmProfileRegistry reg;

        QFile pf(profilesFilePath());
        if (pf.exists() && pf.open(QIODevice::ReadOnly))
        {
            const QJsonDocument doc = QJsonDocument::fromJson(pf.readAll());
            if (doc.isObject())
            {
                const QJsonObject root = doc.object();
                reg.schemaVersion   = root.value(QStringLiteral("schemaVersion")).toInt(2);
                reg.activeProfileId = root.value(QStringLiteral("activeProfileId")).toString().trimmed();
                for (const auto& v : root.value(QStringLiteral("profiles")).toArray())
                {
                    if (v.isObject())
                        reg.profiles.push_back(LlmProviderProfile::fromJson(v.toObject()));
                }
            }
        }

        if (reg.profiles.isEmpty())
        {
            // 自动迁移历史单文件 llm_config.json，同时预置离线内核档与常用模板档
            LlmProviderProfile offlineProf = makeProfileFromPreset(QStringLiteral("offline_local"));
            offlineProf.profileId = QStringLiteral("builtin_offline_local");

            bool hasLegacySingle = false;
            LlmProviderConfig legacyCfg;
            legacyCfg.systemPrompt = defaultFullStackSystemPrompt();

            QFile lf(configFilePath());
            if (!lf.exists() && customStorageRootSlot().isEmpty())
            {
                QString base = QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation);
                if (base.isEmpty()) base = QDir::homePath();
                const QString oldPipe = QDir::cleanPath(base + QStringLiteral("/MxSim/MxSimPipe/llm_config.json"));
                if (QFileInfo::exists(oldPipe))
                    lf.setFileName(oldPipe);
            }
            if (lf.exists() && lf.open(QIODevice::ReadOnly))
            {
                const QJsonDocument ldoc = QJsonDocument::fromJson(lf.readAll());
                if (ldoc.isObject())
                {
                    legacyCfg = LlmProviderConfig::fromJson(ldoc.object());
                    hasLegacySingle = true;
                }
            }
            legacyCfg = applyEnvironmentFallback(legacyCfg);

            reg.profiles.push_back(offlineProf);

            if (hasLegacySingle || legacyCfg.isConfigured())
            {
                LlmProviderProfile migrated;
                migrated.profileId        = QStringLiteral("prof_migrated_default");
                migrated.presetKind       = legacyCfg.isLocalEndpoint() ? QStringLiteral("ollama") : QStringLiteral("openai");
                migrated.displayName      = legacyCfg.providerName.trimmed().isEmpty()
                    ? QStringLiteral("默认模型配置")
                    : QStringLiteral("%1 · %2").arg(legacyCfg.providerName.trimmed(), legacyCfg.model.trimmed());
                migrated.config           = legacyCfg;
                migrated.updatedAtEpochMs = QDateTime::currentMSecsSinceEpoch();
                reg.profiles.push_back(migrated);
                reg.activeProfileId = migrated.profileId;
            }
            else
            {
                LlmProviderProfile dsProf = makeProfileFromPreset(QStringLiteral("deepseek"));
                LlmProviderProfile olProf = makeProfileFromPreset(QStringLiteral("ollama"));
                reg.profiles.push_back(dsProf);
                reg.profiles.push_back(olProf);
                reg.activeProfileId = offlineProf.profileId;
            }
        }

        if (!reg.findProfile(reg.activeProfileId) && !reg.profiles.isEmpty())
            reg.activeProfileId = reg.profiles.front().profileId;

        return reg;
    }

    bool LlmConfigStore::saveRegistry(const LlmProfileRegistry& registry, QString* errorOut)
    {
        LlmProfileRegistry clean = registry;
        if (clean.profiles.isEmpty())
            clean.profiles.push_back(makeProfileFromPreset(QStringLiteral("offline_local")));
        if (!clean.findProfile(clean.activeProfileId))
            clean.activeProfileId = clean.profiles.front().profileId;

        QJsonArray arr;
        for (const auto& p : clean.profiles)
            arr.push_back(p.toJson(false));

        const QJsonObject root{
            {QStringLiteral("schemaVersion"),   2},
            {QStringLiteral("activeProfileId"), clean.activeProfileId},
            {QStringLiteral("profiles"),        arr}
        };
        if (!writeAtomicJsonFile(profilesFilePath(), root, errorOut))
            return false;

        if (const auto* act = clean.activeProfile())
        {
            QString subErr;
            writeAtomicJsonFile(configFilePath(), act->config.toJson(false), &subErr);
        }
        return true;
    }

    LlmProviderProfile LlmConfigStore::activeProfile()
    {
        LlmProfileRegistry reg = loadRegistry();
        if (const auto* act = reg.activeProfile())
        {
            LlmProviderProfile copy = *act;
            copy.config = applyEnvironmentFallback(copy.config);
            return copy;
        }
        return makeProfileFromPreset(QStringLiteral("offline_local"));
    }

    bool LlmConfigStore::setActiveProfileId(const QString& profileId, QString* errorOut)
    {
        LlmProfileRegistry reg = loadRegistry();
        if (!reg.findProfile(profileId))
        {
            if (errorOut) *errorOut = QStringLiteral("未找到指定配置档: %1").arg(profileId);
            return false;
        }
        reg.activeProfileId = profileId;
        return saveRegistry(reg, errorOut);
    }

    QString LlmConfigStore::upsertProfile(const LlmProviderProfile& profile,
                                          bool makeActive,
                                          QString* errorOut)
    {
        LlmProfileRegistry reg = loadRegistry();
        LlmProviderProfile item = profile;
        if (item.profileId.trimmed().isEmpty())
            item.profileId = QStringLiteral("prof_") + QUuid::createUuid().toString(QUuid::Id128).left(12);
        if (item.displayName.trimmed().isEmpty())
            item.displayName = item.config.providerName.isEmpty() ? QStringLiteral("模型配置") : item.config.providerName;
        item.config.systemPrompt = ensureFullStackSystemPrompt(item.config.systemPrompt);
        item.updatedAtEpochMs    = QDateTime::currentMSecsSinceEpoch();

        if (auto* existing = reg.findProfileMutable(item.profileId))
            *existing = item;
        else
            reg.profiles.push_back(item);

        if (makeActive || reg.activeProfileId.isEmpty())
            reg.activeProfileId = item.profileId;

        if (!saveRegistry(reg, errorOut))
            return QString();
        return item.profileId;
    }

    QString LlmConfigStore::duplicateProfile(const QString& sourceProfileId, QString* errorOut)
    {
        const LlmProfileRegistry reg = loadRegistry();
        const LlmProviderProfile* src = reg.findProfile(sourceProfileId);
        if (!src)
        {
            if (errorOut) *errorOut = QStringLiteral("未找到待复制的配置档");
            return QString();
        }
        LlmProviderProfile copy = *src;
        copy.profileId        = QStringLiteral("prof_") + QUuid::createUuid().toString(QUuid::Id128).left(12);
        copy.displayName      = src->displayName + QStringLiteral(" · 副本");
        copy.updatedAtEpochMs = QDateTime::currentMSecsSinceEpoch();
        return upsertProfile(copy, false, errorOut);
    }

    bool LlmConfigStore::deleteProfile(const QString& profileId, QString* errorOut)
    {
        LlmProfileRegistry reg = loadRegistry();
        if (reg.profiles.size() <= 1)
        {
            if (errorOut) *errorOut = QStringLiteral("至少需要保留一个模型配置档");
            return false;
        }
        int foundIdx = -1;
        for (int i = 0; i < reg.profiles.size(); ++i)
        {
            if (reg.profiles[i].profileId == profileId)
            {
                foundIdx = i;
                break;
            }
        }
        if (foundIdx < 0)
        {
            if (errorOut) *errorOut = QStringLiteral("未找到待删除的配置档");
            return false;
        }
        reg.profiles.removeAt(foundIdx);
        if (reg.activeProfileId == profileId)
            reg.activeProfileId = reg.profiles.front().profileId;
        return saveRegistry(reg, errorOut);
    }

    LlmProviderConfig LlmConfigStore::load()
    {
        return activeProfile().config;
    }

    bool LlmConfigStore::save(const LlmProviderConfig& cfg, QString* errorOut)
    {
        LlmProfileRegistry reg = loadRegistry();
        if (auto* act = reg.findProfileMutable(reg.activeProfileId))
        {
            act->config = cfg;
            act->config.systemPrompt = ensureFullStackSystemPrompt(act->config.systemPrompt);
            act->updatedAtEpochMs = QDateTime::currentMSecsSinceEpoch();
            if (act->profileId == QLatin1String("builtin_offline_local") && !cfg.forceOfflineEngine && cfg.isConfigured())
            {
                // 若用户直接通过兼容接口向离线默认档写入了在线配置，自动新建并激活在线配置档，保留离线档不丢失
                LlmProviderProfile onlineProf;
                onlineProf.profileId        = QStringLiteral("prof_") + QUuid::createUuid().toString(QUuid::Id128).left(12);
                onlineProf.displayName      = cfg.providerName.isEmpty() ? QStringLiteral("在线模型配置") : cfg.providerName;
                onlineProf.presetKind       = cfg.isLocalEndpoint() ? QStringLiteral("ollama") : QStringLiteral("openai");
                onlineProf.config           = cfg;
                onlineProf.config.systemPrompt = ensureFullStackSystemPrompt(cfg.systemPrompt);
                onlineProf.updatedAtEpochMs = QDateTime::currentMSecsSinceEpoch();
                // 还原内置离线档
                *act = makeProfileFromPreset(QStringLiteral("offline_local"));
                reg.profiles.push_back(onlineProf);
                reg.activeProfileId = onlineProf.profileId;
            }
        }
        else
        {
            LlmProviderProfile prof;
            prof.profileId   = QStringLiteral("prof_default");
            prof.displayName = cfg.providerName.isEmpty() ? QStringLiteral("默认配置") : cfg.providerName;
            prof.config      = cfg;
            prof.config.systemPrompt = ensureFullStackSystemPrompt(cfg.systemPrompt);
            prof.updatedAtEpochMs = QDateTime::currentMSecsSinceEpoch();
            reg.profiles.push_back(prof);
            reg.activeProfileId = prof.profileId;
        }
        return saveRegistry(reg, errorOut);
    }

    QString LlmClient::buildEndpointUrl(const QString& baseUrl, const QString& endpointSuffix)
    {
        QString u = baseUrl.trimmed();
        while (u.endsWith(QLatin1Char('/'))) u.chop(1);
        if (u.isEmpty()) return endpointSuffix;

        if (endpointSuffix.endsWith(QLatin1String("/models"), Qt::CaseInsensitive))
        {
            if (u.endsWith(QLatin1String("/chat/completions"), Qt::CaseInsensitive)) u.chop(17);
            else if (u.endsWith(QLatin1String("/responses"), Qt::CaseInsensitive))  u.chop(10);
            while (u.endsWith(QLatin1Char('/'))) u.chop(1);
        }
        else if (u.endsWith(QLatin1String("/chat/completions"), Qt::CaseInsensitive) ||
                 u.endsWith(QLatin1String("/responses"), Qt::CaseInsensitive))
        {
            return u;
        }

        QString suf = endpointSuffix;
        if (u.endsWith(QLatin1String("/v1"), Qt::CaseInsensitive) &&
            suf.startsWith(QLatin1String("/v1/"), Qt::CaseInsensitive))
        {
            suf = suf.mid(3);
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
        if (cfg.baseUrl.trimmed().isEmpty())
        {
            if (errorOut) *errorOut = QStringLiteral("请先填写接口地址。");
            return false;
        }

        const QString url = buildEndpointUrl(cfg.baseUrl, QStringLiteral("/v1/models"));
        if (endpointUsedOut) *endpointUsedOut = url;

        const HttpRawResult raw = winHttpRequestJson(
            QStringLiteral("GET"), url, cfg.apiKey, QByteArray(), std::min(cfg.timeoutMs, 20000));
        if (latencyMsOut) *latencyMsOut = raw.latencyMs;
        if (!raw.transportOk)
        {
            if (errorOut) *errorOut = raw.error;
            return false;
        }
        if (raw.httpStatus < 200 || raw.httpStatus >= 300)
        {
            if (errorOut) *errorOut = extractApiErrorMessage(raw.body, raw.httpStatus);
            return false;
        }

        QJsonParseError pe;
        const QJsonDocument doc = QJsonDocument::fromJson(raw.body, &pe);
        if (pe.error != QJsonParseError::NoError)
        {
            if (errorOut) *errorOut = QStringLiteral("模型列表响应非有效 JSON: %1").arg(QString::fromUtf8(raw.body.left(200)));
            return false;
        }

        QSet<QString> seen;
        auto collectArr = [&](const QJsonArray& arr) {
            for (const QJsonValue& v : arr)
            {
                QString id;
                if (v.isString()) id = v.toString().trimmed();
                else if (v.isObject())
                {
                    const QJsonObject o = v.toObject();
                    id = o.value(QStringLiteral("id")).toString().trimmed();
                    if (id.isEmpty()) id = o.value(QStringLiteral("name")).toString().trimmed();
                }
                if (!id.isEmpty() && !seen.contains(id))
                {
                    seen.insert(id);
                    outModels.push_back(id);
                }
            }
        };

        if (doc.isArray())
            collectArr(doc.array());
        else if (doc.isObject())
        {
            const QJsonObject root = doc.object();
            if (root.value(QStringLiteral("data")).isArray())       collectArr(root.value(QStringLiteral("data")).toArray());
            else if (root.value(QStringLiteral("models")).isArray()) collectArr(root.value(QStringLiteral("models")).toArray());
        }

        std::sort(outModels.begin(), outModels.end(), [](const QString& a, const QString& b) {
            return a.compare(b, Qt::CaseInsensitive) < 0;
        });

        if (outModels.isEmpty())
        {
            if (errorOut) *errorOut = QStringLiteral("接口返回成功但模型列表为空。");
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
        msgs.push_back(QJsonObject{
            {QStringLiteral("role"),    QStringLiteral("user")},
            {QStringLiteral("content"), QStringLiteral("Reply with OK and your model name in one short line.")}
        });

        LlmProviderConfig testCfg = cfg;
        testCfg.maxTokens = 64;
        testCfg.timeoutMs = std::min(cfg.timeoutMs, 25000);

        const LlmChatResponse r = chatWithTools(testCfg, msgs, QJsonArray());
        if (endpointUsedOut) *endpointUsedOut = r.endpointUsed;
        if (latencyMsOut)    *latencyMsOut    = r.latencyMs;
        if (!r.ok)
        {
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
        if (!cfg.isConfigured())
        {
            LlmChatResponse r;
            r.error = QStringLiteral("大模型尚未配置 API 端点、密钥或模型名称。");
            return r;
        }

        const QString mode = cfg.apiMode.trimmed().toLower();
        if (mode == QLatin1String("responses"))
            return callResponsesApi(cfg, messages, tools, streamCb);
        if (mode == QLatin1String("chat_completions"))
            return callChatCompletions(cfg, messages, tools, streamCb);

        const bool likelyCodexResponses = cfg.model.contains(QLatin1String("codex"), Qt::CaseInsensitive) ||
                                          cfg.model.contains(QLatin1String("-sol"), Qt::CaseInsensitive);
        if (likelyCodexResponses)
        {
            LlmChatResponse rResp = callResponsesApi(cfg, messages, tools, streamCb);
            if (rResp.ok) return rResp;
            LlmChatResponse rChat = callChatCompletions(cfg, messages, tools, streamCb);
            if (rChat.ok) return rChat;
            rResp.error = QStringLiteral("Responses 接口：%1 / Chat 接口：%2").arg(rResp.error, rChat.error);
            return rResp;
        }

        LlmChatResponse rChat = callChatCompletions(cfg, messages, tools, streamCb);
        if (rChat.ok) return rChat;
        if (rChat.httpStatus == 400 || rChat.httpStatus == 404 || rChat.httpStatus == 405 || rChat.httpStatus == 422)
        {
            LlmChatResponse rResp = callResponsesApi(cfg, messages, tools, streamCb);
            if (rResp.ok) return rResp;
            rChat.error = QStringLiteral("Chat 接口：%1 / Responses 接口：%2").arg(rChat.error, rResp.error);
        }
        return rChat;
    }

    QJsonObject LlmClient::makeVisionUserMessageFromImage(const QString& textPrompt,
                                                          const QImage& image,
                                                          QString* errorOut)
    {
        if (image.isNull())
        {
            if (errorOut) *errorOut = QStringLiteral("视口图像为空。");
            return {};
        }
        QImage scaled = image;
        if (scaled.width() > 1440)
            scaled = scaled.scaledToWidth(1440, Qt::SmoothTransformation);

        QByteArray pngBytes;
        QBuffer buf(&pngBytes);
        buf.open(QIODevice::WriteOnly);
        scaled.save(&buf, "PNG");
        const QString dataUri = QStringLiteral("data:image/png;base64,") + QString::fromLatin1(pngBytes.toBase64());

        QJsonArray content;
        content.push_back(QJsonObject{
            {QStringLiteral("type"), QStringLiteral("text")},
            {QStringLiteral("text"), textPrompt}
        });
        content.push_back(QJsonObject{
            {QStringLiteral("type"),      QStringLiteral("image_url")},
            {QStringLiteral("image_url"), QJsonObject{{QStringLiteral("url"), dataUri}}}
        });
        return QJsonObject{
            {QStringLiteral("role"),    QStringLiteral("user")},
            {QStringLiteral("content"), content}
        };
    }

    QJsonObject LlmClient::makeVisionUserMessage(const QString& textPrompt,
                                                 const QString& imagePath,
                                                 QString* errorOut)
    {
        QImage img(imagePath);
        if (img.isNull())
        {
            if (errorOut) *errorOut = QStringLiteral("无法读取图像文件: %1").arg(imagePath);
            return {};
        }
        return makeVisionUserMessageFromImage(textPrompt, img, errorOut);
    }
} // namespace MxXiaoMai
