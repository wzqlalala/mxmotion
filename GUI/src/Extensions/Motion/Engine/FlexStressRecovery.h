#pragma once
#pragma execution_character_set("utf-8")

#include "MotionBaseCompat.h"
#include "RigidMotion.h"

#include <QString>
#include <QStringList>
#include <QVector>
#include <QVector3D>

#include <Eigen/Dense>

#include <array>
#include <cstdint>
#include <memory>
#include <vector>

namespace ModelData
{
    class mModelData;
}

namespace MechMotionData
{
    struct mMotionFlexBodyData;
    class mMotionResultData;
}

namespace MxMotionExt
{
    struct MotionModelRecord;

    // 柔性构件动态显示物理量（3 种位移口径 + 17 种动态应力/应变全分量 = 共 20 种云图与测点量）
    enum class FlexDynamicQuantity : int
    {
        DisplacementElastic = 0,  // 弹性变形 (mm)
        DisplacementLocal   = 1,  // 柔体局部变形 (mm)
        DisplacementTotal   = 2,  // 整体位移 (mm)

        VonMisesStress      = 10, // Von Mises 合成应力 (MPa)
        MaxShearStress      = 11, // 最大切应力 Tresca (MPa)
        MaxPrincipalStress  = 12, // 最大主应力 sigma_1 (MPa)
        MinPrincipalStress  = 13, // 最小主应力 sigma_3 (MPa)
        StressXX            = 14, // 正应力分量 sigma_xx (MPa)
        StressYY            = 15, // 正应力分量 sigma_yy (MPa)
        StressZZ            = 16, // 正应力分量 sigma_zz (MPa)
        StressXY            = 17, // 切应力分量 tau_xy (MPa)
        StressYZ            = 18, // 切应力分量 tau_yz (MPa)
        StressXZ            = 19, // 切应力分量 tau_xz (MPa)

        EquivalentStrain    = 20, // 等效合应变 (-)
        StrainXX            = 21, // 正应变分量 eps_xx (-)
        StrainYY            = 22, // 正应变分量 eps_yy (-)
        StrainZZ            = 23, // 正应变分量 eps_zz (-)
        StrainXY            = 24, // 工程切应变 gamma_xy (-)
        StrainYZ            = 25, // 工程切应变 gamma_yz (-)
        StrainXZ            = 26, // 工程切应变 gamma_xz (-)

        CableBendUse = 40,
        CableCurvature = 41,
        CableBending = 42,
        CableTorsion = 43,
        CableNormalStrain = 44,
        CableNormalStress = 45
    };

    // 节点模态应变/应力平滑方式
    enum class FlexSmoothingScheme : int
    {
        VolumeWeighted  = 0, // 单元体积加权平滑（默认）
        ValenceWeighted = 1  // 节点邻接单元度算术平均平滑
    };

    // 单阶模态动应力/应变能参与度统计
    struct MX_EXT_MOTION_EXPORT ModalParticipationStat
    {
        int modeIndex = 0;                     // 0 基模态列号
        int modeNumber = 1;                    // 1 基模态阶次
        double frequencyHz = 0.0;              // 模态固有频率 (Hz)
        double unitPeakVonMisesMPa = 0.0;      // 单位模态坐标下全场最大 Von Mises (MPa)
        double unitStrainEnergy = 0.0;         // 单位模态坐标下模态应变能范数 (N*mm)
        double maxAbsModalCoord = 0.0;         // 时程最大模态坐标幅值 |q_k|_max
        double rmsModalCoord = 0.0;            // 时程均方根模态坐标 q_k_rms
        double peakStressContributionMPa = 0.0;// 该阶峰值动应力贡献指标 (MPa)
        double stressParticipationPct = 0.0;   // 动应力参与度占比 (%)
        double energyParticipationPct = 0.0;   // 模态应变能参与度占比 (%)
    };

