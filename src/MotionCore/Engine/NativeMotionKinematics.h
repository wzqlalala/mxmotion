#pragma once
#pragma execution_character_set("utf-8")

#include "MotionBaseCompat.h"

#include <QString>
#include <functional>

class QJsonObject;

namespace MotionOcc {

class NativeMotionSystem;
struct SolverCallbacks;

// 时序到位检查使用真实转角。把四元数残差控制到微度量级，避免不同输出间隔改变触发时刻。
inline constexpr double sequencePositionTolerance = 5.e-9;

/**
 * @brief 纯运动学与逆动力学序列求解统计报告
 */
struct NativeKinematicReport {
    int stepCount = 0;                 ///< 完成的运动学时间步总数
    int totalIterations = 0;           ///< 累计位置约束 Newton-Raphson 迭代次数
    int maxStepIterations = 0;         ///< 单步最大位置迭代次数
    int mechanicalDof = 0;             ///< 机构机械广义速度维数
    int constraintRank = 0;            ///< 双边几何与驱动约束雅可比数值秩
    int residualMobility = 0;          ///< 剩余未受运动学驱动锁定的自由度数
    double maxPositionResidual = 0.0;  ///< 全程最大位置约束残差范数
    double maxVelocityResidual = 0.0;  ///< 全程最大速度约束残差范数
    bool inverseDynamicsSolved = true; ///< 是否已同步完成逆动力学关节反力与所需驱动力矩反求
    QString description() const;
};

/**
 * @brief 执行纯运动学步进与逆动力学反力求解
 *
 * 在 [0, durationSec] 区间内按 stepSizeSec 逐帧直接求解：
 *   1) 非线性几何与驱动位置约束方程 \Phi(q_k, t_k) = 0（支持位置驱动、速度驱动 Simpson 精确积分及冗余闭环机构列主元 QR 最小范数装配）；
 *   2) 精确一阶运动学速度方程 \Phi_q \dot{q}_k = -\Phi_t；
 *   3) 精确二阶运动学加速度方程 \Phi_q \ddot{q}_k = \gamma 及逆动力学拉格朗日乘子 \Phi_q^T \lambda_k = F_{ext} - M \ddot{q}_k，
 *      自动回填各运动副约束支反力与驱动器所需驱动力/力矩，全程不依赖动力学时间积分器。
 */
MX_EXT_MOTION_EXPORT NativeKinematicReport solveKinematicNativeMotion(
    NativeMotionSystem& system,
    const QJsonObject& scenario,
    double durationSec,
    double stepSizeSec,
    const SolverCallbacks& callbacks,
    const std::function<void(double, int)>& onStepAccepted = {});

// 内部调度入口。保留上方原有导出签名；在正常输出序列中插入条件及动作边界。
NativeKinematicReport solveScheduledKinematicNativeMotion(
    NativeMotionSystem& system, const QJsonObject& scenario, double durationSec, double stepSizeSec,
    const SolverCallbacks& callbacks, const std::function<void(double, int)>& onStepAccepted,
    const std::function<double(double, double)>& nextFrame);

} // namespace MotionOcc
