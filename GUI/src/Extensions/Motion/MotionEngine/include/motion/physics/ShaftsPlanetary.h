#ifndef MOTION_SHAFTSPLANETARY_H
#define MOTION_SHAFTSPLANETARY_H

#include "motion/physics/PhysicsItem.h"
#include "motion/physics/Shaft.h"
#include "motion/solver/ConstraintThreeGeneric.h"

namespace motion {

// Forward references (for parent hierarchy pointer)
class MotionShaft;

/// 类： defining a planetary gear between three one-degree-of-freedom parts;
/// i.e., shafts that can be used to build 1D models of powertrains; this is more
/// efficient than simulating power trains modeled full 3D MotionBody objects).
/// Planetary gears can be used to make, for instance, the differentials of cars.
/// While traditional gear reducers have one input and one output, the planetary
/// gear have two inputs and one output (or, if you prefer, one input and two outputs).
/// Note that you can use this class also to make a gearbox if you are interested
/// in knowing the reaction torque transmitted to the truss (whereas the basic
/// MotionLinkGear cannot do this because it has only in and out); in this case you
/// just use the shaft n.1 as truss and fix it.
class MotionApi MotionShaftsPlanetary : public MotionPhysicsItem {
  public:
    MotionShaftsPlanetary();
    MotionShaftsPlanetary(const MotionShaftsPlanetary& other);
    ~MotionShaftsPlanetary() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionShaftsPlanetary* Clone() const override { return new MotionShaftsPlanetary(*this); }

    /// 获取 number of scalar variables affected by constraints in this link
    virtual int GetNumCoords() const { return 3; }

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

    // Override/implement system functions of MotionPhysicsItem
    // (to assemble/manage data for system solver)

    virtual void InjectConstraints(MotionSystemDescriptor& mdescriptor) override;
    virtual void ConstraintsBiReset() override;
    virtual void ConstraintsBiLoad_C(double factor = 1, double recovery_clamp = 0.1, bool do_clamp = false) override;
    virtual void ConstraintsBiLoad_Ct(double factor = 1) override;
    virtual void ConstraintsLoadJacobians() override;
    virtual void ConstraintsFetch_react(double factor = 1) override;

    // 其他 functions

    /// Use this function after planetary gear creation, to initialize it, given
    /// three shafts to join.
    /// Although there's no special requirement, you may think of the three
    /// typical moving parts of an epicycloidal reducer: the carrier, the
    /// input gear, and the gear with inner teeth that usually is kept fixed (but the
    /// MotionShaftsPlanetary does not require that one shaft is fixed - it's up to you)
    /// Each shaft must belong to the same MotionSystem.
    bool Initialize(std::shared_ptr<MotionShaft> mshaft1,  ///< first  shaft to join (carrier wheel)
                    std::shared_ptr<MotionShaft> mshaft2,  ///< second shaft to join (wheel)
                    std::shared_ptr<MotionShaft> mshaft3   ///< third  shaft to join (wheel)
    );

    /// Disable this element (disable constraints).
    void SetDisabled(bool val) { active = !val; }

    /// 获取 first shaft (carrier wheel)
    MotionShaft* GetShaft1() { return shaft1; }
    /// 获取 second shaft
    MotionShaft* GetShaft2() { return shaft2; }
    /// 获取 third shaft
    MotionShaft* GetShaft3() { return shaft3; }

    /// 返回 speed of the first shaft (carrier wheel).
    double GetSpeedShaft1() const { return shaft1->GetPos_dt(); }
    /// 返回 speed of the second shaft.
    double GetSpeedShaft2() const { return shaft2->GetPos_dt(); }
    /// 返回 speed of the third shaft.
    double GetSpeedShaft3() const { return shaft3->GetPos_dt(); }

    /// 设置 transmission ratios r1 r2 r3 as in
    ///     r1*w1 + r2*w2 + r3*w3 = 0
    /// For example, for the car differential, if you assume that shaft 1 is
    /// the carrier and shafts 2 and 3 go to the wheel hubs, you must use
    /// r1=-2, r2=1, r3=1 to satisfy the kinematics -2*w1+w2+w3=0 of the differential;
    /// equivalently, you may use r1=1, r2=-0.5, r3=-0.5 (the equation would hold the same).
    void SetTransmissionRatios(double mr1, double mr2, double mr3) {
        r1 = mr1;
        r2 = mr2;
        r3 = mr3;
    }

