#ifndef MOTION_SHAFTSMOTORSPEED_H
#define MOTION_SHAFTSMOTORSPEED_H

#include "motion/physics/ShaftsMotor.h"
#include "motion/solver/ConstraintTwoGeneric.h"
#include "motion/solver/VariablesGeneric.h"
#include "motion/functions/Function.h"

namespace motion {


/// A motor that enforces the angular speed w(t) between
/// two MotionShaft shafts, using a rheonomic constraint.
/// Note: no compliance is allowed, so if the actuator hits an undeformable 
/// obstacle it hits a pathological situation and the solver result
/// can be unstable/unpredictable.
/// Think at it as a servo drive with "infinitely stiff" control.
/// This type of motor is very easy to use, stable and efficient,
/// and should be used if the 'infinitely stiff' control assumption 
/// is a good approximation of what you simulate (ex very good and
/// reactive controllers).
/// By default it is initialized with constant angular speed: df/dt= 1 rad/s, use
/// SetSpeedFunction() to change to other speed functions.

class MotionApi MotionShaftsMotorSpeed : public MotionShaftsMotorBase {

  private:

    std::shared_ptr<MotionFunction> f_speed;
    double rot_offset;

    MotionVariablesGeneric variable;

    double aux_dt; // used for integrating speed, = angle
    double aux_dtdt;

    bool avoid_angle_drift;

    double motor_torque;
    MotionConstraintTwoGeneric constraint;  ///< used as an interface to the solver

  public:
    MotionShaftsMotorSpeed();
    MotionShaftsMotorSpeed(const MotionShaftsMotorSpeed& other);
    ~MotionShaftsMotorSpeed() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionShaftsMotorSpeed* Clone() const override { return new MotionShaftsMotorSpeed(*this); }

 
    /// 设置 angular speed function w(t), in [rad/s]. It is a function of time. 
    /// Best if C0 continuous, otherwise it gives peaks in accelerations.
    void SetSpeedFunction(const std::shared_ptr<MotionFunction> mf) {f_speed = mf;}

    /// 获取 speed function w(t). In [rad/s].
    std::shared_ptr<MotionFunction> GetSpeedFunction() {return f_speed;}
    

    /// Get initial offset, in [rad]. By default = 0.
    void SetAngleOffset(double mo) { rot_offset = mo; }

    /// Get initial offset, in [rad].
    double GetAngleOffset() { return rot_offset; }

    /// Set if the constraint must avoid angular drift. If true, it 
    /// means that the constraint is satisfied also at the rotation level,
    /// by integrating the velocity in a separate auxiliary state. Default, true.
    void SetAvoidAngleDrift(bool mb) {this->avoid_angle_drift = mb;}

    /// Set if the constraint is in "avoid angle drift" mode.
    bool GetAvoidAngleDrift() { return this->avoid_angle_drift;}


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

    /// Update all auxiliary data 
    virtual void Update(double mytime, bool update_assets = true) override;


    //
    // STATE FUNCTIONS
    //

    /// Number of scalar constraints
    virtual int GetDOF() override { return 1; } 
    virtual int GetDOC_c() override { return 1; }

    // (override/implement interfaces for global state vectors, see MotionPhysicsItem for comments.)
    virtual void IntStateGather(const unsigned int off_x,
                                MotionState& x,
                                const unsigned int off_v,
                                MotionStateDelta& v,
                                double& T) override;
    virtual void IntStateScatter(const unsigned int off_x,
                                 const MotionState& x,
                                 const unsigned int off_v,
                                 const MotionStateDelta& v,
                                 const double T,
                                 bool full_update) override;
    virtual void IntStateGatherReactions(const unsigned int off_L, MotionVectorDynamic<>& L) override;
    virtual void IntStateScatterReactions(const unsigned int off_L, const MotionVectorDynamic<>& L) override;
    virtual void IntStateGatherAcceleration(const unsigned int off_a, MotionStateDelta& a) override;
    virtual void IntStateScatterAcceleration(const unsigned int off_a, const MotionStateDelta& a) override;
    virtual void IntLoadResidual_F(const unsigned int off, MotionVectorDynamic<>& R, const double c) override;
    virtual void IntLoadResidual_Mv(const unsigned int off,
                                    MotionVectorDynamic<>& R,
                                    const MotionVectorDynamic<>& w,
                                    const double c) override;
    virtual void IntLoadResidual_CqL(const unsigned int off_L,
                                     MotionVectorDynamic<>& R,
                                     const MotionVectorDynamic<>& L,
                                     const double c) override;
    virtual void IntLoadConstraint_C(const unsigned int off,
                                     MotionVectorDynamic<>& Qc,
                                     const double c,
                                     bool do_clamp,
                                     double recovery_clamp) override;
    virtual void IntLoadConstraint_Ct(const unsigned int off, MotionVectorDynamic<>& Qc, const double c) override;
    virtual void IntToDescriptor(const unsigned int off_v,
                                 const MotionStateDelta& v,
                                 const MotionVectorDynamic<>& R,
                                 const unsigned int off_L,
                                 const MotionVectorDynamic<>& L,
                                 const MotionVectorDynamic<>& Qc) override;
    virtual void IntFromDescriptor(const unsigned int off_v,
                                   MotionStateDelta& v,
                                   const unsigned int off_L,
                                   MotionVectorDynamic<>& L) override;

    // Old...

    virtual void InjectConstraints(MotionSystemDescriptor& mdescriptor) override;
    virtual void InjectVariables(MotionSystemDescriptor& mdescriptor) override;
    virtual void ConstraintsBiReset() override;
    virtual void ConstraintsBiLoad_C(double factor = 1, double recovery_clamp = 0.1, bool do_clamp = false) override;
    virtual void ConstraintsBiLoad_Ct(double factor = 1) override;
    virtual void ConstraintsLoadJacobians() override;
    virtual void ConstraintsFetch_react(double factor = 1) override;
    virtual void VariablesFbReset() override;
    virtual void VariablesFbLoadForces(double factor = 1) override;
    virtual void VariablesQbLoadSpeed() override;
    virtual void VariablesFbIncrementMq() override;
    virtual void VariablesQbSetSpeed(double step = 0) override;
    

    //
    // SERIALIZATION
    //

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

MOTION_CLASS_VERSION(MotionShaftsMotorSpeed,0)





}  // end namespace motion

#endif
