#ifndef MOTION_SHAFTSGEAR_H
#define MOTION_SHAFTSGEAR_H

#include "motion/physics/ShaftsCouple.h"
#include "motion/solver/ConstraintTwoGeneric.h"

namespace motion {

/// 类： defining a 'transmission ratio' (a 1D gear) between two one-degree-of-freedom
/// parts; i.e., shafts that can be used to build 1D models of powertrains. This is more
/// efficient than simulating power trains modeled with full 3D MotionBody objects.
/// Note that this really simple constraint does not provide a way to transmit a reaction
/// force to the truss, if this is needed, just use the MotionShaftsPlanetary with a fixed
/// carrier shaft, or the MotionShaftGearbox.

class MotionApi MotionShaftsGear : public MotionShaftsCouple {

  private:
    double ratio;                       ///< transmission ratio t, as in w2=t*w1, or t=w2/w1
    double violation;                   ///< constraint violation
    double torque_react;                ///< reaction torque
    MotionConstraintTwoGeneric constraint;  ///< used as an interface to the solver
    bool avoid_phase_drift; 
    double phase1;
    double phase2;

  public:
    MotionShaftsGear();
    MotionShaftsGear(const MotionShaftsGear& other);
    ~MotionShaftsGear() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionShaftsGear* Clone() const override { return new MotionShaftsGear(*this); }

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
    bool Initialize(std::shared_ptr<MotionShaft> mshaft1,  ///< first  shaft to join
                    std::shared_ptr<MotionShaft> mshaft2   ///< second shaft to join
                    ) override;

    /// 设置 transmission ratio t, as in w2=t*w1, or t=w2/w1 , or  t*w1 - w2 = 0.
    /// For example, t=1 for a rigid joint; t=-0.5 for representing
    /// a couple of spur gears with teeth z1=20 & z2=40; t=0.1 for
    /// a gear with inner teeth (or epicycloidal reducer), etc.
    void SetTransmissionRatio(double mt) { ratio = mt; }
    /// 获取 transmission ratio t, as in w2=t*w1, or t=w2/w1
    double GetTransmissionRatio() const { return ratio; }


    /// Set if the constraint must avoid phase drift. If true, phasing is always 
    /// tracked and the constraint is satisfied also at the position level.
    /// If false, microslipping can accumulate (as in friction wheels).
    /// Default is enabled.
    void SetAvoidPhaseDrift(bool mb) {this->avoid_phase_drift = mb;}

    /// Set if the constraint is in "avoid phase drift" mode.
    bool GetAvoidPhaseDrift() { return this->avoid_phase_drift;}


    /// 获取 reaction torque exchanged between the two shafts,
    /// considered as applied to the 1st axis.
    double GetTorqueReactionOn1() const override { return ratio * torque_react; }

    /// 获取 reaction torque exchanged between the two shafts,
    /// considered as applied to the 2nd axis.
    double GetTorqueReactionOn2() const override { return -torque_react; }

    /// Return current constraint violation
    double GetConstraintViolation() const { return violation; }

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

MOTION_CLASS_VERSION(MotionShaftsGear,0)


}  // end namespace motion

#endif
