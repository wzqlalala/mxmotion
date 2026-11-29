#ifndef MOTION_LINKMOTORLINEARSPEED_H
#define MOTION_LINKMOTORLINEARSPEED_H

#include "motion/physics/LinkMotorLinear.h"
#include "motion/solver/VariablesGeneric.h"

namespace motion {

/// A linear motor that enforces the speed v(t) between two frames on two bodies, using a rheonomic constraint.
/// Note: no compliance is allowed, so if the actuator hits an undeformable obstacle it hits a pathological
/// situation and the solver result can be unstable/unpredictable.
/// Think at it as a servo drive with "infinitely stiff" control.
/// This type of motor is very easy to use, stable and efficient, and should be used if the 'infinitely stiff'
/// control assumption is a good approximation of what you simulate (e.g., very good and reactive controllers).
/// By default it is initialized with constant speed: df/dt= 1.
/// Use SetSpeedFunction() to change to other speed functions.

class MotionApi MotionLinkMotorLinearSpeed : public MotionLinkMotorLinear {
  public:
    MotionLinkMotorLinearSpeed();
    MotionLinkMotorLinearSpeed(const MotionLinkMotorLinearSpeed& other);
    virtual ~MotionLinkMotorLinearSpeed();

    // ��ʼ��ƽ���ٶ�����
    virtual void Initialize(std::shared_ptr<MotionBodyFrame> mbody1,
                            std::shared_ptr<MotionBodyFrame> mbody2,
                            bool pos_are_relative,
                            MotionFrame<> mframe1,
                            MotionFrame<> mframe2) override;

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkMotorLinearSpeed* Clone() const override { return new MotionLinkMotorLinearSpeed(*this); }

    /// 设置 speed function of time v(t).
    /// To prevent acceleration pikes, this function should be C0 continuous.
    void SetSpeedFunction(const std::shared_ptr<MotionFunction> function) { SetMotorFunction(function); }

    /// 获取 speed function v(t).
    std::shared_ptr<MotionFunction> GetSpeedFunction() const { return GetMotorFunction(); }

    /// Get initial offset, by default = 0.
    void SetMotionOffset(double mo) { pos_offset = mo; }

    /// Get initial offset.
    double GetMotionOffset() { return pos_offset; }

    /// Set if the constraint must avoid position drift. If true, it
    /// means that the constraint is satisfied also at the position level,
    /// by integrating the velocity in a separate auxiliary state. Default, true.
    void SetAvoidPositionDrift(bool mb) { this->avoid_position_drift = mb; }

    /// Set if the constraint is in "avoid position drift" mode.
    bool GetAvoidPositionDrift() { return this->avoid_position_drift; }

    /// 获取 current actuator reaction force [N]
    virtual double GetMotorForce() const override { return -this->react_force.x(); }

    void Update(double mytime, bool update_assets = true) override;

    //
    // STATE FUNCTIONS
    //

    virtual int GetDOF() override { return 1; }

    MotionVariablesGeneric& Variables() { return variable; }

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
    virtual void IntStateGatherAcceleration(const unsigned int off_a, MotionStateDelta& a) override;
    virtual void IntStateScatterAcceleration(const unsigned int off_a, const MotionStateDelta& a) override;
    virtual void IntLoadResidual_F(const unsigned int off, MotionVectorDynamic<>& R, const double c) override;
    virtual void IntLoadResidual_Mv(const unsigned int off,
                                    MotionVectorDynamic<>& R,
                                    const MotionVectorDynamic<>& w,
                                    const double c) override;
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

    virtual void IntLoadConstraint_Ct(const unsigned int off, MotionVectorDynamic<>& Qc, const double c) override;

    //
    // SOLVER INTERFACE (OLD)
    //

    virtual void VariablesFbReset() override;
    virtual void VariablesFbLoadForces(double factor = 1) override;
    virtual void VariablesQbLoadSpeed() override;
    virtual void VariablesFbIncrementMq() override;
    virtual void VariablesQbSetSpeed(double step = 0) override;
    virtual void InjectVariables(MotionSystemDescriptor& mdescriptor) override;

    virtual void ConstraintsBiLoad_Ct(double factor = 1) override;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  private:
    double pos_offset;

    MotionVariablesGeneric variable;

    double aux_dt;  // used for integrating speed, = pos
    double aux_dtdt;

    bool avoid_position_drift;
};

MOTION_CLASS_VERSION(MotionLinkMotorLinearSpeed, 0)

}  // end namespace motion

#endif
