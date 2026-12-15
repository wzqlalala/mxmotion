#pragma once

#include <QJsonArray>
#include <QJsonObject>
#include <QObject>
#include <QString>

#include <atomic>
#include <cstdint>
#include <functional>
#include <thread>

namespace MxXiaoMai
{
    // =========================================================================
    // MxXiaoMaiMcpBridge — 默认静默启动的本机 127.0.0.1 MCP/JSON-RPC 2.0 桥接服务
    // - 零额外 Qt DLL 依赖（基于 Windows 原生 Winsock2 回环监听，Win7/10/11 单包兼容）
    // - 启动自动生成 256-bit 随机 Bearer Token 并写入 %LOCALAPPDATA%\MxSim\Motion\mcp-runtime.json
    // - 严格校验 Authorization: Bearer <token>（缺省或错误一律返回 401）
    // - 支持 MCP 标准方法：initialize / tools/list / tools/call 以及 GET /health
    // =========================================================================
    class MxXiaoMaiMcpBridge final : public QObject
    {
        Q_OBJECT
    public:
        using ListToolsFn = std::function<QJsonArray()>;
        using CallToolFn  = std::function<QJsonObject(const QString& toolName,
                                                      const QJsonObject& arguments,
                                                      bool autoApproveHeader)>;

        explicit MxXiaoMaiMcpBridge(QObject* parent = nullptr);
        ~MxXiaoMaiMcpBridge() override;

        bool start(uint16_t preferredPort,
                   ListToolsFn listToolsFn,
                   CallToolFn callToolFn,
                   QString* outError = nullptr);
        void stop();

        bool isRunning() const noexcept { return m_running.load(); }
        uint16_t port() const noexcept { return m_port.load(); }
        QString endpointUrl() const;
        QString bearerToken() const { return m_token; }
        QString discoveryFilePath() const { return m_discoveryFile; }
        QString pidDiscoveryFilePath() const { return m_pidDiscoveryFile; }

        static QString defaultDiscoveryFilePath();

    private:
        void acceptLoop();
        void handleClientSocket(uintptr_t clientSock);
        void writeDiscoveryFiles(int toolCount);
        void removeDiscoveryFiles();

        ListToolsFn m_listToolsFn;
        CallToolFn  m_callToolFn;

        std::atomic<bool>     m_running{false};
        std::atomic<uint16_t> m_port{0};
        std::atomic<uintptr_t> m_listenSocket{static_cast<uintptr_t>(~0ull)};
        std::thread m_acceptThread;

        QString m_token;
        QString m_discoveryFile;
        QString m_pidDiscoveryFile;
    };
} // namespace MxXiaoMai
