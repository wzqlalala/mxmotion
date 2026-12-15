#pragma once

#include <QDate>
#include <QObject>
#include <QString>
#include <QStringList>
#include <QTcpSocket>
#include <QTimer>

#include <cstdint>
#include <vector>

namespace MxFoundation
{
    enum class LicenseMode : uint8_t
    {
        Unlicensed = 0,
        StandaloneAes,      // 标准 14 字段 AES-256-CBC 单机许可证 (License/license.lic)
        StandaloneLegacyDes,// 兼容旧版 DES 单机许可证 (License/MxLicense.lic)
        FloatingNetwork,    // 浮动网络并发许可证 (Server_ip/server_info.txt 或 FloatLicense/floateServer.txt)
        EvaluationBuiltIn   // 本地受控研发评估授权
    };

    enum class LicenseStatus : uint8_t
    {
        Valid = 0,
        MissingFile = 1,
        MachineMismatch = 2,
        Expired = 3,
        NotYetValid = 4,
        ProductMismatch = 5,
        CorruptedFormat = 6,
        FloatingConnectFailed = 7,
        FloatingSeatExhausted = 8
    };

    struct LicenseStateInfo
    {
        LicenseStatus status = LicenseStatus::MissingFile;
        LicenseMode mode = LicenseMode::Unlicensed;
        QString licenseNumber;
        QString productName;
        QString licenseVersion;
        QString startDate;
        QString endDate;
        QString maintenanceEndDate;
        int remainingDays = 0;
        bool isPermanent = false;
        bool isSuperKey = false;
        int maxCores = 16;
        int maxSubprocesses = 4;
        int maxEquations = 500000;
        int floatingRemainingSeats = 0;
        QString floatingServerEndpoint;
        QString activeLicenseFilePath;
        QStringList enabledModules;
        QString statusSummary;
    };

    // 跨平台零外部加密库依赖（纯 C++17 标准 AES-256-CBC + 原生 DES + Qt5::Network 浮动客户端）许可证管理器
    // 同时支持 Windows 7/10/11 与银河麒麟 / 统信 UOS / 中科方德 / openEuler (x86_64 / ARM64 / LoongArch64)
    class MxLicenseManager : public QObject
    {
        Q_OBJECT
    public:
        static MxLicenseManager& instance();

        // 采集本机主机名与物理网卡特征码（无子进程黑框闪烁）
        static QString localHostName();
        static QStringList localMacAddressesNormalized(); // 大写无分隔 12 位十六进制，如 A4BB6D123456
        static QString localPrimaryMachineCode();         // 主机后缀4位 + 主网卡MAC，供激活申请使用
        static QStringList legacyHostMacTokens();         // 兼容旧版 mLicense host4+MAC 列表

        // 导出离线激活申请信息文件 (.licreq)
        static bool exportActivationRequestFile(const QString& targetFilePath, QString* outError = nullptr);

        // 纯 C++17 AES-256-CBC 14 字段标准许可证文件签发与校验（供交付包初始化及自动化回归测试使用）
        static QByteArray buildAes256LicenseBlob(const QString& licenseType,
                                                 const QString& macAddressOrWildcard,
                                                 const QString& projectName,
                                                 const QString& startDateIso,
                                                 const QString& endDateIso,
                                                 const QString& supportFunctionCsv,
                                                 int maxCores,
                                                 const QString& licenseNumber,
                                                 bool isSuper);

        static LicenseStateInfo verifyAes256LicenseFile(const QString& filePath);
        static LicenseStateInfo verifyLegacyDesLicenseFile(const QString& filePath);
        static QByteArray buildLegacyDesConfigureBlob();
        static QByteArray buildLegacyDesLicenseBlob(const QString& hostMacPart,
                                                    int useDays,
                                                    const QString& regDateIso);

        // 启动期自动级联校验：License/MxLicense.lic / License/license.lic -> Server_ip/server_info.txt / FloatLicense/floateServer.txt
        // 默认 ensureDefaultEvalIfMissing=false（严禁生产启动自动伪造本地许可文件）
        LicenseStateInfo initializeStartupLicense(const QString& appRootDir = QString(),
                                                  bool ensureDefaultEvalIfMissing = false);

        // 运行期实时重验磁盘单机许可证或浮动连接状态（文件被删除、替换或过期时即时失效）
        LicenseStateInfo revalidateCurrentLicense();

        // 导入并立即激活外部单机许可证文件 (.lic)，自动落盘至 <appRoot>/License/license.lic
        bool importAndActivateLicenseFile(const QString& sourceLicPath, QString& outMessage);

        // 浮动网络许可证服务器测试与签出
        bool testFloatingServer(const QString& hostIp,
                                uint16_t port,
                                QString& outMessage,
                                int* outRemainingDays = nullptr,
                                int* outRemainingSeats = nullptr);
        bool activateFloatingLicense(const QString& hostIp,
                                     uint16_t port,
                                     bool persistConfig,
                                     QString& outMessage);

        const LicenseStateInfo& currentState() const { return m_state; }
        bool isLicensed() const { return m_state.status == LicenseStatus::Valid; }
        bool hasModulePermission(const QString& moduleKey) const;

        static QString modeDisplayName(LicenseMode mode);
        static QString statusDisplayName(LicenseStatus status);
        QString shortBadgeText() const;
        QString licenseDirectoryPath() const;

    signals:
        void licenseStateChanged(const MxFoundation::LicenseStateInfo& newState);

    private:
        explicit MxLicenseManager(QObject* parent = nullptr);
        void setCurrentState(LicenseStateInfo next);
        void stopFloatingHeartbeat();
        void startFloatingHeartbeat(const QString& hostIp, uint16_t port, const QString& sessionUuid);

        QString m_appRootDir;
        LicenseStateInfo m_state;
        QTcpSocket* m_floatingSocket = nullptr;
        QTimer* m_heartbeatTimer = nullptr;
        QString m_floatingHost;
        uint16_t m_floatingPort = 0;
        QString m_sessionUuid;
    };
} // namespace MxFoundation
