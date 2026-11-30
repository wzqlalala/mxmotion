#pragma once

#include "NativeMotionGeometry.h"
namespace mMotionFlexBridge { struct FlexInput; }

namespace MotionOcc {

// 运动副只绑定本次缩减实际写入的 RBE2 主节点。
QJsonObject autoFlexJointBindings(const NativeFlexGeometry& flex, const std::vector<int>& masterIds);
bool usesIndependentReduction(const NativeFlexGeometry& flex);
mMotionFlexBridge::FlexInput makeAutoFlexCmsInput(const NativeFlexGeometry& flex,
                                                   const NativeMotionDocument& document);
// 副本仅供本次计算，工程继续保存自动柔性体的材料、网格及接口。
bool prepareReducedAutoFlexInput(const NativeMotionInput& source, NativeMotionInput& prepared,
                                const SolverCallbacks& callbacks);

} // namespace MotionOcc
