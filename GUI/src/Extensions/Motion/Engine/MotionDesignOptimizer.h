#pragma once
#pragma execution_character_set("utf-8")

#include "MotionBaseCompat.h"
#include "MotionModelStore.h"
#include "NativeMotionDocument.h"
#include "NativeMotionSolver.h"

#include <Eigen/Dense>

#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>
#include <QVector3D>

#include <functional>
#include <vector>

namespace MxMotionExt
{
    enum class DesignVariableKind : int
    {
        JointOrigin = 0,        // 运动副铰点三维坐标 (mm)
        MarkerPosition = 1,     // 标记点三维坐标 (mm)
        BodyPlacement = 2,      // 构件几何定位偏移 (mm)
        SpringStiffness = 3,    // 弹簧刚度 (N/mm 或 N·mm/°)
        SpringFreeLength = 4,   // 弹簧自由长度/角度 (mm 或 °)
        BushingStiffness = 5,   // 衬套六向刚度 (N/mm 或 N·mm/rad)
        ActuatorMount = 6,      // 作动器安装点坐标 (mm)
        ControllerGain = 7,     // PID/伺服控制器增益
        CustomField = 8         // 通用文档参数路径
    };

    struct MX_EXT_MOTION_EXPORT MotionLinkedFieldTarget
    {
        QString collection;
        int entityId = -1;
        QString fieldPath;
        double scale = 1.0;
        double offset = 0.0;
        bool relativeDelta = false; // true: target = targetBase + scale * (x - initialValue) + offset

        QJsonObject toJson() const;
        static MotionLinkedFieldTarget fromJson(const QJsonObject& obj);
    };

    struct MX_EXT_MOTION_EXPORT MotionDesignVariable
    {
        int id = 1;
        QString name;
        DesignVariableKind kind = DesignVariableKind::JointOrigin;
        QString collection = QStringLiteral("joints");
        int entityId = 1;
        QString fieldPath = QStringLiteral("origin.x");
        QString unit = QStringLiteral("mm");
        double lowerBound = -50.0;
        double initialValue = 0.0;
        double upperBound = 50.0;
        double optimalValue = 0.0;
        bool hasOptimal = false;
        bool enabled = true;
        std::vector<MotionLinkedFieldTarget> linkedTargets;

        QJsonObject toJson() const;
        static MotionDesignVariable fromJson(const QJsonObject& obj);
    };

    struct MX_EXT_MOTION_EXPORT MotionTrajectoryTargetPoint
    {
        double progress = 0.0;      // 归一化行程 [0, 1] 或时间 (s)
        QVector3D positionMm{0.0f, 0.0f, 0.0f};
        QVector3D eulerDeg{0.0f, 0.0f, 0.0f};
        bool hasOrientation = false;

        QJsonObject toJson() const;
        static MotionTrajectoryTargetPoint fromJson(const QJsonObject& obj);
    };

    enum class DoeSamplingMethod : int
    {
        LatinHypercube = 0, // 拉丁超立方采样 (LHS)
        OrthogonalArray = 1 // 正交试验表 (L9 / L16 / L18 / L27)
    };

    enum class OptimizationAlgorithm : int
    {
        NelderMeadSimplex = 0, // 有界 Nelder-Mead 单纯形法
        PowellDirection = 1    // 有界 Powell 共轭方向法
    };

    struct MX_EXT_MOTION_EXPORT MotionPerformanceConfig
    {
        int scenarioId = -1;            // -1 表示默认激活方案
        double evalStepOverride = 0.0;  // >0 时评估加速步长 (s)；0 沿用方案步长

        // 1. 空间传动角与死点奇异裕度配置
        bool enableTransmissionCheck = true;
        int couplerJointAId = -1;       // 连杆前铰 A（-1 自动识别四杆传动链）
        int sharedJointBId = -1;        // 连杆-从动臂公共铰 B
        int followerPivotJointO4Id = -1;// 从动臂机架支座铰 O4
        double minAllowedTransmissionDeg = 40.0;
        double minAllowedSingularValue = 0.12;
        double weightTransmission = 1.5;

