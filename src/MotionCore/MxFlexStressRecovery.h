#pragma once

#include "RigidMotion.h"
#include "Engine/CableContour.h"
#include "motion/core/Matrix.h"

#include <QString>
#include <QVector>
#include <QVector3D>

#include <array>
#include <vector>

namespace MxMotionCore
{
    // 按构件类别和已保存的数据筛选可显示的物理量。
    enum class FlexDynamicQuantity : int
    {
        DisplacementElastic = 0,   // 纯弹性变形幅值 (mm)
        DisplacementLocal   = 1,   // 相对接口局部变形 (mm)
        DisplacementTotal   = 2,   // 全局合位移幅值 (mm)

        VonMisesStress      = 10,  // Von Mises 等效应力 (MPa)
        MaxShearStress      = 11,  // Tresca 最大切应力 (MPa)
        MaxPrincipalStress  = 12,  // 第一主应力 sigma_1 (MPa)
        MinPrincipalStress  = 13,  // 第三主应力 sigma_3 (MPa)
        StressXX            = 14,  // 正应力 sigma_xx (MPa)
        StressYY            = 15,  // 正应力 sigma_yy (MPa)
        StressZZ            = 16,  // 正应力 sigma_zz (MPa)
        StressXY            = 17,  // 切应力 tau_xy (MPa)
        StressYZ            = 18,  // 切应力 tau_yz (MPa)
        StressXZ            = 19,  // 切应力 tau_xz (MPa)

        EquivalentStrain    = 20,  // 等效弹性应变 (-)
        StrainXX            = 21,  // 正应变 eps_xx (-)
        StrainYY            = 22,  // 正应变 eps_yy (-)
        StrainZZ            = 23,  // 正应变 eps_zz (-)
        StrainXY            = 24,  // 工程切应变 gamma_xy (-)
        StrainYZ            = 25,  // 工程切应变 gamma_yz (-)
        StrainXZ            = 26,  // 工程切应变 gamma_xz (-)
        NominalTensileStress = 30, // 拉索张力 / 承载面积 (MPa)
        CableBendUse = 40,
        CableCurvature = 41,
        CableBending = 42,
        CableTorsion = 43,
        CableNormalStrain = 44,
        CableNormalStress = 45
    };

    struct FlexQuantityMeta
    {
        FlexDynamicQuantity quantity;
        QString displayName;
        QString unit;
        bool isSigned = false;
    };

    const std::vector<FlexQuantityMeta>& allFlexQuantities();
    QString flexQuantityDisplayName(FlexDynamicQuantity q);
    QString flexQuantityUnit(FlexDynamicQuantity q);
    bool isSignedFlexQuantity(FlexDynamicQuantity q);

    struct ModalParticipationItem
    {
        int modeNumber = 1;
        double frequencyHz = 0.0;
        double maxAbsModalCoord = 0.0;
        double unitPeakVonMisesMPa = 0.0;
        double peakStressContributionMPa = 0.0;
        double stressParticipationPct = 0.0;
        double energyParticipationPct = 0.0;
    };

    struct ModalParticipationSummary
    {
        std::vector<ModalParticipationItem> modes;
        int dominantModeNumber = 0;
        double dominantFrequencyHz = 0.0;
        double dominantStressPct = 0.0;
    };

    struct VirtualStrainGaugeReport
    {
        bool valid = false;
        int resolvedNodeIndex = -1;
        int flexIndex = -1;
        int bodyId = -1;
        int nodeNumber = -1; // 有源节点号时保留源编号，其他网格从 1 计
        int includedBodies = 0;
        int selectedBodies = 0;
        int validFrames = 0;
        bool incompleteCoverage = false;
        QVector3D restPositionMm;
        FlexDynamicQuantity quantity = FlexDynamicQuantity::VonMisesStress;
        QString unit;
        double peakAbsSignedValue = 0.0;
        double minValue = 0.0;
        double maxValue = 0.0;
        double peakTimeSec = 0.0;
        int peakFrameIndex = 0;
        QVector<double> timeSeriesSec;
        QVector<double> valueSeries;
    };

    // 四面体网格模态应变基 Psi_eps = B * Phi 与模态应力基 Psi_sigma = D(E,nu) * B * Phi 高速恢复器
    // 同时支持 Kabsch 极分解刚体运动剥离，实现大转动构件上的高倍率纯弹性变形放大显示。
    class MxFlexStressEvaluator
    {
    public:
        bool build(const MotionOcc::RigidFlexResult& flexResult,
                   double youngModulusMPa = 206000.0,
                   double poissonRatio = 0.30, bool verifiedCableStress = false);

        bool isValid() const noexcept { return m_nodeCount > 0; }

        // 仅开放结果文件中有定义的物理量。线缆表面的单标量不足以恢复应力张量、主应力或应变。
        bool supports(FlexDynamicQuantity q) const noexcept {
            using Q=FlexDynamicQuantity;
            if (!isValid()) return false;
            if (m_isCableTube)
                return q==Q::DisplacementTotal || m_cableField.supports(int(q)) ||
                    (m_hasCableStress && q==(m_isRope ? Q::NominalTensileStress : Q::VonMisesStress));
            const int n=static_cast<int>(q);
            return (n>=0 && n<=2) || (m_hasTetStressBasis && n>=10 && n<=26);
        }

