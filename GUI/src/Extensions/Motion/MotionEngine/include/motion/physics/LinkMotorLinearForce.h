#ifndef MOTION_LINKMOTORLINEARFORCE_H
#define MOTION_LINKMOTORLINEARFORCE_H

#include "motion/physics/LinkMotorLinear.h"

namespace motion {

/// A linear motor that applies a force between two frames on two bodies.
/// Differently from the MotionLinkMotorLinearPosition and MotionLinkMotorLinearSpeed,
/// this does not enforce precise motion via constraint.
/// Example of application:
/// - mimic a PID controlled system with some feedback (user-defined)
/// - force that is updated by a cosimulation
/// - force from a human-in-the-loop setpoint
/// Use SetForceFunction() to change to other force function (default zero force).

class MotionApi MotionLinkMotorLinearForce : public MotionLinkMotorLinear {
  public:
    MotionLinkMotorLinearForce();
    MotionLinkMotorLinearForce(const MotionLinkMotorLinearForce& other);
    virtual ~MotionLinkMotorLinearForce();

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkMotorLinearForce* Clone() const override { return new MotionLinkMotorLinearForce(*this); }

    /// 设置 force function of time F(t).
    void SetForceFunction(const std::shared_ptr<MotionFunction> function) { SetMotorFunction(function); }

    /// 获取 force function F(t).
    std::shared_ptr<MotionFunction> GetForceFunction() const { return GetMotorFunction(); }

    /// 获取 current actuator reaction force.
    virtual double GetMotorForce() const override { return m_func->Get_y(GetMotionTime()); }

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

MOTION_CLASS_VERSION(MotionLinkMotorLinearForce, 0)

}  // end namespace motion

#endif