    struct MX_EXT_MOTION_EXPORT ModalParticipationReport
    {
        std::vector<ModalParticipationStat> modes;
        int dominantModeIndex = -1;            // 主导模态 0 基索引
        int dominantModeNumber = 0;            // 主导模态 1 基阶次
        double dominantFrequencyHz = 0.0;      // 主导模态频率 (Hz)
        double dominantStressPct = 0.0;        // 主导模态动应力参与百分比 (%)
        double dominantEnergyPct = 0.0;        // 主导模态应变能参与百分比 (%)
    };

    // 虚拟应变片（动应力测点）全时程统计摘要
    struct MX_EXT_MOTION_EXPORT FlexVirtualGaugeSummary
    {
        bool valid = false;
        int bodyId = -1;
        QString bodyName;
        int requestedNodeIndex = -2;           // -2 表示自动追踪危险热点，>=0 表示指定 0 基节点索引
        int resolvedNodeIndex = -1;            // 实际求值的 0 基网格节点索引
        int externalNodeId = -1;               // 外部有限元/MNF 节点编号（无则为 resolvedNodeIndex + 1）
        QVector3D restPositionMm;              // 测点参考坐标 (mm)
        FlexDynamicQuantity quantity = FlexDynamicQuantity::VonMisesStress;
        QString unit;
        double peakValue = 0.0;                // 绝对值最大极值（保留正负号）
        double maxValue = 0.0;                 // 代数最大值
        double minValue = 0.0;                 // 代数最小值
        double meanValue = 0.0;                // 均值
        double alternatingAmplitude = 0.0;     // 动应力半幅值 (max - min) / 2
        double peakTime = 0.0;                 // 峰值发生物理时刻 (s)
        int peakFrameIndex = 0;                // 峰值对应结果帧号
        int dominantModeNumber = 0;            // 该构件主贡献模态阶次
        double dominantModePct = 0.0;          // 主贡献模态参与度 (%)
    };

    MX_EXT_MOTION_EXPORT bool isStressOrStrainQuantity(FlexDynamicQuantity q);
    MX_EXT_MOTION_EXPORT bool isStressQuantity(FlexDynamicQuantity q);
    MX_EXT_MOTION_EXPORT bool isStrainQuantity(FlexDynamicQuantity q);
    MX_EXT_MOTION_EXPORT bool isSignedFlexQuantity(FlexDynamicQuantity q);

    MX_EXT_MOTION_EXPORT QString flexQuantityUnit(FlexDynamicQuantity q);
    MX_EXT_MOTION_EXPORT QString flexQuantityKey(FlexDynamicQuantity q);
    MX_EXT_MOTION_EXPORT FlexDynamicQuantity flexQuantityFromKey(const QString& key, bool* ok = nullptr);
    MX_EXT_MOTION_EXPORT QString flexQuantityDisplayName(FlexDynamicQuantity q);
    MX_EXT_MOTION_EXPORT QString flexQuantityComboLabel(FlexDynamicQuantity q);
    MX_EXT_MOTION_EXPORT QString flexQuantityLegendHeader(FlexDynamicQuantity q, bool normalizedPct = false);
    MX_EXT_MOTION_EXPORT const std::vector<FlexDynamicQuantity>& allStressAndStrainQuantities();

    // 柔性体材料参数与四面体拓扑解析结果
    struct MX_EXT_MOTION_EXPORT ResolvedFlexSolidInput
    {
        double youngsModulusMPa = 210000.0;
        double poissonRatio = 0.30;
        double densityKgMm3 = 7.85e-6;
        std::vector<std::array<int, 4>> tetrahedra;
        std::vector<int> surfaceTriangles;
        std::vector<int> sourceNodeIds;
        std::vector<double> frequenciesHz;
        std::vector<bool> excludedMasterMask;
        bool synthesizedTetrahedra = false;
    };

    // 四面体网格 (D3T4) 模态应变基 Psi_eps = B * Phi 与模态应力基 Psi_sigma = D(E, nu) * B * Phi 预计算与实时恢复引擎
    class MX_EXT_MOTION_EXPORT ModalStressBasis
    {
    public:
        ModalStressBasis() = default;

