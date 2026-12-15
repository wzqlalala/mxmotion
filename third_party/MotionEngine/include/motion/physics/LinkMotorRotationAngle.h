#ifndef MOTION_LINKMOTORROTATIONANGLE_H
#define MOTION_LINKMOTORROTATIONANGLE_H

#include "motion/physics/LinkMotorRotation.h"

namespace motion {

/// A motor that enforces the rotation angle r(t) between two frames on two bodies, using a rheonomic constraint.
/// The r(t) angle of frame A rotating on Z axis of frame B, is imposed via an exact function of time f(t),
/// and an optional angle offset:
///    r(t) = f(t) + offset
/// Note: no compliance is allowed, so if the actuator hits an undeformable obstacle it hits a pathological
/// situation and the solver result can be unstable/unpredictable.
/// Think at it as a servo drive with "infinitely stiff" control.
/// This type of motor is very easy to use, stable and efficient, and should be used if the 'infinitely stiff'
/// control assumption  is a good approximation of what you simulate (e.g., very good and reactive controllers).
/// By default it is initialized with linear ramp: df/dt= 1.
/// Use SetAngleFunction() to change to other motion functions.

class MotionApi MotionLinkMotorRotationAngle : public MotionLinkMotorRotation {
  public:
    MotionLinkMotorRotationAngle();
    MotionLinkMotorRotationAngle(const MotionLinkMotorRotationAngle& other);
    virtual ~MotionLinkMotorRotationAngle();

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkMotorRotationAngle* Clone() const override { return new MotionLinkMotorRotationAngle(*this); }

    /// 设置 rotation angle function of time a(t).
    /// This function should be C0 continuous and, to prevent acceleration spikes,
    /// it should ideally be C1 continuous.
    void SetAngleFunction(const std::shared_ptr<MotionFunction> function) { SetMotorFunction(function); }

    /// 获取 rotation angle function f(t).
    std::shared_ptr<MotionFunction> GetAngleFunction() const { return GetMotorFunction(); }

    /// Get initial angle offset for f(t)=0, in [rad]. Rotation on Z of the two axes
    /// will be r(t) = f(t) + offset.
    /// By default, offset = 0
    void SetAngleOffset(double mo) { rot_offset = mo; }

    /// Get initial offset for f(t)=0, in [rad]
    double GetAngleOffset() { return rot_offset; }

    /// 获取 current actuator reaction torque [Nm]
    virtual double GetMotorTorque() const override { return -this->react_torque.z(); }

    void Update(double mytime, bool update_assets) override;

    //
    // STATE FUNCTIONS
    //
    virtual void IntLoadConstraint_Ct(const unsigned int off, MotionVectorDynamic<>& Qc, const double c) override;

    //
    // SOLVER INTERFACE (OLD)
    //
    virtual void ConstraintsBiLoad_Ct(double factor = 1) override;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  private:
    double rot_offset;
};

MOTION_CLASS_VERSION(MotionLinkMotorRotationAngle, 0)

}  // end namespace motion

#endif
