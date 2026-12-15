#ifndef MOTION_LINKMOTOR_H
#define MOTION_LINKMOTOR_H

#include "motion/physics/Body.h"
#include "motion/physics/LinkMate.h"
#include "motion/functions/Function.h"

namespace motion {

/// 基类 for all "motor" constraints between
/// two frames on two bodies.
/// Look for children classes for specialized behaviors,
/// for example motion::MotionLinkMotorRotationAngle.

class MotionApi MotionLinkMotor : public MotionLinkMateGeneric {
  public:
    MotionLinkMotor();
    MotionLinkMotor(const MotionLinkMotor& other);
    virtual ~MotionLinkMotor();

    /// 设置 actuation function of time F(t).
    /// The return value of this function has different meanings in various derived classes
    /// and can represent a position, angle, linear speed, angular speed, force, or torque.
    /// If controlling a position-level quantity (position or angle), this function must be
    /// C0 continuous (ideally C1 continuous to prevent spikes in accelerations).
    /// If controlling a velocity-level quantity (linear on angular speed), this function 
    /// should ideally be C0 continuous to prevent acceleration spikes.
    void SetMotorFunction(const std::shared_ptr<MotionFunction> function) { m_func = function; }

    /// 获取 actuation function F(t).
    std::shared_ptr<MotionFunction> GetMotorFunction() const { return m_func; }

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkMotor* Clone() const override { return new MotionLinkMotor(*this); }

    /// Update state of the LinkMotor.
    virtual void Update(double mytime, bool update_assets) override;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  protected:
    std::shared_ptr<MotionFunction> m_func;
};

MOTION_CLASS_VERSION(MotionLinkMotor, 0)

}  // end namespace motion

#endif
