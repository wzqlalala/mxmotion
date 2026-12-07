#ifndef MOTION_STATE_SPACE_ANALYSIS_H
#define MOTION_STATE_SPACE_ANALYSIS_H

#include <complex>
#include <vector>

#include "motion/modal/ApiModal.h"
#include "motion/core/Matrix.h"

#include <Eigen/Core>

namespace motion {
namespace modal {

enum class ModeStability : int {
    Stable = -1,
    Marginal = 0,
    Unstable = 1
};

struct StateSpaceEigenMode {
    int modeIndex = 0;
    bool isComplexPair = false;
    double realPart = 0.0;           ///< sigma [1/s]
    double imagPart = 0.0;           ///< |omega_d| [rad/s]
    double dampedFreqHz = 0.0;       ///< f_d = |omega_d| / (2*pi) [Hz]
    double undampedFreqHz = 0.0;     ///< f_n = |lambda| / (2*pi) [Hz]
    double dampingRatioPct = 0.0;    ///< zeta = -sigma / |lambda| * 100 [%]
    double timeConstantSec = 0.0;    ///< -1 / sigma [s]
    int dominantStateIndex = -1;
    double participationPct = 0.0;   ///< Scale-invariant participation [%]
    ModeStability stability = ModeStability::Marginal;
};

struct StateSpaceEigenResult {
    std::vector<std::complex<double>> rawEigenvalues;
    Eigen::MatrixXcd rightEigenvectors;
    Eigen::MatrixXd participationMatrix;  ///< P_{i,k} = |V_{i,k} * (V^{-1})_{k,i}| (column-normalized)
    std::vector<StateSpaceEigenMode> modes;
};

/// 对连续时间线性状态矩阵 A 执行复特征值分解、尺度不变模态参与因子分析与共轭对合并排序。
MotionApiModal bool AnalyzeStateSpaceModes(const Eigen::MatrixXd& A,
                                           StateSpaceEigenResult& outResult,
                                           bool collapseConjugatePairs = true,
                                           double stabilityRealTolerance = 1.0e-5);

/// 计算多输入多输出状态空间 (A, B, C, D) 在指定频点序列上的频响函数矩阵 H(j*2*pi*f) = C (j*omega*I - A)^{-1} B + D。
MotionApiModal bool EvaluateStateSpaceFRF(const Eigen::MatrixXd& A,
                                          const Eigen::MatrixXd& B,
                                          const Eigen::MatrixXd& C,
                                          const Eigen::MatrixXd& D,
                                          const std::vector<double>& frequenciesHz,
                                          std::vector<Eigen::MatrixXcd>& outTransferMatrices);

/// 生成兼顾对数/线性均匀覆盖与低阻尼共振峰加密采样的自适应扫频网格（自动在 [fMinHz, fMaxHz] 内的系统特征频率附近加密采样点）。
MotionApiModal std::vector<double> BuildAdaptiveFrequencyGrid(
    double fMinHz,
    double fMaxHz,
    int basePoints,
    bool logScale = true,
    const std::vector<StateSpaceEigenMode>& modes = {});

}  // namespace modal
}  // namespace motion

#endif
