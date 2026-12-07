#ifndef MOTION_TIMESTEPPER_CONTACT_ADAPTIVE_H
#define MOTION_TIMESTEPPER_CONTACT_ADAPTIVE_H

#include <functional>

#include "motion/core/ApiCE.h"
#include "motion/timestepper/Timestepper.h"

namespace motion {

class MotionSystem;

/// 针对高速冲击与解析/网格 3D 接触的自适应 Newmark(γ=0.52, β=0.27) 积分器：
/// - 自由飞行时按防穿透步长上界推进；
/// - 首次发生接触时自动回滚至接触前状态并以 10 μs 细步捕获真实首触时刻，杜绝虚假能量注入。
class MotionApi MotionTimestepperContactAdaptive final : public MotionTimestepperNewmark {
  public:
    MotionTimestepperContactAdaptive(MotionSystem* sys,
                                     const MotionTimestepperNewmark& configured,
                                     double minHalfThicknessMm,
                                     bool hasAnalyticImpact,
                                     std::function<void()> onPrepareDescriptor = {},
                                     std::function<void()> onSubstepAccepted = {});

    void Advance(double outputInterval) override;

  private:
    MotionSystem* m_sys = nullptr;
    double m_minHalfThick = 5.0;
    bool m_hasAnalyticImpact = false;
    std::function<void()> m_onPrepareDescriptor;
    std::function<void()> m_onSubstepAccepted;
};

}  // namespace motion

#endif