        // 2. 空间目标轨迹拟合配置
        bool enableTrajectoryFit = true;
        int targetMarkerId = -1;        // 追踪标记点 ID（-1 取首个标记点）
        bool matchOrientation = false;  // 同时拟合姿态角误差 (°)
        bool matchByProgress = true;    // true 按归一化行程重采样，false 按时刻插值
        double maxAllowedPosRmseMm = 3.0;
        double maxAllowedRotRmseDeg = 2.0;
        double weightTrajectory = 2.5;
        QVector<MotionTrajectoryTargetPoint> targetTrajectory;

        // 3. 作动器剩余能力与双通道降级卡阻约束
        bool enableActuatorCapability = true;
        QString actuatorCollection = QStringLiteral("drives"); // drives / hydraulicCylinders / hydraulicMotors / ehaActuators / emaActuators
        int primaryActuatorId = 1;
        int secondaryActuatorId = -1;   // >0 时支持双通道同步驱动与单通道降级校核
        bool checkSingleChannelDegraded = false;
        double jamResistiveLoad = 0.0;  // 不对称卡阻附加载荷 (N·m 或 N)
        double ratedEffort = 280.0;     // 额定推力 (N) 或额定力矩 (N·m)
        double ratedPowerW = 550.0;     // 额定峰值功率 (W)
        double maxStrokeLimit = 86.4;   // 最大许用行程 (mm 或 °)
        double minEffortMarginPct = 15.0;
        double minPowerMarginPct = 10.0;
        double minStrokeMarginPct = 10.0;
        double weightActuatorLoad = 0.8;

        // 4. 基于频域振动响应的减振与隔振配置
        bool enableVibrationIsolation = false;
        int vibOperatingPointMode = 0;          // 0: StaticEquilibrium, 1: SolvedFrame, 2: InitialAssembled
        double vibOperatingTimeSec = 0.0;       // 工作点时刻 (s)
        QString vibInputChannelKey;             // 激励输入通道 key（空则取默认首通道）
        QString vibOutputChannelKey;            // 响应输出通道 key（空则取默认首通道）
        double vibFreqMinHz = 5.0;              // 目标考核频带下限 (Hz)
        double vibFreqMaxHz = 200.0;            // 目标考核频带上限 (Hz)
        int vibFreqPoints = 160;                // 频响基础采样点数
        double maxAllowedPeakGainDb = -3.0;     // 考核频带最大许用传递增益 (dB)
        double targetExcitationFreqHz = 0.0;    // >0 时开启定频主激励固有频率避频约束 (Hz)
        double minFreqSeparationPct = 15.0;     // 固有频率相对主激励频率最小避频裕度 (%)
        double weightVibration = 2.0;           // 频域减振目标权重

        // 5. DOE 与寻优控制参数
        DoeSamplingMethod doeMethod = DoeSamplingMethod::LatinHypercube;
        int doeSampleCount = 16;
        int randomSeed = 2026;
        double sensitivityPerturbRatio = 0.02; // 相对变量跨度微扰比例

        OptimizationAlgorithm algorithm = OptimizationAlgorithm::NelderMeadSimplex;
        int maxIterations = 60;
        double functionTolerance = 1e-4;
        bool warmStartFromDoe = true;

        QJsonObject toJson() const;
        static MotionPerformanceConfig fromJson(const QJsonObject& obj);
    };

    struct MX_EXT_MOTION_EXPORT MotionEvaluationMetrics
    {
        bool feasible = false;
        bool constraintsSatisfied = false;
        double completedStrokeFraction = 0.0;
        QString statusNote;

        double objective = 1.0e12;
        double penalty = 0.0;

        // 传动角与死点奇异裕度
        double minTransmissionDeg = 0.0;
        double meanTransmissionDeg = 0.0;
        double minSingularValue = 0.0;

        // 空间轨迹拟合误差
        double trajectoryPosRmseMm = 0.0;
        double trajectoryMaxPosErrorMm = 0.0;
        double trajectoryRotRmseDeg = 0.0;

