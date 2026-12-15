#ifndef MOTION_LINKMOTORROTATIONTORQUE_H
#define MOTION_LINKMOTORROTATIONTORQUE_H

#include "motion/physics/LinkMotorRotation.h"

namespace motion {

/// A motor that applies a torque between two frames on two bodies.
/// Differently from the MotionLinkMotorRotationAngle and MotionLinkMotorRotationSpeed,
/// this does not enforce precise motion via constraint.
/// Example of application:
/// - mimic a PID controlled system with some feedback (user-defined)
/// - force that is updated by a cosimulation
/// - force from a human-in-the-loop setpoint
/// Use SetTorqueFunction() to change to other torque function (default zero torque).

class MotionApi MotionLinkMotorRotationTorque : public MotionLinkMotorRotation {
  public:
    MotionLinkMotorRotationTorque();
    MotionLinkMotorRotationTorque(const MotionLinkMotorRotationTorque& other);
    virtual ~MotionLinkMotorRotationTorque();

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkMotorRotationTorque* Clone() const override { return new MotionLinkMotorRotationTorque(*this); }

    /// 设置 torque function of time T(t).
    void SetTorqueFunction(const std::shared_ptr<MotionFunction> function) { SetMotorFunction(function); }

    /// 获取 torque function F(t).
    std::shared_ptr<MotionFunction> GetTorqueFunction() const { return GetMotorFunction(); }

    /// 获取 current actuator reaction torque.
    virtual double GetMotorTorque() const override { return m_func->Get_y(GetMotionTime()); }

    void Update(double mytime, bool update_assets) override;

    //
    // STATE FUNCTIONS
    //
    virtual void IntLoadResidual_F(const unsigned int off, MotionVectorDynamic<>& R, const double c) override;

    //
    // SOLVER INTERFACE (OLD)
    //
    virtual void ConstraintsFbLoadForces(double factor = 1) override;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

MOTION_CLASS_VERSION(MotionLinkMotorRotationTorque, 0)

}  // end namespace motion

#endif
