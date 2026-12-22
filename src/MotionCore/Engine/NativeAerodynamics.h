#pragma once
#include "NativeBodyLoads.h"

namespace MotionOcc {
// 准定常气动载荷。气流输入为全局速度，作用点和升力参考法向随刚体运动。
MxPluginSdk::BodyLoadDefinition aerodynamicDefinition(const NativeMotionDocument& doc,const QJsonObject& row,bool build);
QString aerodynamicIssue(const NativeMotionDocument& doc,const QJsonObject& row);
} // namespace MotionOcc
