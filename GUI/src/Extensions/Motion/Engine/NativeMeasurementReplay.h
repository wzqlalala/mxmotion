#pragma once
#include "NativeMotionSolver.h"

namespace MotionOcc {
// 仅从已经接受并保存的原始帧构造测量。缺少所需状态会返回失败，绝不用零值代替。
bool replayMeasurement(const NativeMotionDocument& document,const QJsonObject& sensor,
                       const RigidResult& result,ResultChannel& out,QString& error,
                       QVector<ResultChannel>* rulerChannels=nullptr);
QSet<int> inputMeasurements(const NativeMotionDocument&,int scenarioId=-1);
QStringList expressionDependents(const NativeMotionDocument&,const QString& kind,int id);
bool measurementIsInput(const NativeMotionDocument& doc,int sensorId);
}
