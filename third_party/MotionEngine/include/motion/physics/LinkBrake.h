#ifndef MOTION_LINKBRAKE_H
#define MOTION_LINKBRAKE_H

#include "motion/physics/LinkLock.h"

namespace motion {

/// Link representing a brake between two rigid bodies,
/// including the sticking effect.
/// It could be used to represent also linear brakes.
/// This constraint can behave also as a clutch.
///
///  ***OBSOLETE***: consider using a MotionLinkMotorRotation and add a MotionShaftsClutch between shafts
class MotionApi MotionLinkBrake : public MotionLinkLock {
  protected:
    double brake_torque;  ///< applied torque.
    double stick_ratio;  ///< static sticking torque = stick ratio * brake torque (if <1, sticking effect is turned off)

    int brake_mode;  ///< default works as traditional rotating brake, but can also be linear, on x

    enum eChBrmode { BRAKE_ROTATION = 0, BRAKE_TRANSLATEX };

    int last_dir;     ///< 0= clockwise, 1= anticlockw.  -- internal
    bool must_stick;  ///< if true, change DOF mask to add link -- internal

  public:
    MotionLinkBrake();
    MotionLinkBrake(const MotionLinkBrake& other);
    virtual ~MotionLinkBrake() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkBrake* Clone() const override { return new MotionLinkBrake(*this); }

    virtual void UpdateTime(double time) override;
    virtual void UpdateForces(double mytime) override;

    virtual void SetDisabled(bool mdis) override;

    double Get_brake_torque() { return brake_torque; }
    void Set_brake_torque(double mset) { brake_torque = mset; }
    double Get_stick_ratio() { return stick_ratio; }
    void Set_stick_ratio(double mset) { stick_ratio = mset; }
    int Get_brake_mode() { return brake_mode; }
    void Set_brake_mode(int mmode);

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

MOTION_CLASS_VERSION(MotionLinkBrake, 0)

}  // end namespace motion

#endif
