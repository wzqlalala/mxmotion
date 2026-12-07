#ifndef MOTION_TIMESTEPPER_MODAL_RADAU_H
#define MOTION_TIMESTEPPER_MODAL_RADAU_H

#include <memory>

#include "motion/core/ApiCE.h"
#include "motion/physics/System.h"
#include "motion/timestepper/Timestepper.h"

namespace motion {

/// 光滑二阶降阶系统的三阶段五阶 Radau IIA 隐式配点积分器（支持 SO(3) 局部旋转与双边完整约束）。
class MotionApi MotionTimestepperModalRadau final : public MotionTimestepperIIorder {
  public:
    MotionTimestepperModalRadau(MotionSystem& system, double maxStep, double relativeForceTolerance = 1e-8);
    ~MotionTimestepperModalRadau() override;

    void Advance(double dt) override;

  private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

}  // namespace motion

#endif