        bool buildFromTetraMesh(
            const QVector<QVector3D>& restNodesMm,
            const std::vector<std::array<int, 4>>& tets,
            double youngsModulusMPa,
            double poissonRatio,
            const Eigen::MatrixXd& modeShapes3NxK,
            FlexSmoothingScheme smoothing = FlexSmoothingScheme::VolumeWeighted,
            const std::vector<int>& surfaceTriangles = {},
            const std::vector<double>& frequenciesHz = {},
            const std::vector<bool>& excludedMasterMask = {});

        bool buildFromFlexBodyData(
            const MechMotionData::mMotionFlexBodyData& flexBody,
            ModelData::mModelData* modelData = nullptr,
            const MotionModelRecord* record = nullptr,
            int scenarioId = -1,
            FlexSmoothingScheme smoothing = FlexSmoothingScheme::VolumeWeighted);

        bool buildFromRigidFlexResult(
            const MotionOcc::RigidFlexResult& flexResult,
            double youngsModulusMPa = 210000.0,
            double poissonRatio = 0.30,
            FlexSmoothingScheme smoothing = FlexSmoothingScheme::VolumeWeighted);

        bool isReady() const { return m_ready; }
        int numNodes() const { return m_numNodes; }
        int numModes() const { return m_numModes; }
        int numElements() const { return m_numElements; }
        double youngsModulusMPa() const { return m_youngsModulusMPa; }
        double poissonRatio() const { return m_poissonRatio; }
        bool usedSynthesizedTetrahedra() const { return m_synthesizedTets; }
        FlexSmoothingScheme smoothingScheme() const { return m_smoothing; }

        const Eigen::MatrixXd& strainBasis6NxM() const { return m_strainBasis6NxM; }
        const Eigen::MatrixXd& stressBasis6NxM() const { return m_stressBasis6NxM; }
        const std::vector<double>& nodalVolumes() const { return m_nodalVolumes; }
        const std::vector<int>& nodalValence() const { return m_nodalValence; }
        const std::vector<int>& sourceNodeIds() const { return m_sourceNodeIds; }
        const std::vector<double>& frequenciesHz() const { return m_frequenciesHz; }
        const QVector<QVector3D>& restNodesMm() const { return m_restNodesMm; }
        bool isPhysicalMeshNode(int nodeIdx) const;
        int externalNodeIdFor(int nodeIdx) const;
        int findNearestNode(const QVector3D& pointMm, bool physicalOnly = true) const;

        // 解析不变量三角求根：零特征向量开销、全对称矩阵无奇异获取主应力 s1 >= s2 >= s3
        static void principalStresses(const Eigen::Matrix<double, 6, 1>& s, double& s1, double& s2, double& s3);
        static double computeStressScalar(const Eigen::Matrix<double, 6, 1>& sig, FlexDynamicQuantity qty);
        static double computeStrainScalar(const Eigen::Matrix<double, 6, 1>& eps, FlexDynamicQuantity qty);

        void evaluateNodeTensors(
            int nodeIdx,
            const Eigen::VectorXd& qModal,
            Eigen::Matrix<double, 6, 1>& outStressMPa,
            Eigen::Matrix<double, 6, 1>& outStrain) const;

        double evaluateSingleNode(
            int nodeIdx,
            const Eigen::VectorXd& qModal,
            FlexDynamicQuantity qty) const;

        void evaluateField(
            const Eigen::VectorXd& qModal,
            FlexDynamicQuantity qty,
            QVector<double>& outValues) const;

        void evaluateFieldStd(
            const std::vector<double>& qModal,
            FlexDynamicQuantity qty,
            std::vector<double>& outValues) const;

        ModalParticipationReport computeModalParticipation(
            const std::vector<Eigen::VectorXd>& qHistory) const;

        ModalParticipationReport computeModalParticipation(
            const MechMotionData::mMotionFlexBodyData& flexBody) const;

