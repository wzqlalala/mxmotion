#ifndef MOTION_SHAFTSMOTORTORQUE_H
#define MOTION_SHAFTSMOTORTORQUE_H

#include "motion/functions/Function.h"
#include "motion/physics/ShaftsMotor.h"

namespace motion {

/// A motor that applies a torque between two MotionShaft shafts, a bit
/// like the simplier MotionShaftsTorque, with some differences, ex. here
/// torque can be a MotionFunction.
/// Differently from the MotionLinkMotorRotationAngle and
/// MotionLinkMotorRotationSpeed, this does not enforce precise
/// motion via constraint.
/// Example of application:
/// - mimic a PID controlled system with
///   some feedback (that is up to you too implement)
/// - force that is updated by a cosimulation
/// - force from a man-in-the-loop setpoint
/// Use SetTorqueFunction() to change to other force function (by
/// default is no force), possibly introduce some custom MotionFunction
/// of yours that is updated at each time step.

class MotionApi MotionShaftsMotorTorque : public MotionShaftsMotorBase {
  private:
    std::shared_ptr<MotionFunction> f_torque;

  public:
    MotionShaftsMotorTorque();
    MotionShaftsMotorTorque(const MotionShaftsMotorTorque& other);
    ~MotionShaftsMotorTorque() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionShaftsMotorTorque* Clone() const override { return new MotionShaftsMotorTorque(*this); }

    /// 设置 torque function T(t). In [Nm]. It is a function of time.
    void SetTorqueFunction(const std::shared_ptr<MotionFunction> mf) { f_torque = mf; }

    /// 获取 torque function F(t).
    std::shared_ptr<MotionFunction> GetTorqueFunction() { return f_torque; }

    /// 获取 current actuator reaction torque [Nm]
    virtual double GetMotorTorque() const override { return this->f_torque->Get_y(this->GetMotionTime()); }

    /// Update all auxiliary data
    virtual void Update(double mytime, bool update_assets = true) override;

    // (override/implement interfaces for global state vectors, see MotionPhysicsItem for comments.)
    virtual void IntLoadResidual_F(const unsigned int off, MotionVectorDynamic<>& R, const double c) override;

    // Old...
    virtual void VariablesFbLoadForces(double factor) override;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

MOTION_CLASS_VERSION(MotionShaftsMotorTorque, 0)

}  // end namespace motion

#endif
