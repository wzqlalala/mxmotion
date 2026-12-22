#pragma once

#include "RigidMotion.h"

namespace motion { struct state_kinematic; }

namespace MotionOcc {

// 同一份分量、单位及角度约定用于已接受步的实时读数和完整结果。
struct KinematicField {
    QString name;
    QString secondName;
    QString unit;
    Vector3d (*read)(const motion::state_kinematic&);
};

const std::array<KinematicField,7>& kinematicFields();
}