    /// Setting the transmission ratios r1 r2 r3 for  r1*w1 + r2*w2 + r3*w3 = 0
    /// may be cumbersome, but when you deal with typical planetary devices, this
    /// function provides a shortcut to setting them for you, given a single
    /// parameter t0, that is the speed ratio t'=w3'/w2' of the inverted planetary.
    /// That ratio is simple to get: to invert the planetary, imagine to hold fixed
    /// the carrier of shaft 1 (that is w1' =0), move the shaft 2 and see which is
    /// the speed of shaft 3, to get the ratio t0=w3'/w2'. Generally, shaft 1 is
    /// called the 'carrier'. For example, in normal operation of an epicycloidal
    /// reducer, the carrier (shaft 1) is used as output, shaft 2 is the input, and
    /// shaft 3 is hold fixed to get one degree of freedom only; but in 'inverted' operation
    /// imagine the carrier is fixed, so t0 can be easily got as t0=-z2/z3, with z=n.of teeth.
    /// In a car differential, again with shaft 1 as carrier, one can see that t0=w3'/w2'
    /// so t0=-1.     See the Willis theory for more details on these formulas.
    /// Note that t0 should be different from 1 (singularity).
    /// Once you get t0, simply use this function and it will set r1 r2 r3 automatically.
    void SetTransmissionRatioOrdinary(double t0) {
        r1 = (1. - t0);
        r2 = t0;
        r3 = -1.0;
    }

    /// 获取 t0 transmission ratio of the equivalent ordinary
    /// gearbox, ie. the inverted planetary, that is the ratio  t0=w3'/w2' assuming
    /// that the carrier (shaft 1) is hold fixed.
    double GetTransmissionRatioOrdinary() const { return -r2 / r3; }

    /// 获取 transmission ratio r1, as in  r1*w1+r2*w2+r3*w3 = 0
    double GetTransmissionR1() const { return r1; }
    /// 获取 transmission ratio r1, as in  r1*w1+r2*w2+r3*w3 = 0
    double GetTransmissionR2() const { return r2; }
    /// 获取 transmission ratio r1, as in  r1*w1+r2*w2+r3*w3 = 0
    double GetTransmissionR3() const { return r3; }

    /// Set if the constraint must avoid phase drift. If true, phasing is always
    /// tracked and the constraint is satisfied also at the position level.
    /// If false, microslipping can accumulate (as in friction wheels).
    /// Default is enabled.
    void SetAvoidPhaseDrift(bool mb) { this->avoid_phase_drift = mb; }

    /// Set if the constraint is in "avoid phase drift" mode.
    bool GetAvoidPhaseDrift() { return this->avoid_phase_drift; }

    /// 获取 reaction torque considered as applied to the 1st axis.
    double GetTorqueReactionOn1() const { return (r1 * torque_react); }

    /// 获取 reaction torque considered as applied to the 2nd axis.
    double GetTorqueReactionOn2() const { return (r2 * torque_react); }

    /// 获取 reaction torque considered as applied to the 3rd axis.
    double GetTorqueReactionOn3() const { return (r3 * torque_react); }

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

    double r1;  ///< transmission ratios  as in   r1*w1 + r2*w2 + r3*w3 = 0
    double r2;
    double r3;

    double torque_react;  ///< shaft reaction torque

    bool avoid_phase_drift;
    double phase1;
    double phase2;
    double phase3;

    MotionConstraintThreeGeneric constraint;  ///< used as an interface to the solver

    MotionShaft* shaft1;  ///< first connected shaft
    MotionShaft* shaft2;  ///< second connected shaft
    MotionShaft* shaft3;  ///< third connected shaft
};

MOTION_CLASS_VERSION(MotionShaftsPlanetary, 0)

}  // end namespace motion

#endif
