#pragma once

#include "motion/physics/System.h"
#include "motion/timestepper/Timestepper.h"
#include <memory>

namespace MotionOcc {

// 光滑二阶降阶系统的三阶段 Radau IIA 配点积分器，允许双边完整约束。
class NativeModalRadau final : public motion::MotionTimestepperIIorder {
public:
    NativeModalRadau(motion::MotionSystem& system, double maxStep, double relativeForceTolerance = 1e-8);
    ~NativeModalRadau() override;
    void Advance(double dt) override;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};

}  // namespace MotionOcc
