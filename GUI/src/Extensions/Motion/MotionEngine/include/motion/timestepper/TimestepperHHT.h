#ifndef MOTION_TIMESTEPPER_HHT_H
#define MOTION_TIMESTEPPER_HHT_H

#include "motion/timestepper/Timestepper.h"

namespace motion {

/// @addtogroup motion_时间步进器
/// @{

/// 二阶系统的 HHT 隐式积分器实现。
/// 该时间步进器以加速度为基本未知量，支持自适应时间步长，
/// 并可选择使用修正 Newton 方法求解由积分离散产生的非线性问题。
class MotionApi MotionTimestepperHHT : public MotionTimestepperIIorder, public MotionImplicitIterativeTimestepper {

  public:
    /// 旧接口兼容枚举。HHT 求解流程始终使用加速度形式。
    enum HHT_Mode {
        ACCELERATION,
        POSITION,
    };

  private:
    double alpha;   ///< HHT 方法参数：-1/3 <= alpha <= 0。
    double gamma;   ///< HHT 方法参数：gamma = 1/2 - alpha。
    double beta;    ///< HHT 方法参数：beta = (1 - alpha)^2 / 4。
    HHT_Mode mode;  ///< 仅为旧接口和归档兼容保留，不参与计算。
    bool scaling;   ///< 仅为旧接口和归档兼容保留，不参与计算。

    MotionStateDelta Da;        ///< 加速度状态修正量。
    MotionVectorDynamic<> Dl;   ///< 拉格朗日乘子修正量。
    MotionState Xnew;           ///< 新时刻位置的当前迭代估计值。
    MotionStateDelta Vnew;      ///< 新时刻速度的当前迭代估计值。
    MotionStateDelta Anew;      ///< 新时刻加速度的当前迭代估计值。
    MotionVectorDynamic<> Lnew; ///< 新时刻拉格朗日乘子的当前迭代估计值。
    MotionVectorDynamic<> R;    ///< 非线性系统的动力学残差。
    MotionVectorDynamic<> Rold; ///< 与上一收敛状态有关的残差项。
    MotionVectorDynamic<> Qc;   ///< 非线性系统的约束残差。

    bool constraint_projection = true;  ///< 接受子步后满足速度与加速度约束。

    bool step_control;            ///< 是否启用步长控制。
    int maxiters_success;         ///< 将子步计为成功子步所允许的最大 Newton-Raphson 迭代次数。
    int req_successful_steps;     ///< 增大步长前所需的连续成功子步数。
    double step_increase_factor;  ///< 步长放大系数，必须大于 1。
    double step_decrease_factor;  ///< 步长缩小系数，必须小于 1。
    double h_min;                 ///< 允许的最小内部步长。
    double h;                     ///< 当前内部步长。
    int num_successful_steps;     ///< 连续成功子步计数。

    bool modified_Newton;    ///< 是否使用修正 Newton 方法。
    bool matrix_is_current;  ///< 当前 Newton 矩阵是否为最新矩阵。
    bool call_setup;         ///< 本轮是否需要调用求解器的 Setup 函数。

    MotionVectorDynamic<> ewtS;  ///< 状态变量的误差权重向量。
    MotionVectorDynamic<> ewtL;  ///< 拉格朗日乘子的误差权重向量。

    bool convergence_trend_flag = true;  ///< 表示当前迭代收敛趋势的标志。
    double threshold_R = 1e12;            ///< 旧接口兼容参数，不再参与收敛或发散判断。

  public:
    MotionTimestepperHHT(MotionIntegrableIIorder* intgr = nullptr);

    virtual Type GetType() const override { return Type::HHT; }

    /// 设置数值阻尼参数。
    /// 参数必须位于区间 [-1/3, 0] 内；越接近 -1/3，数值阻尼越强。
    /// 参数越接近 0，数值阻尼越弱；取 0 时等价于梯形法。
    /// 方法系数 gamma 和 beta 将根据 alpha 自动计算。
    void SetAlpha(double malpha);

    /// 返回当前 HHT 参数 alpha。
    double GetAlpha() { return alpha; }

    /// 兼容旧代码的模式设置接口。
    /// 该设置不再影响求解流程，HHT 始终以加速度为基本未知量。
    void SetMode(HHT_Mode) { mode = ACCELERATION; }

    /// 兼容旧代码的方程缩放设置接口。
    /// 该设置不再影响求解流程。
    void SetScaling(bool) { scaling = false; }

    /// 启用或关闭步长控制。
    /// 默认启用步长控制。
    void SetStepControl(bool val) { step_control = val; }

    /// 开启速度/加速度约束投影；关闭时使用原始 I3 HHT。
    void SetConstraintProjection(bool val) { constraint_projection = val; }

    /// 设置最小内部步长。
    /// 当内部步长减小到该下限以下时抛出异常。
    void SetMinStepSize(double min_step) { h_min = min_step; }

    /// 设置将子步计入连续成功子步时所允许的最大迭代次数。
    void SetMaxItersSuccess(int iters) { maxiters_success = iters; }

    /// 设置考虑增大步长前所需的最少连续成功内部子步数。
    /// 每个成功子步的迭代次数必须不超过 maxiters_success。
    void SetRequiredSuccessfulSteps(int num_steps) { req_successful_steps = num_steps; }

    /// 设置步长放大系数。
    /// 该值必须大于 1。
    void SetStepIncreaseFactor(double factor) { step_increase_factor = factor; }

    /// 设置步长缩小系数。
    /// 该值必须小于 1。
    void SetStepDecreaseFactor(double factor) { step_decrease_factor = factor; }

    /// 启用或关闭修正 Newton 方法。
    /// 启用后，每个子步通常只计算、装配并分解一次 Newton 矩阵；
    /// 当使用旧矩阵无法收敛时，也需要重新计算矩阵。
    /// 关闭后，非线性求解器在每轮迭代中都会重新计算 Newton 矩阵。
    /// 默认启用修正 Newton 方法。
    void SetModifiedNewton(bool val) { modified_Newton = val; }

    /// 执行一个积分时间步。
    virtual void Advance(const double dt  ///< 要推进的时间步长。
                         ) override;

    /// 返回当前时间步内迭代趋于收敛还是发散的指示标志。
    /// 当当前迭代结果不理想时，可根据该标志采用更保守的设置重新计算，
    /// 例如减小固定步长或关闭修正 Newton 方法。
    bool GetConvergenceFlag() const { return convergence_trend_flag; }

    /// 兼容旧代码的残差阈值设置接口。
    /// 固定残差阈值具有模型规模依赖性，因此不再用于提前终止 Newton 迭代。
    void SetThreshold_R(double mv) { threshold_R = mv; }

    /// 返回旧接口保存的残差阈值。
    double GetThreshold_R() const { return threshold_R; }

    /// 将瞬态数据序列化到归档。
    virtual void ArchiveOUT(MotionArchiveOut& archive) override;

    /// 从归档反序列化瞬态数据。
    virtual void ArchiveIN(MotionArchiveIn& archive) override;

  private:
    void ProjectConstraints(MotionIntegrableIIorder* integrable);
    void UpdateKinematics(MotionIntegrableIIorder* integrable);
    void Prepare(MotionIntegrableIIorder* integrable);
    bool Increment(MotionIntegrableIIorder* integrable);
    bool CheckConvergence();
    void CalcErrorWeights(const MotionVectorDynamic<>& x, double rtol, double atol, MotionVectorDynamic<>& ewt);
};

/// @} motion_时间步进器

}  // motion 命名空间结束

#endif
