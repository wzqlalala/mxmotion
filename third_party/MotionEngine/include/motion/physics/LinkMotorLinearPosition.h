#ifndef MOTION_LINKMOTORLINEARPOSITION_H
#define MOTION_LINKMOTORLINEARPOSITION_H

#include "motion/physics/LinkMotorLinear.h"

namespace motion {

/// A linear motor that enforces the position x(t) between two frames on two bodies, using a rheonomic constraint.
/// The x(t) position of frame A sliding on x axis of frame B, is imposed via an exact function of time f(t),
/// and an optional offset:
///    x(t) = f(t) + offset
/// Note: no compliance is allowed, so if the actuator hits an undeformable obstacle it hits a pathological
/// situation and the solver result can be unstable/unpredictable.
/// Think at it as a servo drive with "infinitely stiff" control.
/// This type of motor is very easy to use, stable and efficient, and should be used if the 'infinitely stiff'
/// control assumption is a good approximation of what you simulate (e.g., very good and reactive controllers).
/// By default it is initialized with linear ramp: df/dt= 1.
/// Use SetMotionFunction() to change to other motion functions.

class MotionApi MotionLinkMotorLinearPosition : public MotionLinkMotorLinear {
  public:
    MotionLinkMotorLinearPosition();
    MotionLinkMotorLinearPosition(const MotionLinkMotorLinearPosition& other);
    virtual ~MotionLinkMotorLinearPosition();

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkMotorLinearPosition* Clone() const override { return new MotionLinkMotorLinearPosition(*this); }

    /// 设置 position function of time p(t).
    /// This function should be C0 continuous and, to prevent acceleration spikes,
    /// it should ideally be C1 continuous.
    void SetMotionFunction(const std::shared_ptr<MotionFunction> function) { SetMotorFunction(function); }

    /// 获取 position function p(t).
    std::shared_ptr<MotionFunction> GetMotionFunction() const { return GetMotorFunction(); }

    /// Get initial offset for f(t)=0. Position on x of the two axes
    /// will be x(t) = f(t) + offset.
    /// By default, offset = 0
    void SetMotionOffset(double mo) { pos_offset = mo; }

    /// Get initial offset for f(t)=0.
    double GetMotionOffset() { return pos_offset; }

    /// 获取 current actuator reaction force [N], as applied to slider
    virtual double GetMotorForce() const override { return -this->react_force.x(); }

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
    double pos_offset;
};

MOTION_CLASS_VERSION(MotionLinkMotorLinearPosition, 0)

}  // end namespace motion

#endif
