#include "XiaoMai/MxXiaoMaiMcpBridge.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QRandomGenerator>
#include <QStandardPaths>

#include <algorithm>
#include <cstring>
#include <string>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <unistd.h>
#endif

namespace MxXiaoMai
{
    namespace
    {
        QString generate256BitHexToken()
        {
            QByteArray raw(32, Qt::Uninitialized);
            auto* rng = QRandomGenerator::system();
            for (int i = 0; i < 32; i += 4)
            {
                const quint32 v = rng->generate();
                std::memcpy(raw.data() + i, &v, 4);
            }
            return QString::fromLatin1(raw.toHex());
        }

#ifdef _WIN32
        using NativeSocket = SOCKET;
        using SockLenType  = int;

        bool isInvalidNativeSocket(NativeSocket s)
        {
            return s == INVALID_SOCKET;
        }

        bool isNativeSocketError(int rc)
        {
            return rc == SOCKET_ERROR;
        }

        void closeNativeSocket(NativeSocket s)
        {
            if (s != INVALID_SOCKET)
                ::closesocket(s);
        }
#else
        // 银河麒麟、统信 UOS 与 openEuler 等 Linux 平台 POSIX 套接字封装
        using NativeSocket = int;
        using SockLenType  = socklen_t;

        bool isInvalidNativeSocket(NativeSocket s)
        {
            return s < 0;
        }

        bool isNativeSocketError(int rc)
        {
            return rc < 0;
        }

        void closeNativeSocket(NativeSocket s)
        {
            if (s >= 0)
            {
                ::shutdown(s, SHUT_RDWR);
                ::close(s);
            }
        }
#endif

        void sendHttpResponse(NativeSocket sock, int statusCode, const char* statusText, const QByteArray& jsonBody)
        {
            QByteArray resp;
            resp.reserve(jsonBody.size() + 256);
            resp.append("HTTP/1.1 ");
            resp.append(QByteArray::number(statusCode));
            resp.append(' ');
            resp.append(statusText);
            resp.append("\r\nContent-Type: application/json; charset=utf-8\r\n");
            resp.append("Cache-Control: no-store\r\n");
            resp.append("Connection: close\r\n");
            resp.append("Content-Length: ");
            resp.append(QByteArray::number(jsonBody.size()));
            resp.append("\r\n\r\n");
            resp.append(jsonBody);

            int sent = 0;
            int sendFlags = 0;
#if !defined(_WIN32) && defined(MSG_NOSIGNAL)
            // 防止客户端提前断开连接触发 SIGPIPE 导致主界面进程退出
            sendFlags = MSG_NOSIGNAL;
#endif
            while (sent < resp.size())
            {
                const int n = static_cast<int>(::send(sock,
                                                      resp.constData() + sent,
                                                      static_cast<std::size_t>(resp.size() - sent),
                                                      sendFlags));
                if (n <= 0)
                {
#ifndef _WIN32
                    if (n < 0 && errno == EINTR)
                        continue;
#endif
                    break;
                }
                sent += n;
            }
        }
    } // namespace

    MxXiaoMaiMcpBridge::MxXiaoMaiMcpBridge(QObject* parent)
        : QObject(parent)
    {
    }

    MxXiaoMaiMcpBridge::~MxXiaoMaiMcpBridge()
    {
        stop();
    }

