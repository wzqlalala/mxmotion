#ifndef MOTION_SHAFTSMOTORANGLE_H
#define MOTION_SHAFTSMOTORANGLE_H

#include "motion/physics/ShaftsMotor.h"
#include "motion/solver/ConstraintTwoGeneric.h"
#include "motion/functions/Function.h"

namespace motion {


/// A motor that enforces the rotation angle r(t) between
/// two MotionShaft shafts, using a rheonomic constraint.
/// The r(t) angle of shaft A respect to shaft B 
/// is imposed via an exact function of time f(t), and an optional
/// angle offset:
///    r(t) = f(t) + offset
/// Note: no compliance is allowed, so if the actuator hits an undeformable 
/// obstacle it hits a pathological situation and the solver result
/// can be unstable/unpredictable.
/// Think at it as a servo drive with "infinitely stiff" control.
/// This type of motor is very easy to use, stable and efficient,
/// and should be used if the 'infinitely stiff' control assumption 
/// is a good approximation of what you simulate (ex very good and
/// reactive controllers).
/// By default it is initialized with linear ramp: df/dt= 1 rad/s, use
/// SetAngleFunction() to change to other motion functions.

class MotionApi MotionShaftsMotorAngle : public MotionShaftsMotorBase {
  private:
    std::shared_ptr<MotionFunction> f_rot;
    double rot_offset;

    double violation;                   ///< constraint violation
    double motor_torque;                ///< motor torque
    MotionConstraintTwoGeneric constraint;  ///< used as an interface to the solver

  public:
    MotionShaftsMotorAngle();
    MotionShaftsMotorAngle(const MotionShaftsMotorAngle& other);
    ~MotionShaftsMotorAngle() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionShaftsMotorAngle* Clone() const override { return new MotionShaftsMotorAngle(*this); }

    /// 设置 rotation angle function f(t), in [rad]. It is a function of time. 
    /// Note that is must be C0 continuous. Better if C1 continuous too, otherwise
    /// it requires peaks in accelerations.
    void SetAngleFunction(const std::shared_ptr<MotionFunction> mf) {f_rot = mf;}

    /// 获取 rotation angle function f(t).
    std::shared_ptr<MotionFunction> GetAngleFunction() {return f_rot;}
    

    /// Get initial angle offset for f(t)=0, in [rad]. Rotation of the two axes
    /// will be r(t) = f(t) + offset.
    /// By default, offset = 0
    void SetAngleOffset(double mo) { rot_offset = mo; }

    /// Get initial offset for f(t)=0, in [rad]
    double GetAngleOffset() { return rot_offset; }

    /// Use this function after gear creation, to initialize it, given
    /// two shafts to join. The first shaft is the 'output' shaft of the motor,
    /// the second is the 'truss', often fixed and not rotating.
    /// The torque is applied to the output shaft, while the truss shafts
    /// gets the same torque but with opposite sign.
    /// Each shaft must belong to the same MotionSystem.
    bool Initialize(std::shared_ptr<MotionShaft> mshaft1,  ///< first  shaft to join (motor output shaft)
                    std::shared_ptr<MotionShaft> mshaft2   ///< second shaft to join (motor truss)
                    ) override;



    /// 获取 current motor torque between shaft2 and shaft1, expressed as applied to shaft1
    virtual double GetMotorTorque() const override { return motor_torque; }

    /// Return current constraint violation
    double GetConstraintViolation() const { return violation; }

    /// Update all auxiliary data
    virtual void Update(double mytime, bool update_assets = true) override;

    //
    // STATE FUNCTIONS
    //

    /// Number of scalar constraints
    virtual int GetDOC_c() override { return 1; }

    // (override/implement interfaces for global state vectors, see MotionPhysicsItem for comments.)
    virtual void IntStateGatherReactions(const unsigned int off_L, MotionVectorDynamic<>& L) override;
    virtual void IntStateScatterReactions(const unsigned int off_L, const MotionVectorDynamic<>& L) override;
    virtual void IntLoadResidual_CqL(const unsigned int off_L, MotionVectorDynamic<>& R, const MotionVectorDynamic<>& L, const double c) override;
    virtual void IntLoadConstraint_C(const unsigned int off, MotionVectorDynamic<>& Qc, const double c, bool do_clamp, double recovery_clamp) override;
    virtual void IntLoadConstraint_Ct(const unsigned int off, MotionVectorDynamic<>& Qc, const double c) override;
    virtual void IntToDescriptor(const unsigned int off_v, const MotionStateDelta& v, const MotionVectorDynamic<>& R, const unsigned int off_L, const MotionVectorDynamic<>& L, const MotionVectorDynamic<>& Qc) override;
    virtual void IntFromDescriptor(const unsigned int off_v,  MotionStateDelta& v,  const unsigned int off_L,  MotionVectorDynamic<>& L) override;

    // Old...

    virtual void InjectConstraints(MotionSystemDescriptor& mdescriptor) override;
    virtual void ConstraintsBiReset() override;
    virtual void ConstraintsBiLoad_C(double factor = 1, double recovery_clamp = 0.1, bool do_clamp = false) override;
    virtual void ConstraintsBiLoad_Ct(double factor = 1) override;
    virtual void ConstraintsLoadJacobians() override;
    virtual void ConstraintsFetch_react(double factor = 1) override;

    //
    // SERIALIZATION
    //

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

MOTION_CLASS_VERSION(MotionShaftsMotorAngle,0)




}  // end namespace motion

#endif
