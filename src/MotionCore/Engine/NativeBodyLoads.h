#pragma once
#include "NativeMeasurementSignals.h"
#include "MxPluginSdk/MxBodyLoadSdk.h"

namespace MotionOcc {
class NativeMotionSystem;
bool registerBodyLoadProvider(const MxPluginSdk::IBodyLoadProvider* provider);
QJsonObject bodyLoadInputs(QJsonObject extensions);
QStringList bodyLoadUsers(const NativeMotionDocument& doc,int bodyId);
QVector<NativeSignal> bodyLoadSignals(const NativeMotionDocument& doc);
void installNativeBodyLoads(NativeMotionSystem& system,const NativeMotionDocument& doc);
}
