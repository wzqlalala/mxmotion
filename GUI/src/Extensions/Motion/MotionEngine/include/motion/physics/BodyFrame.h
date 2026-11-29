#ifndef MOTION_BODYFRAME_H
#define MOTION_BODYFRAME_H

#include "motion/core/FrameMoving.h"
#include "motion/solver/VariablesBodyOwnMass.h"

namespace motion {

/// 类： objects that represent moving frames in space and contain state variables.
class MotionApi MotionBodyFrame : public MotionFrameMoving<double> {
  public:
    MotionBodyFrame() {}
    MotionBodyFrame(const MotionBodyFrame& other) : MotionFrameMoving<double>(other) {}

    virtual ~MotionBodyFrame() {}

    /// 返回一个 reference to the encapsulated variables, representing states (pos, speed or accel.) and forces.
    virtual MotionVariables& Variables() = 0;

    /// Transform a force applied at a point on the body  into a force and moment applied to the COM and expressed in
    /// the absolute frame.
    /// If local = true, the provided applied force and point are assumed to be expressed in body coordinates.
    /// If local = false, the provided applied force and point is assumed to be expressed in absolute coordinates.
    void To_abs_forcetorque(const MotionVector<>& force,
                            const MotionVector<>& appl_point,
                            bool local,
                            MotionVector<>& resultforce,
                            MotionVector<>& resulttorque);

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

MOTION_CLASS_VERSION(MotionBodyFrame,0)


}  // end namespace motion

#endif