    QString MxXiaoMaiMcpBridge::defaultDiscoveryFilePath()
    {
        QString localApp = qEnvironmentVariable("LOCALAPPDATA");
        if (localApp.trimmed().isEmpty())
            localApp = QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation);
        if (localApp.trimmed().isEmpty())
            localApp = QDir::homePath();
        return QDir::cleanPath(localApp + QStringLiteral("/MxSim/Motion/mcp-runtime.json"));
    }

    QString MxXiaoMaiMcpBridge::endpointUrl() const
    {
        const uint16_t p = m_port.load();
        if (p == 0)
            return QString();
        return QStringLiteral("http://127.0.0.1:%1/mcp").arg(p);
    }

    bool MxXiaoMaiMcpBridge::start(uint16_t preferredPort,
                                   ListToolsFn listToolsFn,
                                   CallToolFn callToolFn,
                                   QString* outError)
    {
        if (m_running.load())
            return true;

        m_listToolsFn = std::move(listToolsFn);
        m_callToolFn  = std::move(callToolFn);

#ifdef _WIN32
        WSADATA wsa{};
        if (::WSAStartup(MAKEWORD(2, 2), &wsa) != 0)
        {
            if (outError) *outError = QStringLiteral("WSAStartup 失败");
            return false;
        }
#endif

        NativeSocket ls = ::socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
        if (isInvalidNativeSocket(ls))
        {
            if (outError) *outError = QStringLiteral("创建本地回环监听套接字失败");
            return false;
        }

#if !defined(_WIN32) && defined(FD_CLOEXEC)
        ::fcntl(ls, F_SETFD, FD_CLOEXEC);
#endif

        int opt = 1;
        ::setsockopt(ls, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&opt), sizeof(opt));

        sockaddr_in addr{};
        addr.sin_family = AF_INET;
        addr.sin_addr.s_addr = ::htonl(INADDR_LOOPBACK);
        addr.sin_port = ::htons(preferredPort);

        if (isNativeSocketError(::bind(ls, reinterpret_cast<sockaddr*>(&addr), sizeof(addr))))
        {
            // 若指定端口被占用，自动回退到操作系统分配的随机空闲端口
            if (preferredPort != 0)
            {
                addr.sin_port = 0;
                if (isNativeSocketError(::bind(ls, reinterpret_cast<sockaddr*>(&addr), sizeof(addr))))
                {
                    closeNativeSocket(ls);
                    if (outError) *outError = QStringLiteral("绑定 127.0.0.1 MCP 端口失败");
                    return false;
                }
            }
            else
            {
                closeNativeSocket(ls);
                if (outError) *outError = QStringLiteral("绑定 127.0.0.1 随机端口失败");
                return false;
            }
        }

        if (isNativeSocketError(::listen(ls, 16)))
        {
            closeNativeSocket(ls);
            if (outError) *outError = QStringLiteral("监听 127.0.0.1 MCP 套接字失败");
            return false;
        }

        sockaddr_in boundAddr{};
        SockLenType boundLen = sizeof(boundAddr);
        if (isNativeSocketError(::getsockname(ls, reinterpret_cast<sockaddr*>(&boundAddr), &boundLen)))
        {
            closeNativeSocket(ls);
            if (outError) *outError = QStringLiteral("获取绑定端口失败");
            return false;
        }

        m_token = generate256BitHexToken();
        m_port.store(::ntohs(boundAddr.sin_port));
        m_listenSocket.store(static_cast<uintptr_t>(ls));
        m_running.store(true);

        const int toolCount = m_listToolsFn ? m_listToolsFn().size() : 0;
        writeDiscoveryFiles(toolCount);

        m_acceptThread = std::thread([this] { acceptLoop(); });
        return true;
    }

    void MxXiaoMaiMcpBridge::stop()
    {
        const bool wasRunning = m_running.exchange(false);
        constexpr uintptr_t kInvalidRaw = static_cast<uintptr_t>(~0ull);
        const uintptr_t raw = m_listenSocket.exchange(kInvalidRaw);
        if (raw != kInvalidRaw)
            closeNativeSocket(static_cast<NativeSocket>(raw));
        if (m_acceptThread.joinable())
            m_acceptThread.join();

        if (wasRunning)
            removeDiscoveryFiles();
        m_port.store(0);
    }

    void MxXiaoMaiMcpBridge::writeDiscoveryFiles(int toolCount)
    {
        const qint64 pid = QCoreApplication::applicationPid();
        m_discoveryFile = defaultDiscoveryFilePath();
        const QFileInfo fi(m_discoveryFile);
        QDir().mkpath(fi.absolutePath());
        m_pidDiscoveryFile = QDir(fi.absolutePath()).filePath(QStringLiteral("mcp-runtime-%1.json").arg(pid));

        const QJsonObject payload{
            {QStringLiteral("pid"),          pid},
            {QStringLiteral("host"),         QStringLiteral("127.0.0.1")},
            {QStringLiteral("port"),         static_cast<int>(m_port.load())},
            {QStringLiteral("mcp_endpoint"), endpointUrl()},
            {QStringLiteral("health_url"),   QStringLiteral("http://127.0.0.1:%1/health").arg(m_port.load())},
            {QStringLiteral("token"),        m_token},
            {QStringLiteral("app_version"),  QStringLiteral("MxSim.Motion Next · XiaoMai v2")},
            {QStringLiteral("tool_count"),   toolCount},
            {QStringLiteral("started_at"),   QDateTime::currentDateTime().toString(Qt::ISODate)}
        };
        const QByteArray bytes = QJsonDocument(payload).toJson(QJsonDocument::Indented);

        for (const QString& path : {m_discoveryFile, m_pidDiscoveryFile})
        {
            QFile f(path);
            if (f.open(QIODevice::WriteOnly | QIODevice::Truncate))
            {
                f.write(bytes);
                f.close();
            }
        }
    }

    void MxXiaoMaiMcpBridge::removeDiscoveryFiles()
    {
        if (!m_pidDiscoveryFile.isEmpty())
            QFile::remove(m_pidDiscoveryFile);

        // 仅当默认发现文件中的 pid 与当前进程一致时才删除，避免误删新启动实例的文件
        if (!m_discoveryFile.isEmpty() && QFileInfo::exists(m_discoveryFile))
        {
            QFile f(m_discoveryFile);
            if (f.open(QIODevice::ReadOnly))
            {
                const QJsonDocument doc = QJsonDocument::fromJson(f.readAll());
                f.close();
                if (doc.isObject() &&
                    doc.object().value(QStringLiteral("pid")).toVariant().toLongLong() == QCoreApplication::applicationPid())
                {
                    QFile::remove(m_discoveryFile);
                }
            }
        }
    }

    void MxXiaoMaiMcpBridge::acceptLoop()
    {
        constexpr uintptr_t kInvalidRaw = static_cast<uintptr_t>(~0ull);
        while (m_running.load())
        {
            const uintptr_t raw = m_listenSocket.load();
            if (raw == kInvalidRaw)
                break;
            const NativeSocket ls = static_cast<NativeSocket>(raw);
            if (isInvalidNativeSocket(ls))
                break;

#ifndef _WIN32
            // 使用带短超时的 select 轮询可读事件，确保 Linux 下 stop() 时监听线程快速确定性退出
            if (ls >= 0 && ls < FD_SETSIZE)
            {
                fd_set rfds;
                FD_ZERO(&rfds);
                FD_SET(ls, &rfds);
                struct timeval tv{};
                tv.tv_sec  = 0;
                tv.tv_usec = 150000;
                const int sel = ::select(ls + 1, &rfds, nullptr, nullptr, &tv);
                if (sel == 0)
                    continue;
                if (sel < 0)
                {
                    if (errno == EINTR && m_running.load())
                        continue;
                    if (!m_running.load())
                        break;
                    continue;
                }
            }
#endif

            sockaddr_in cli{};
            SockLenType cliLen = sizeof(cli);
            NativeSocket cs = ::accept(ls, reinterpret_cast<sockaddr*>(&cli), &cliLen);
            if (isInvalidNativeSocket(cs))
            {
                if (!m_running.load())
                    break;
                continue;
            }
#if !defined(_WIN32) && defined(FD_CLOEXEC)
            ::fcntl(cs, F_SETFD, FD_CLOEXEC);
#endif
            handleClientSocket(static_cast<uintptr_t>(cs));
            closeNativeSocket(cs);
        }
    }

    void MxXiaoMaiMcpBridge::handleClientSocket(uintptr_t clientSock)
    {
        NativeSocket cs = static_cast<NativeSocket>(clientSock);
        if (isInvalidNativeSocket(cs))
            return;
#ifdef _WIN32
        DWORD rcvTimeoutMs = 5000;
        ::setsockopt(cs, SOL_SOCKET, SO_RCVTIMEO, reinterpret_cast<const char*>(&rcvTimeoutMs), sizeof(rcvTimeoutMs));
        ::setsockopt(cs, SOL_SOCKET, SO_SNDTIMEO, reinterpret_cast<const char*>(&rcvTimeoutMs), sizeof(rcvTimeoutMs));
#else
        struct timeval tv{};
        tv.tv_sec  = 5;
        tv.tv_usec = 0;
        ::setsockopt(cs, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
        ::setsockopt(cs, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));
#endif

        QByteArray rawReq;
        char buf[4096];
        int headerEnd = -1;
        int contentLength = 0;

        while (rawReq.size() < 2 * 1024 * 1024)
        {
            const int n = static_cast<int>(::recv(cs, buf, sizeof(buf), 0));
            if (n <= 0)
            {
#ifndef _WIN32
                if (n < 0 && errno == EINTR)
                    continue;
#endif
                break;
            }
            rawReq.append(buf, n);
            if (headerEnd < 0)
            {
                headerEnd = rawReq.indexOf("\r\n\r\n");
                if (headerEnd >= 0)
                {
                    const QList<QByteArray> hdrLines = rawReq.left(headerEnd).split('\n');
                    for (const QByteArray& line : hdrLines)
                    {
                        const QByteArray low = line.trimmed().toLower();
                        if (low.startsWith("content-length:"))
                            contentLength = low.mid(15).trimmed().toInt();
                    }
                }
            }
            if (headerEnd >= 0 && rawReq.size() >= headerEnd + 4 + contentLength)
                break;
        }

        if (headerEnd < 0)
        {
            sendHttpResponse(cs, 400, "Bad Request", QByteArrayLiteral("{\"error\":\"Malformed HTTP request\"}"));
            return;
        }

        const QByteArray headerBlock = rawReq.left(headerEnd);
        const QByteArray bodyBytes   = rawReq.mid(headerEnd + 4, contentLength);
        const QList<QByteArray> lines = headerBlock.split('\n');
        if (lines.isEmpty())
        {
            sendHttpResponse(cs, 400, "Bad Request", QByteArrayLiteral("{\"error\":\"Empty request line\"}"));
            return;
        }

        const QList<QByteArray> reqParts = lines.first().trimmed().split(' ');
        const QByteArray method = reqParts.size() >= 1 ? reqParts[0].toUpper() : QByteArray();
        const QByteArray path   = reqParts.size() >= 2 ? reqParts[1] : QByteArray();

        QString authHeader;
        bool autoApproveHeader = false;
        for (int i = 1; i < lines.size(); ++i)
        {
            const int colon = lines[i].indexOf(':');
            if (colon <= 0) continue;
            const QByteArray hk = lines[i].left(colon).trimmed().toLower();
            const QByteArray hv = lines[i].mid(colon + 1).trimmed();
            if (hk == "authorization")
                authHeader = QString::fromUtf8(hv);
            else if (hk == "x-mxsim-autoapprove")
                autoApproveHeader = (hv == "1" || hv.toLower() == "true");
        }

        // 强制 Bearer Token 鉴权
        if (authHeader != QStringLiteral("Bearer ") + m_token)
        {
            sendHttpResponse(cs, 401, "Unauthorized", QByteArrayLiteral("{\"error\":\"Unauthorized: missing or invalid Bearer token\"}"));
            return;
        }

        if (method == "GET" && path == "/health")
        {
            const QJsonObject okObj{
                {QStringLiteral("ok"),      true},
                {QStringLiteral("service"), QStringLiteral("MxSim.XiaoMai.McpBridge")},
                {QStringLiteral("port"),    static_cast<int>(m_port.load())},
                {QStringLiteral("pid"),     QCoreApplication::applicationPid()}
            };
            sendHttpResponse(cs, 200, "OK", QJsonDocument(okObj).toJson(QJsonDocument::Compact));
            return;
        }

        if (method == "POST" && (path == "/mcp" || path == "/rpc"))
        {
            QJsonParseError pe;
            const QJsonDocument reqDoc = QJsonDocument::fromJson(bodyBytes, &pe);
            if (pe.error != QJsonParseError::NoError || !reqDoc.isObject())
            {
                const QJsonObject errObj{
                    {QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
                    {QStringLiteral("id"),      QJsonValue::Null},
                    {QStringLiteral("error"),   QJsonObject{{QStringLiteral("code"), -32700}, {QStringLiteral("message"), QStringLiteral("Parse error")}}}
                };
                sendHttpResponse(cs, 400, "Bad Request", QJsonDocument(errObj).toJson(QJsonDocument::Compact));
                return;
            }

            const QJsonObject rpc = reqDoc.object();
            const QJsonValue reqId = rpc.value(QStringLiteral("id"));
            const QString rpcMethod = rpc.value(QStringLiteral("method")).toString();
            const QJsonObject rpcParams = rpc.value(QStringLiteral("params")).toObject();

            if (rpcMethod == QLatin1String("initialize"))
            {
                const QJsonObject res{
                    {QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
                    {QStringLiteral("id"),      reqId},
                    {QStringLiteral("result"), QJsonObject{
                        {QStringLiteral("protocolVersion"), QStringLiteral("2025-03-26")},
                        {QStringLiteral("serverInfo"), QJsonObject{
                            {QStringLiteral("name"),    QStringLiteral("MxSim.XiaoMai.McpBridge")},
                            {QStringLiteral("version"), QStringLiteral("2.0.0")}
                        }},
                        {QStringLiteral("capabilities"), QJsonObject{
                            {QStringLiteral("tools"), QJsonObject{{QStringLiteral("listChanged"), false}}}
                        }}
                    }}
                };
                sendHttpResponse(cs, 200, "OK", QJsonDocument(res).toJson(QJsonDocument::Compact));
                return;
            }

            if (rpcMethod == QLatin1String("tools/list"))
            {
                const QJsonArray tools = m_listToolsFn ? m_listToolsFn() : QJsonArray();
                const QJsonObject res{
                    {QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
                    {QStringLiteral("id"),      reqId},
                    {QStringLiteral("result"),  QJsonObject{{QStringLiteral("tools"), tools}}}
                };
                sendHttpResponse(cs, 200, "OK", QJsonDocument(res).toJson(QJsonDocument::Compact));
                return;
            }

            if (rpcMethod == QLatin1String("tools/call"))
            {
                const QString toolName = rpcParams.value(QStringLiteral("name")).toString();
                const QJsonObject toolArgs = rpcParams.value(QStringLiteral("arguments")).toObject();
                const QJsonObject result = m_callToolFn
                    ? m_callToolFn(toolName, toolArgs, autoApproveHeader)
                    : QJsonObject{{QStringLiteral("ok"), false}, {QStringLiteral("error"), QStringLiteral("No tool executor bound")}};

                const QJsonObject res{
                    {QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
                    {QStringLiteral("id"),      reqId},
                    {QStringLiteral("result"),  result}
                };
                sendHttpResponse(cs, 200, "OK", QJsonDocument(res).toJson(QJsonDocument::Compact));
                return;
            }

            const QJsonObject unknownRes{
                {QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
                {QStringLiteral("id"),      reqId},
                {QStringLiteral("error"),   QJsonObject{
                    {QStringLiteral("code"), -32601},
                    {QStringLiteral("message"), QStringLiteral("Method not found: %1").arg(rpcMethod)}
                }}
            };
            sendHttpResponse(cs, 200, "OK", QJsonDocument(unknownRes).toJson(QJsonDocument::Compact));
            return;
        }

        sendHttpResponse(cs, 404, "Not Found", QByteArrayLiteral("{\"error\":\"Endpoint not found\"}"));
    }
} // namespace MxXiaoMai
