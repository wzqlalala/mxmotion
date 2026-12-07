#ifndef MOTION_CONSTRAINT_PROJECTION_H
#define MOTION_CONSTRAINT_PROJECTION_H

#include <functional>
#include <memory>
#include <utility>
#include <vector>

#include "motion/core/ApiCE.h"
#include "motion/physics/System.h"

namespace motion {

class MotionSolver;

struct MotionConstraintProjectionOptions {
    /// 弹性模态坐标区间 [offset_w, count]，用于速度约束投影时避免把刚体速度错误压入单位质量弹性模态。
    std::vector<std::pair<int, int>> elasticDofRanges;
    /// 刚性参考接口柔性体的模态坐标区间 [offset_w, count]，位置闭环投影时置零以保持已计算的弹性变形。
    std::vector<std::pair<int, int>> rigidInterfaceModalRanges;
    bool weightFlexWithStiffness = false;
    bool allowFullRankPositionProjection = false;
    bool enableSchurForBilateralQr = true;
    double acceptedStepSize = 0.0;
    int positionIterations = 50;
    double positionTolerance = 1e-6;
    /// 注入系统描述符的回调（典型实现为调用系统 protected 的 DescriptorPrepareInject）。
    std::function<void()> prepareDescriptor;
};

/// 稀疏约束位置/速度投影核心器：
/// - 缓存稀疏 Gram 矩阵 J^T J 的符号结构与 SimplicialLDLT，加速满列秩全约束刚体位置投影；
/// - 双边线性闭环支持质量/刚度加权平衡缩放 QR（MotionSolverEquilibratedQR）速度与位置投影。
class MotionApi MotionConstraintProjection {
  public:
    MotionConstraintProjection();
    ~MotionConstraintProjection();

    void ProjectConstraintVelocity(MotionSystem& system,
                                   MotionState& position,
                                   MotionStateDelta& velocity,
                                   double& time,
                                   const MotionConstraintProjectionOptions& options);

    bool TryFullRankPositionProjection(MotionSystem& system,
                                       bool timeAdjusted,
                                       const MotionConstraintProjectionOptions& options);

    void ProjectAcceptedPositions(MotionSystem& system,
                                  bool timeAdjusted,
                                  const MotionConstraintProjectionOptions& options);

    bool UsedFullRankPositionProjection() const { return m_usedFullRankPositionProjection; }
    bool UsedBilateralProjectionSolver() const { return m_usedBilateralProjectionSolver; }
    void ResetTelemetry() {
        m_usedFullRankPositionProjection = false;
        m_usedBilateralProjectionSolver = false;
    }

  private:
    struct PositionProjectionFactor;
    std::unique_ptr<PositionProjectionFactor> m_factor;
    std::shared_ptr<MotionSolver> m_bilateralProjectionSolver;
    bool m_usedFullRankPositionProjection = false;
    bool m_usedBilateralProjectionSolver = false;
};

}  // namespace motion

#endif
