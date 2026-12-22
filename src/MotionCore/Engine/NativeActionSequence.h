#pragma once
#include "NativeMotionSolver.h"
#include <memory>
#include <QMap>

namespace MotionOcc {
class NativeActionSequence;
QMap<int,double> actionPreviewEndTimes(const QJsonArray& rows);
bool actionMeasureHasComponents(const NativeMotionDocument& doc,const QJsonObject& sensor);
QVector<int> actionPredecessors(const QJsonObject& row);
double actionReadyTime(const QJsonObject& row,const QMap<int,double>& completed);
bool exportActionEvents(const QJsonArray& events,const QString& path,QString& error);
bool validateActionSequence(const NativeMotionDocument& doc,const QJsonObject& scenario,QString& error);
std::shared_ptr<NativeActionSequence> installActionSequence(NativeMotionSystem& system,const NativeMotionInput& input);
double nextActionStep(const std::shared_ptr<NativeActionSequence>& sequence,NativeMotionSystem& system,
                      double current,double target);
bool acceptActionFrame(const std::shared_ptr<NativeActionSequence>& sequence,NativeMotionSystem& system);
void appendActionResults(const std::shared_ptr<NativeActionSequence>& sequence,RigidResult& result);
struct SequenceEnd {};
}
