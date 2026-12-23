#pragma once
#include "MotionReference.h"

namespace MxMotionExt::Migration {
// 仅在用户指定停用方程日志后按相同口径分配静不定反力。计算不读取参考曲线。
QString balanceHingeReactions(const MotionOcc::NativeMotionDocument& document,const MotionOcc::RigidResult& result,
                              const QString& path,Comparison& comparison);
}
