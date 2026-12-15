#ifndef MOTION_SHAFTSFREEWHEEL_H
#define MOTION_SHAFTSFREEWHEEL_H

#include "motion/physics/ShaftsCouple.h"
#include "motion/solver/ConstraintTwoGenericBoxed.h"

namespace motion {

/// 类： defining a 'freewheel' (a 1D model of a ratchet wheel or a sprag-clutch) between two one-degree-of-freedom
/// parts; i.e., shafts that can be used to build 1D models of powertrains. This is more
/// efficient than simulating power trains modeled with full 3D MotionBody objects.

class MotionApi MotionShaftsFreewheel : public MotionShaftsCouple {

  private:
    double step;                        ///< angular step, for ratcheting
    double violation;                   ///< constraint violation
    double alpha_max;                   ///< record max rotation, must be monotone
    double torque_react;                ///< reaction torque
    MotionConstraintTwoGenericBoxed constraint;    ///< used as an interface to the solver
    bool jamming_mode; 
    double phase;
    bool free_forward;  ///<default true: shaft 1 free to rotate forward respect to shaft 2. False: 1 free backward respect to 2.

  public:
      /// By default this is a ratcheting clutch with 24 teeth: use SetRatchetingModeTeeth()
      /// or SetRatchetingModeStep() or SetJammingMode() to change this.
    MotionShaftsFreewheel();
    MotionShaftsFreewheel(const MotionShaftsFreewheel& other);
    ~MotionShaftsFreewheel() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionShaftsFreewheel* Clone() const override { return new MotionShaftsFreewheel(*this); }

    /// Number of scalar constraints
    virtual int GetDOC_c() override { return 1; }

    //
    // STATE FUNCTIONS
    //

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
    virtual void ConstraintsLoadJacobians() override;
    virtual void ConstraintsFetch_react(double factor = 1) override;

    // 其他 functions

    /// Use this function after gear creation, to initialize it, given
    /// two shafts to join.
    /// Each shaft must belong to the same MotionSystem.
    /// By default this is a ratcheting clutch with 24 teeth: use SetRatchetingModeTeeth()
    /// or SetRatchetingModeStep() or SetJammingMode() to change this.
    bool Initialize(std::shared_ptr<MotionShaft> mshaft1,  ///< first  shaft to join
                    std::shared_ptr<MotionShaft> mshaft2   ///< second shaft to join
                    ) override;

    /// Set if you want the clutch to work in "ratcheting mode", here defined via an 
    /// angular step in [rad].
    /// When in ratcheting mode, there is a periodic "backward backlash", like in bicycle 
    /// freewheels.
    void SetRatchetingModeStep(double mt) { this->step = mt; this->jamming_mode = false;}

    /// Set if you want the clutch to work in "ratcheting mode", here defined via a
    /// number of teeth.
    /// When in ratcheting mode, there is a periodic "backward backlash", like in bicycle 
    /// freewheels.
    void SetRatchetingModeTeeth(int n_teeth) { this->step = (MOTION_2PI)/n_teeth; this->jamming_mode = false;}

    /// Set if you want the clutch to work in "jamming mode" like a sprag clutch,
    /// based on friction with pawls and jamming. This is like a ratcheting clutch with infinite teeth, 
    /// hence a perfect unidirectional clutch without backward backlash, but
    /// instead of using SetRatchetingModeStep(0), that can't work well because of bad 
    /// conditioning, just use this.
    void SetJammingMode() { this->jamming_mode = true; this->step = 0; }

    /// 获取 angular step [rad], if a "ratcheting mode" freewheel (it is zero if in "jamming mode").
    double GetRatchetingStep() const { return this->step; }

    /// True if the clutch is working in "jamming mode" like a sprag clutch,
    /// hence a perfect unidirectional clutch without backward backlash.
    bool IsModeJamming() { return this->jamming_mode;}
    /// True if the clutch is working in "ratcheting mode",
    /// hence with some periodic backward backlash.
    bool IsModeRatcheting() { return !this->jamming_mode;}

    /// Shaft 1 free to rotate forward respect to shaft 2. 
    /// Viceversa, backward rotation of 1 respect to 2 is prevented and will generate a torque.
    void SetFreeForward() { this->free_forward = true; constraint.SetBoxedMinMax(0, 1e20);}
    /// Shaft 1 free to rotate backward respect to shaft 2. 
    /// Viceversa, forward rotation of 1 respect to 2 is prevented and will generate a torque.
    void SetFreeBackward() { this->free_forward = false; constraint.SetBoxedMinMax(-1e20, 0);}

    /// If true, shaft 1 is free to rotate forward respect to shaft 2 (default). Viceversa, if false.
    /// Use SetFreeForward() or SetFreeBackward() to change this mode.
    bool IsFreeForward() { return this->free_forward; }

    /// If in "ratcheting mode", this is the phase of the first tooth respect to zero rotation of shaft 1. Default 0.
    void SetPhase(double mp) { this->phase = mp; }
    /// If in "ratcheting mode", this is the phase of the first tooth respect to zero rotation of shaft 1.
    double GetPhase() { return this->phase; }

    /// 获取 reaction torque exchanged between the two shafts,
    /// considered as applied to the 1st axis.
    double GetTorqueReactionOn1() const override { return  torque_react; }

    /// 获取 reaction torque exchanged between the two shafts,
    /// considered as applied to the 2nd axis.
    double GetTorqueReactionOn2() const override { return -torque_react; }

    /// Return current constraint violation
    double GetConstraintViolation() const { return violation; }

    /// Return current max relative rotation
    double GetMaxReachedRelativeRotation() const { return alpha_max; }

    /// 返回 current teeth vane in ratcheting freewheel (returns zero if in jamming mode).
    double GetCurrentTeethVane() const { return this->jamming_mode? 0 : (this->free_forward? floor((alpha_max - this->phase) / this->step) : -floor((-alpha_max + this->phase) / this->step))  ; }

    /// Update all auxiliary data of the gear transmission at given time
    virtual void Update(double mytime, bool update_assets = true) override;

    //
    // SERIALIZATION
    //

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

MOTION_CLASS_VERSION(MotionShaftsFreewheel,0)


}  // end namespace motion

#endif
