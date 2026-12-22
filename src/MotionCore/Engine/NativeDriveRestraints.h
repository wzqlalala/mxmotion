#pragma once
#include "NativeMotionDocument.h"

namespace MotionOcc {
// 仅对求解副本移除停用的约束。活动对象仍引用停用目标时必须阻止装配。
bool prepareActiveConstraints(NativeMotionDocument& document,QString& error);

struct DriveRestraint {
    int jointId=-1;
    QString description;
    bool locked() const {return !description.isEmpty();}
};
// 只报告能由刚性连接直接证明的锁止。其余闭环仍由求解后的约束残差判断。
DriveRestraint driveRestraint(const NativeMotionDocument& doc,int driveId);
}