        // 作动器剩余能力指标（正常双通道与单通道降级包络）
        bool actuatorIsRotational = true;
        double peakEffortNormal = 0.0;      // N·m 或 N
        double peakEffortDegraded = 0.0;    // 单通道降级+卡阻下峰值载荷 (N·m 或 N)
        double governingPeakEffort = 0.0;   // 控制工况峰值载荷
        double peakPowerW = 0.0;            // 峰值机械功率 (W)
        double usedStroke = 0.0;            // 实际工作行程 (mm 或 °)
        double effortMarginPct = 0.0;       // 推力/力矩剩余裕度 (%)
        double powerMarginPct = 0.0;        // 功率剩余裕度 (%)
        double strokeMarginPct = 0.0;       // 行程储备裕度 (%)

        // 频域强迫振动与隔振传递指标（开启 enableVibrationIsolation 时填充）
        bool hasVibrationMetrics = false;
        double vibBandPeakGainDb = 0.0;         // 考核频带内峰值传递增益 (dB)
        double vibBandPeakGainLinear = 0.0;     // 考核频带内峰值传递率 (线性)
        double vibBandRmsGainDb = 0.0;          // 考核频带 RMS 传递增益 (dB)
        double vibPeakFreqHz = 0.0;             // 考核频带峰值频率 (Hz)
        double vibFirstNaturalFreqHz = 0.0;     // 系统一阶振荡固有频率 (Hz)
        double vibMinFreqSeparationPct = 100.0; // 相对目标激励频率的最小避频裕度 (%)
        std::vector<double> vibFreqSeriesHz;    // 全频段扫频点 (Hz，供优化前后 FRF 对比绘图)
        std::vector<double> vibMagDbSeries;     // 全频段幅频增益曲线 (dB)

        // 时程与三维空间轨迹采样（供三维视口同屏叠加与图表渲染）
        std::vector<double> timeSeriesSec;
        std::vector<double> transmissionSeriesDeg;
        std::vector<double> singularValueSeries;
        QVector<QVector3D> simulatedPathMm;
        QVector<QVector3D> simulatedEulerDeg;
    };

    struct MX_EXT_MOTION_EXPORT MotionDoeSampleRow
    {
        int sampleIndex = 0;
        Eigen::VectorXd parameters;
        MotionEvaluationMetrics metrics;
    };

    struct MX_EXT_MOTION_EXPORT MotionDoeResult
    {
        DoeSamplingMethod method = DoeSamplingMethod::LatinHypercube;
        int bestSampleIndex = -1;
        std::vector<MotionDoeSampleRow> rows;
    };

    struct MX_EXT_MOTION_EXPORT MotionSensitivityEntry
    {
        int variableId = -1;
        QString variableName;
        QString unit;
        double baseValue = 0.0;
        double normalizedObjectiveGrad = 0.0;     // 归一化目标梯度 dJ / (dx / span)
        double normalizedTransmissionGrad = 0.0;  // 归一化最小传动角灵敏度 (°)
        double normalizedTrajectoryGrad = 0.0;    // 归一化轨迹误差灵敏度 (mm)
        double normalizedEffortGrad = 0.0;        // 归一化峰值载荷灵敏度 (N·m 或 N)
        double normalizedVibrationGrad = 0.0;     // 归一化频带峰值传递增益灵敏度 (dB)
        double contributionPercent = 0.0;         // 龙卷风图带符号归一化贡献率 [-100, +100] %
    };

    struct MX_EXT_MOTION_EXPORT MotionOptimizationIteration
    {
        int iteration = 0;
        int evaluationCount = 0;
        double objectiveValue = 0.0;
        double minTransmissionDeg = 0.0;
        double minSingularValue = 0.0;
        double trajectoryPosRmseMm = 0.0;
        double governingPeakEffort = 0.0;
        double effortMarginPct = 0.0;
        double vibBandPeakGainDb = 0.0;
        bool constraintsSatisfied = false;
        Eigen::VectorXd parameters;
    };

    struct MX_EXT_MOTION_EXPORT MotionOptimizationResult
    {
        bool success = false;
        bool converged = false;
        int totalEvaluations = 0;
        QString summaryText;

        Eigen::VectorXd initialParameters;
        Eigen::VectorXd bestParameters;
        MotionEvaluationMetrics initialMetrics;
        MotionEvaluationMetrics bestMetrics;

