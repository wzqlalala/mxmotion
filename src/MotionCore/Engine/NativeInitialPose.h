#pragma once
#include "NativeMotionSolver.h"

namespace MotionOcc {
class NativeMotionSystem;
// 在新的时间原点重新装配、校核。只保留刚体状态，不保存积分器的内部历史。
bool scenarioFromFrame(const NativeMotionDocument& doc,const RigidResult& result,int frame,
                       bool velocities,bool restartSequence,QJsonObject& scenario,QString& error);
void applyInitialPose(NativeMotionSystem& system,const NativeMotionInput& input);
QString checkInitialPose(const NativeMotionSystem& system,const QJsonObject& scenario);
} // namespace MotionOcc
