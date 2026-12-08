#pragma once
#pragma execution_character_set("utf-8")

#include "MotionBaseCompat.h"
#include "NativeMotionSolver.h"

#include <QString>
#include <QStringList>
#include <QVector>

#include <functional>
#include <vector>

namespace ModelData { class mModelData; }

namespace MxMotionExt
{
    struct MotionModelRecord;

    /**
     * @brief 模型内可用于联合仿真输入/输出绑定的候选信号通道
     */
    struct MX_EXT_MOTION_EXPORT CosimChannelCandidate
    {
        QString bindingKey;          ///< 稳定绑定键，例如 "inverters:1:Command" / "sensors:1:Value"
        QString suggestedPortName;   ///< 合法 MATLAB 标识符，例如 "u1_inv1_cmd" / "y1_sen1_val"
        QString displayLabel;        ///< 界面展示中文标签
        QString unit;                ///< 物理量单位
        double defaultInitialValue = 0.0;
    };

    /**
     * @brief 单个联合仿真端口定义（Plant Input u 或 Plant Output y）
     */
    struct MX_EXT_MOTION_EXPORT CosimPortSpec
    {
        QString portName;            ///< Simulink 端口标识符
        QString bindingKey;          ///< 三维对象通道键
        double scale = 1.0;          ///< 缩放系数（Input: u_motion = u_sim * scale + offset; Output: y_sim = y_motion * scale + offset）
        double offset = 0.0;         ///< 偏移量
        QString unit;                ///< 单位
        double initialValue = 0.0;   ///< t=0 初始输入或默认兜底值
        QString description;         ///< 中文说明
    };

    /**
     * @brief 跨进程 TCP 联合仿真会话与 Simulink 导出配置
     */
    struct MX_EXT_MOTION_EXPORT CosimSessionConfig
    {
        QString name = QStringLiteral("Simulink_联合仿真");
        QString host = QStringLiteral("127.0.0.1");
        int tcpPort = 50009;                 ///< 0 表示由操作系统自动分配空闲端口
        double commStepSec = 0.01;           ///< Simulink <-> 多体通信步长 (s)
        int scenarioId = -1;                 ///< 关联求解方案 ID（-1 表示当前激活方案）
        double timeoutSec = 90.0;            ///< 等待 Simulink 连接与单步响应超时 (s)
        bool autoLaunchFromSimulink = true;  ///< Simulink 点 Run 时若本地未监听则自动后台拉起 MxMotion
        QVector<CosimPortSpec> inputs;       ///< Plant Inputs u (Simulink -> 多体)
        QVector<CosimPortSpec> outputs;      ///< Plant Outputs y (多体 -> Simulink)
    };

    /**
     * @brief Simulink 联合仿真工程包导出产物路径清单
     */
    struct MX_EXT_MOTION_EXPORT SimulinkPackageExportResult
    {
        QString exportDir;
        QString filePrefix;
        QString plantJsonPath;      ///< 独立多体工程快照 <prefix>_plant.motion.json
        QString configMPath;        ///< MATLAB 参数与端口配置 <prefix>_cosim_config.m
        QString sfuncMPath;         ///< 跨版本免编译 Level-2 S-Function mxmotion_cosim_sfunc.m
        QString builderMPath;       ///< 一键自动生成 Simulink 子系统与框图 create_<prefix>_simulink_model.m
        QString quickTestMPath;     ///< 纯 MATLAB 命令行闭环测试脚本 run_<prefix>_cosim_test.m
    };

    /**
     * @brief 实时 TCP 联合仿真运行期回调（供 GUI 进度窗、三维实时动画刷新与无头服务共用）
     */
    struct MX_EXT_MOTION_EXPORT CosimRuntimeCallbacks
    {
        std::function<bool()> stopRequested;
        std::function<void(int actualPort)> onListening;
        std::function<void(const QString& peerAddress)> onClientConnected;
        std::function<void(double simTime,
                           int commSteps,
                           const std::vector<double>& currentU,
                           const std::vector<double>& currentY,
                           const MotionOcc::RigidFrame& liveFrame)> onCommStep;
        std::function<void(double fraction)> onProgress;
    };

    using CosimControllerLaw = std::function<void(double simTime,
                                                  const std::vector<double>& yVec,
                                                  std::vector<double>& outUVec)>;

    /**
     * @brief 联合仿真端口发现、Simulink 脚本包生成与 WinSock2 TCP 步进协同引擎
     */
    class MX_EXT_MOTION_EXPORT MotionSimulinkCosimEngine
    {
    public:
        static QString sanitizeMatlabIdentifier(const QString& raw, const QString& fallbackPrefix = QStringLiteral("sig"));

        static QVector<CosimChannelCandidate> discoverInputCandidates(const MotionOcc::NativeMotionDocument& doc);
        static QVector<CosimChannelCandidate> discoverOutputCandidates(const MotionOcc::NativeMotionDocument& doc);

        static void autoPopulateDefaultPorts(const MotionOcc::NativeMotionDocument& doc, CosimSessionConfig& ioCfg);

        static CosimSessionConfig loadConfigFromRecord(ModelData::mModelData* model,
                                                       MotionModelRecord& rec,
                                                       int electroExportId,
                                                       bool autoDiscoverIfEmpty = true);

        static void saveConfigToRecord(ModelData::mModelData* model,
                                       MotionModelRecord& rec,
                                       int electroExportId,
                                       const CosimSessionConfig& cfg);

        static bool exportSimulinkPackage(const MotionOcc::NativeMotionDocument& doc,
                                          const CosimSessionConfig& cfg,
                                          const QString& targetDir,
                                          const QString& mxMotionExePath,
                                          SimulinkPackageExportResult& outResult,
                                          QString& outError);

        static MotionOcc::SolveStatus runTcpCosimServerSession(const MotionOcc::NativeMotionInput& input,
                                                               const CosimSessionConfig& cfg,
                                                               MotionOcc::RigidResult& outResult,
                                                               QString& outError,
                                                               const CosimRuntimeCallbacks& callbacks = {});

        static bool runBuiltinTcpControllerClient(const QString& host,
                                                  int tcpPort,
                                                  CosimControllerLaw controllerLaw,
                                                  int* outCommSteps,
                                                  QString& outError,
                                                  std::function<bool()> stopRequested = {},
                                                  double connectTimeoutSec = 15.0);
    };
} // namespace MxMotionExt