        std::vector<MotionSensitivityEntry> sensitivities;
        MotionDoeResult doe;
        std::vector<MotionOptimizationIteration> history;
    };

    // Undo-safe 模型状态快照（用于“写回最优参数”后一键撤销恢复写回前完整模型与结果）
    struct MX_EXT_MOTION_EXPORT MotionOptimizationSnapshot
    {
        bool valid = false;
        int modelId = -1;
        QByteArray serializedStorePayload;
        MotionOcc::NativeMotionDocument documentBackup;
        std::vector<MotionDesignVariable> variablesBackup;
    };

    struct OptimizationCallbacks
    {
        std::function<bool()> stopRequested;
        std::function<void(int currentStep, int totalSteps, const QString& stageText)> progress;
        std::function<void(const MotionOptimizationIteration&)> onIteration;
    };

    class MX_EXT_MOTION_EXPORT MotionDesignOptimizer
    {
    public:
        static QString variableKindLabel(DesignVariableKind kind);
        static DesignVariableKind variableKindFromString(const QString& token);
        static QString variableKindToString(DesignVariableKind kind);
        static QString defaultUnitForVariable(DesignVariableKind kind, const MotionOcc::NativeMotionDocument& doc,
                                              const QString& collection, int entityId, const QString& fieldPath);

        // 从模型文档读取或持久保存设计优化配置 (motionData.designOptimization)
        static void loadConfigFromDocument(const MotionOcc::NativeMotionDocument& doc,
                                           std::vector<MotionDesignVariable>& outVars,
                                           MotionPerformanceConfig& outConfig);
        static void saveConfigToRecord(ModelData::mModelData* model,
                                       MotionModelRecord& rec,
                                       const std::vector<MotionDesignVariable>& vars,
                                       const MotionPerformanceConfig& config);
        static QJsonObject buildOptimizationJsonNode(const std::vector<MotionDesignVariable>& vars,
                                                     const MotionPerformanceConfig& config);

        // 自动扫描当前模型可用的候选设计变量（铰点坐标、标记点、构件定位、弹簧、衬套、作动器、控制器）
        static std::vector<MotionDesignVariable> discoverCandidateVariables(const MotionOcc::NativeMotionDocument& doc);

        // 读取与写回单个/批量设计变量到 NativeMotionDocument（支持关联对称铰点同步更新与构件整体偏移）
        static bool readVariableValue(const MotionOcc::NativeMotionDocument& doc,
                                      const MotionDesignVariable& spec,
                                      double& outValue);
        static bool applyVariableToDocument(MotionOcc::NativeMotionDocument& doc,
                                            const MotionDesignVariable& spec,
                                            double value,
                                            const MotionOcc::NativeMotionDocument* referenceBaseline = nullptr);
        static void applyVectorToDocument(MotionOcc::NativeMotionDocument& doc,
                                          const std::vector<MotionDesignVariable>& activeVars,
                                          const Eigen::VectorXd& x,
                                          const MotionOcc::NativeMotionDocument& baselineDoc);

        // 基础几何与雅可比评价算子
        static double computeLinkageTransmissionAngleDeg(const Eigen::Vector3d& couplerPinA,
                                                         const Eigen::Vector3d& sharedPinB,
                                                         const Eigen::Vector3d& followerPivotO4);
        static double computeDeadCenterSingularMargin(const Eigen::MatrixXd& dependentCq);
        static double computeTrajectoryPositionRmseMm(const QVector<QVector3D>& simulatedPath,
                                                      const QVector<MotionTrajectoryTargetPoint>& targetPoints,
                                                      const std::vector<double>& timeSec = {},
                                                      bool matchByProgress = true,
                                                      double* outMaxErrorMm = nullptr);
        static double computeTrajectoryOrientationRmseDeg(const QVector<QVector3D>& simulatedEulerDeg,
                                                          const QVector<MotionTrajectoryTargetPoint>& targetPoints,
                                                          const std::vector<double>& timeSec = {},
                                                          bool matchByProgress = true);