        bool evaluateVirtualGaugeHistory(
            int nodeIdxOrAutoPeak,
            const std::vector<double>& times,
            const std::vector<Eigen::VectorXd>& qHistory,
            FlexDynamicQuantity qty,
            QVector<double>& outValues,
            FlexVirtualGaugeSummary* outSummary = nullptr,
            const QVector<bool>& candidateNodeMask = {}) const;

        bool evaluateVirtualGaugeHistory(
            const MechMotionData::mMotionFlexBodyData& flexBody,
            int nodeIdxOrAutoPeak,
            FlexDynamicQuantity qty,
            QVector<double>& outTimes,
            QVector<double>& outValues,
            FlexVirtualGaugeSummary* outSummary = nullptr) const;

        // 计算全场极值范围（用于统一色标定标与一键跳至峰值帧）
        void computeTrajectoryExtremes(
            const MechMotionData::mMotionFlexBodyData& flexBody,
            FlexDynamicQuantity qty,
            double& outMinVal,
            double& outMaxVal,
            int* outPeakFrameIdx = nullptr,
            int* outHotspotNodeIdx = nullptr) const;

    private:
        bool m_ready = false;
        int m_numNodes = 0;
        int m_numModes = 0;
        int m_numElements = 0;
        double m_youngsModulusMPa = 210000.0;
        double m_poissonRatio = 0.30;
        bool m_synthesizedTets = false;
        FlexSmoothingScheme m_smoothing = FlexSmoothingScheme::VolumeWeighted;

        QVector<QVector3D> m_restNodesMm;
        Eigen::MatrixXd m_strainBasis6NxM;     // 连续 (6*N) x M 模态应变基矩阵
        Eigen::MatrixXd m_stressBasis6NxM;     // 连续 (6*N) x M 模态应力基矩阵
        std::vector<double> m_nodalVolumes;    // N：节点关联四面体体积和
        std::vector<int> m_nodalValence;       // N：节点关联单元数
        std::vector<double> m_unitNodeVmNorm;  // N：各节点模态应力 Frobenius 上界（加速热点搜寻）
        std::vector<double> m_modeUnitPeakVm;  // M：单阶模态全场最大 Von Mises (MPa)
        std::vector<double> m_modeUnitEnergy;  // M：单阶模态应变能范数
        std::vector<double> m_frequenciesHz;   // M：各阶频率 (Hz)
        std::vector<int> m_sourceNodeIds;      // N：外部有限元/MNF 节点 ID
        std::vector<bool> m_excludedMasterMask;// N：RBE2 主节点标记（不作为物理热点）
    };

    // 解析指定柔性体的材料属性与四面体连接（自动融合结果内置网格、前处理体网格与 MNF 三维重建）
    MX_EXT_MOTION_EXPORT ResolvedFlexSolidInput resolveFlexSolidInput(
        const MechMotionData::mMotionFlexBodyData& flexBody,
        ModelData::mModelData* modelData = nullptr,
        const MotionModelRecord* record = nullptr,
        int scenarioId = -1);

    // 面向无体网格的外部 MNF 柔性体：由三维节点与闭合外表面三角网重建内部 D3T4 四面体单元
    MX_EXT_MOTION_EXPORT std::vector<std::array<int, 4>> reconstructTetrahedraForMnf(
        const QVector<QVector3D>& restNodesMm,
        const std::vector<int>& surfaceTriangles,
        const std::vector<bool>& excludedMasterMask = {});

    // 共享缓存查询：同一结果集下的动画面板与曲线面板零重复预计算直接复用 ModalStressBasis
    MX_EXT_MOTION_EXPORT std::shared_ptr<const ModalStressBasis> getOrBuildModalStressBasis(
        const MechMotionData::mMotionResultData* result,
        const MechMotionData::mMotionFlexBodyData& flexBody,
        ModelData::mModelData* modelData = nullptr,
        int scenarioId = -1);

    MX_EXT_MOTION_EXPORT void clearModalStressBasisCache();

} // namespace MxMotionExt
