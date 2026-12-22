#pragma once
#include <QJsonObject>

namespace MotionOcc {
// 关节坐标 q 以动作体相对基本体沿副轴为正。行程 s 始终以活塞杆伸出为正。
inline double actuatorExtensionSign(const QJsonObject& row) {
    return row.value("mountMode")=="Joint" && row.value("extensionDirection")=="AgainstAxis"?-1.:1.;
}
struct ActuatorAxisValues {
    double strokeChangeMm;
    double axisDisplacementMm;
    double axisVelocityMmS;
    double axisForceN;
};
template<class Record>
inline ActuatorAxisValues actuatorAxisValues(const QJsonObject& definition,const Record& history) {
    const auto sign=actuatorExtensionSign(definition);
    double travel=history.strokeMm-definition.value("initialStroke").toDouble();
    return {travel,sign*travel,sign*history.velocityMmS,sign*history.forceN};
}
}