        // CSV 期望空间轨迹导入/导出（列格式：progress_or_t, x_mm, y_mm, z_mm [, rx_deg, ry_deg, rz_deg]）
        static bool importTargetTrajectoryCsv(const QString& filePath,
                                              QVector<MotionTrajectoryTargetPoint>& outPoints,
                                              bool& outHasOrientation,
                                              QString& error);
        static bool exportTargetTrajectoryCsv(const QString& filePath,
                                              const QVector<MotionTrajectoryTargetPoint>& points,
                                              QString& error);

        // 单点全物理场评估（含空间传动角、从动约束雅可比最小奇异值、3D 轨迹误差与双通道正常/降级剩余能力）
        static MotionEvaluationMetrics evaluateCandidate(
            const MotionOcc::NativeMotionDocument& baselineDoc,
            const std::vector<MotionDesignVariable>& activeVars,
            const Eigen::VectorXd& x,
            const MotionPerformanceConfig& config,
            const MotionOcc::NativeMotionInput* preparedBaseline = nullptr,
            MotionOcc::RigidResult* outSolvedResult = nullptr);

        // 采样矩阵生成（拉丁超立方 LHS 与正交表 Orthogonal Array）
        static std::vector<Eigen::VectorXd> generateDoeSamples(
            const std::vector<MotionDesignVariable>& activeVars,
            DoeSamplingMethod method,
            int requestedSamples,
            int randomSeed = 2026);

        // 1) 运行 DOE 试验设计
        static MotionDoeResult runDoeStudy(
            const MotionOcc::NativeMotionDocument& baselineDoc,
            const std::vector<MotionDesignVariable>& vars,
            const MotionPerformanceConfig& config,
            const MotionOcc::NativeMotionInput* preparedBaseline = nullptr,
            const OptimizationCallbacks& callbacks = {});

        // 2) 运行归一化参数灵敏度分析（生成龙卷风图排序数据）
        static std::vector<MotionSensitivityEntry> runSensitivityAnalysis(
            const MotionOcc::NativeMotionDocument& baselineDoc,
            const std::vector<MotionDesignVariable>& vars,
            const MotionPerformanceConfig& config,
            const MotionOcc::NativeMotionInput* preparedBaseline = nullptr,
            const OptimizationCallbacks& callbacks = {});

        // 3) 运行非线性约束优化（有界 Nelder-Mead 单纯形 / Powell 共轭方向法）
        static MotionOptimizationResult runOptimization(
            const MotionOcc::NativeMotionDocument& baselineDoc,
            std::vector<MotionDesignVariable>& inOutVars,
            const MotionPerformanceConfig& config,
            const MotionOcc::NativeMotionInput* preparedBaseline = nullptr,
            const OptimizationCallbacks& callbacks = {});

        // 导出完整优化与灵敏度/DOE 分析 CSV 报告
        static bool exportOptimizationReportCsv(
            const QString& filePath,
            const std::vector<MotionDesignVariable>& vars,
            const MotionPerformanceConfig& config,
            const MotionOptimizationResult& result,
            QString& error);

        // 一键将最优参数写回当前多体模型（自动创建可撤销快照，同步更新模型树、三维符号及最优求解结果）
        static bool writeOptimalParametersToModel(
            ModelData::mModelData* model,
            MotionModelRecord& rec,
            std::vector<MotionDesignVariable>& inOutVars,
            const MotionPerformanceConfig& config,
            const Eigen::VectorXd& optimalParams,
            MotionOptimizationSnapshot& outUndoSnapshot,
            QString& error);

        // 撤销写回，无损恢复写回前的多体模型与参数状态
        static bool restoreModelFromSnapshot(
            ModelData::mModelData* model,
            MotionModelRecord& rec,
            const MotionOptimizationSnapshot& snapshot,
            std::vector<MotionDesignVariable>& outVars,
            QString& error);

        // 无头物理与数值全链路自检（验证算例 A3 富勒襟翼 DOE、灵敏度、避死点传动角与三维轨迹寻优及 CSV 报告导出）
        static bool runHeadlessSelfTest(const QString& caseJsonPath,
                                        const QString& outDir,
                                        QString& outSummary);
    };
} // namespace MxMotionExt
