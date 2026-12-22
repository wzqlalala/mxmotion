#pragma once
#include "NativeMotionDocument.h"
#include <QVector>

namespace motion {struct ScalarChannelHistory;}
namespace MotionOcc {
class NativeMotionSystem;
struct AircraftChannel {
    int id;
    QString variable,unit;
    const motion::ScalarChannelHistory* history;
    double factor;
};
QString aircraftMountIssue(const NativeMotionDocument& doc,const QJsonObject& mount);
void prepareAircraftStruts(NativeMotionSystem& system,const NativeMotionDocument& doc);
QVector<AircraftChannel> aircraftStrutChannels(const NativeMotionSystem& system,const NativeMotionDocument& doc);
}  // namespace MotionOcc
