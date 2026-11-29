#ifndef MOTION_SHAFTSCLUTCH_H
#define MOTION_SHAFTSCLUTCH_H

#include "motion/physics/ShaftsCouple.h"
#include "motion/solver/ConstraintTwoGenericBoxed.h"

namespace motion {

/// 类： defining a clutch or a brake (1D model) between two one-degree-of-freedom
/// parts; i.e., shafts that can be used to build 1D models of powertrains.

class MotionApi MotionShaftsClutch : public MotionShaftsCouple {
  public:
    MotionShaftsClutch();
    MotionShaftsClutch(const MotionShaftsClutch& other);
    ~MotionShaftsClutch() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionShaftsClutch* Clone() const override { return new MotionShaftsClutch(*this); }

    /// Number of scalar constraints, for statistical reasons
    virtual int GetDOC_c() override { return 1; }

    // (override/implement interfaces for global state vectors, see MotionPhysicsItem for comments.)
    virtual void IntStateGatherReactions(const unsigned int off_L, MotionVectorDynamic<>& L) override;
    virtual void IntStateScatterReactions(const unsigned int off_L, const MotionVectorDynamic<>& L) override;
    virtual void IntLoadResidual_CqL(const unsigned int off_L,
                                     MotionVectorDynamic<>& R,
                                     const MotionVectorDynamic<>& L,
                                     const double c) override;
    virtual void IntLoadConstraint_C(const unsigned int off,
                                     MotionVectorDynamic<>& Qc,
                                     const double c,
                                     bool do_clamp,
                                     double recovery_clamp) override;
    virtual void IntLoadConstraint_Ct(const unsigned int off, MotionVectorDynamic<>& Qc, const double c) override {}
    virtual void IntLoadResidual_F(const unsigned int off, MotionVectorDynamic<>& R, const double c) override;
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

    // Override/implement system functions of MotionShaftsCouple
    // (to assemble/manage data for system solver)

    virtual void InjectConstraints(MotionSystemDescriptor& mdescriptor) override;
    virtual void ConstraintsBiReset() override;
    virtual void ConstraintsBiLoad_C(double factor = 1, double recovery_clamp = 0.1, bool do_clamp = false) override;
    virtual void ConstraintsBiLoad_Ct(double factor = 1) override;
    virtual void ConstraintsFbLoadForces(double factor = 1) override;
    virtual void ConstraintsLoadJacobians() override;
    virtual void ConstraintsFetch_react(double factor = 1) override;

    // 其他 functions

    /// Use this function after gear creation, to initialize it, given
    /// two shafts to join.
    /// Each shaft must belong to the same MotionSystem.
    bool Initialize(std::shared_ptr<MotionShaft> mshaft1,  ///< first  shaft to join
                    std::shared_ptr<MotionShaft> mshaft2   ///< second shaft to join
                    ) override;

    /// Disable this element (disable constraints).
    void SetDisabled(bool val) { active = !val; }

    /// 设置 transmissible torque limit (the maximum torque that
    /// the clutch can transmit between the two shafts).
    /// You can specify two values for backward/forward directions: usually
    /// these are equal (ex. -100,100) in most commercial clutches, but
    /// if you define (0,100), for instance, you can create a so called
    /// freewheel or overrunning clutch that works only in one direction.
    void SetTorqueLimit(double ml, double mu);
    /// 设置 transmissible torque limit (the maximum torque that
    /// the clutch can transmit between the two shafts), for both
    /// forward and backward direction.
    void SetTorqueLimit(double ml) { SetTorqueLimit(-fabs(ml), fabs(ml)); }

    /// 获取 torque limit for forward rotation
    double GetTorqueLimitF() const { return maxT; }
    /// 获取 torque limit for backward rotation
    double GetTorqueLimitB() const { return minT; }
    /// 获取 torque limit (when this is a clutch with symmetric forw/backw limits)
    double GetTorqueLimit() const { return maxT; }

    /// 设置 user modulation of the torque (or brake, if you use it between
    /// a fixed shaft and a free shaft). The modulation must range from
    /// 0 (switched off) to 1 (max torque). Default is 1, when clutch is created.
    /// You can update this during integration loop to simulate the pedal pushing by the driver.
    void SetModulation(double mm) { modulation = MotionMax(MotionMin(mm, 1.0), 0.0); }
    /// 获取 the user modulation.
    double GetModulation() const { return modulation; }

    /// 获取 actual angle slippage of the clutch, in terms of phase of shaft 1 respect to 2.
    double GetSlippage() const { return GetRelativeRotation(); }
    /// 获取 actual slippage speed of the clutch, in terms of speed of shaft 1 respect to 2.
    double GetSlippage_dt() const { return GetRelativeRotation_dt(); }
    /// 获取 actual slippage acceleration of the clutch, in terms of accel. of shaft 1 respect to 2.
    double GetSlippage_dtdt() const { return GetRelativeRotation_dtdt(); }

    /// 获取 reaction torque exchanged between the two shafts,
    /// considered as applied to the 1st axis.
    virtual double GetTorqueReactionOn1() const override { return torque_react; }

    /// 获取 reaction torque exchanged between the two shafts,
    /// considered as applied to the 2nd axis.
    virtual double GetTorqueReactionOn2() const override { return -torque_react; }

    /// Update all auxiliary data of the gear transmission at given time
    virtual void Update(double mytime, bool update_assets = true) override;

    //
    // SERIALIZATION
    //

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  private:
    bool active;

    double maxT;                             ///< clutch max transmissible torque (for forward direction
    double minT;                             ///< clutch min transmissible torque (for backward direction)
    double modulation;                       ///< 0...1  (default 1).
    double torque_react;                     ///< reaction torque
    MotionConstraintTwoGenericBoxed constraint;  ///< used as an interface to the solver
};

MOTION_CLASS_VERSION(MotionShaftsClutch, 0)

}  // end namespace motion

#endif