        void bindCableField(const MotionOcc::RigidResult& r,const MotionOcc::RigidFlexResult& body);
        int nodeCount() const noexcept { return m_nodeCount; }
        int modeCount() const noexcept { return m_modeCount; }
        bool hasStressBasis() const noexcept { return m_hasTetStressBasis; }

        // 计算插值帧 (leftFrame, rightFrame, alpha in [0,1]) 下：
        // 1) 剥离刚体运动后按 deformScale 仅放大弹性变形的世界坐标顶点 outDeformedWorldXyz (3*N)
        // 2) 所选物理量标量场 outScalars (N) 及当前帧极值与峰值热点世界坐标
        bool evaluateFrame(const MotionOcc::RigidFlexResult& flexResult,
                           std::size_t leftFrame,
                           std::size_t rightFrame,
                           double alpha,
                           double deformScale,
                           FlexDynamicQuantity quantity,
                           std::vector<float>& outDeformedWorldXyz,
                           std::vector<float>& outScalars,
                           float& outMinVal,
                           float& outMaxVal,
                           QVector3D& outHotspotWorldPos) const;

        ModalParticipationSummary computeModalParticipation(
            const MotionOcc::RigidFlexResult& flexResult) const;

        VirtualStrainGaugeReport evaluateVirtualGauge(
            const MotionOcc::RigidFlexResult& flexResult,
            const std::vector<MotionOcc::RigidFrame>& frames,
            FlexDynamicQuantity quantity,
            int requestedNodeIndex = -1) const; // -1 = 自动追踪全场最危险热点节点

    private:
        void computeRigidSeparatedDeformation(const MotionOcc::RigidFlexResult& flexResult,
                                              std::size_t frameIdx,
                                              Eigen::Matrix3d& outRot,
                                              Eigen::Vector3d& outRefCentroid,
                                              Eigen::Vector3d& outCurCentroid,
                                              std::vector<Eigen::Vector3d>& outLocalElasticMm) const;

        static double extractScalarFromVoigtStress(const Eigen::Matrix<double, 6, 1>& sig,
                                                   FlexDynamicQuantity q);
        static double extractScalarFromVoigtStrain(const Eigen::Matrix<double, 6, 1>& eps,
                                                   FlexDynamicQuantity q);

        int m_nodeCount = 0;
        int m_modeCount = 0;
        bool m_hasTetStressBasis = false;
        bool m_isCableTube = false;
        MotionOcc::CableField::Contour m_cableField;
        bool m_hasCableStress = false;
        bool m_isRope = false;
        double m_youngMPa = 206000.0;
        double m_poisson = 0.30;
        Eigen::Matrix<double, 6, 6> m_D = Eigen::Matrix<double, 6, 6>::Zero();

        std::vector<Eigen::Vector3d> m_refNodes;
        std::vector<std::array<int, 4>> m_tets;
        std::vector<double> m_nodeVolumes;

        // 模态基缓存：每个模态 m 对应每个节点的 6 分量 Voigt 应变与应力 (6*N x M, 按列存储)
        Eigen::MatrixXd m_modalStrainBasis; // rows = 6*N, cols = M
        Eigen::MatrixXd m_modalStressBasis; // rows = 6*N, cols = M
    };

    // 节点包络按绝对值取峰，保留符号和最早出现帧，各节点不一定同时达到峰值。
    struct FlexBodyEnvelope
    {
        std::vector<float> values;
        std::vector<int> frames; // -1 表示没有可恢复的数据
        int peakNode = -1;
        int validFrames = 0;
        float allMin = 0, allMax = 0;
        bool hasData() const { return peakNode >= 0; }
    };

    struct FlexFieldEnvelope
    {
        FlexDynamicQuantity quantity = FlexDynamicQuantity::VonMisesStress;
        std::vector<FlexBodyEnvelope> bodies;
        void scan(const MotionOcc::RigidResult& result, const std::vector<MxFlexStressEvaluator>& evaluators,
                  FlexDynamicQuantity field);
        VirtualStrainGaugeReport peak(const MotionOcc::RigidResult& result,
                                     const std::vector<MxFlexStressEvaluator>& evaluators, int scope) const;
        bool exportCsv(const MotionOcc::RigidResult& result, int scope, const QString& path, QString& error) const;
        static bool available(const MotionOcc::RigidResult& result, const std::vector<MxFlexStressEvaluator>& evaluators,
                              int scope, FlexDynamicQuantity quantity);
        static FlexDynamicQuantity preferred(const MotionOcc::RigidResult& result,
                        const std::vector<MxFlexStressEvaluator>& evaluators, int scope, FlexDynamicQuantity requested);
        static bool includes(int scope, int index, int bodyId);
        static int nodeNumber(const MotionOcc::RigidFlexResult& body, int node);
    };
}
