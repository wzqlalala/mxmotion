#pragma once

#include "motion/timestepper/TimestepperModalRadau.h"

namespace MotionOcc {

/// 光滑二阶降阶系统的三阶段五阶 Radau IIA 配点积分器（已下沉至 motionengine）。
using NativeModalRadau = motion::MotionTimestepperModalRadau;

}  // namespace MotionOcc
