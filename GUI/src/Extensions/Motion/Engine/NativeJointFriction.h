#pragma once
#include "NativeMeasurementSignals.h"

namespace MotionOcc {
class NativeMotionSystem;
struct JointDamping {
    double translation=0.; // N·s/mm
    double rotation=0.;    // N·mm·s/rad
};
JointDamping jointDamping(const QJsonObject& joint);
QString jointFrictionIssue(const QJsonObject& joint,const QString& variable={});
QVector<NativeSignal> jointFrictionSignals(const NativeMotionDocument& doc);
void installJointFrictionMeasurements(NativeMotionSystem& system,const NativeMotionDocument& doc);
}
