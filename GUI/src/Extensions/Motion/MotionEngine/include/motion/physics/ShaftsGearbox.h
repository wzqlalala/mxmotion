#ifndef MOTION_SHAFTSGEARBOX_H
#define MOTION_SHAFTSGEARBOX_H

#include "motion/physics/BodyFrame.h"
#include "motion/physics/PhysicsItem.h"
#include "motion/physics/Shaft.h"
#include "motion/solver/ConstraintThreeGeneric.h"

namespace motion {

// Forward references (for parent hierarchy pointer)
class MotionShaft;
class MotionBodyFrame;

/// 类： defining a gearbox. It defines a transmission ratio between two 1D
/// entities of MotionShaft type, and transmits the reaction of the gearbox to a 3D
/// body that acts as the support truss.
/// Note that the more basic MotionShaftsGear can do the same, except that it does not
/// provide a way to transmit reaction to a truss body.
/// Also note that this can also be seen as a MotionShaftPlanetary where one has joined
/// the carrier shaft to a fixed body via a MotionShaftsBody constraint.

class MotionApi MotionShaftsGearbox : public MotionPhysicsItem {

  private:
    double r1;  ///< transmission ratios  as in   r1*w1 + r2*w2 + r3*w3 = 0
    double r2;
    double r3;

    double torque_react;  ///< reaction torque

    MotionConstraintThreeGeneric constraint;  ///< used as an interface to the solver

    MotionShaft* shaft1;    ///< first shaft
    MotionShaft* shaft2;    ///< second shaft
    MotionBodyFrame* body;  ///< support truss

    MotionVector<> shaft_dir;  ///< shaft direction

  public:
    MotionShaftsGearbox();
    MotionShaftsGearbox(const MotionShaftsGearbox& other);
    ~MotionShaftsGearbox() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionShaftsGearbox* Clone() const override { return new MotionShaftsGearbox(*this); }

    /// 获取 number of scalar variables affected by constraints in this link
    virtual int GetNumCoords() const { return 6 + 1 + 1; }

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
    virtual void ConstraintsLoadJacobians() override;
    virtual void ConstraintsFetch_react(double factor = 1) override;

    // 其他 functions

    /// Use this function after gear creation, to initialize it, given
    /// two shafts to join, and the 3D body that acts as a truss and
    /// receives the reaction torque of the gearbox.
    /// Each shaft and body must belong to the same MotionSystem.
    /// Direction is expressed in the local coordinates of the body.
    bool Initialize(std::shared_ptr<MotionShaft> mshaft1,  ///< first (input) shaft to join
                    std::shared_ptr<MotionShaft> mshaft2,  ///< second  (output) shaft to join
                    std::shared_ptr<MotionBodyFrame> mbody,  ///< 3D body to use as truss (also carrier, if rotates as in planetary gearboxes)
                    MotionVector<>& mdir  ///< the direction of the shaft on 3D body (applied on COG: pure torque)
                    );

    /// 获取 first shaft (carrier wheel)
    MotionShaft* GetShaft1() { return shaft1; }
    /// 获取 second shaft
    MotionShaft* GetShaft2() { return shaft2; }
    /// 获取 third shaft
    MotionBodyFrame* GetBodyTruss() { return body; }

    /// 设置 transmission ratio t, as in w2=t*w1, or t=w2/w1 , or  t*w1 - w2 = 0.
    /// For example, t=1 for a rigid joint; t=-0.5 for representing
    /// a couple of spur gears with teeth z1=20 & z2=40; t=0.1 for
    /// a gear with inner teeth (or epicycloidal reducer), etc.
    /// Also the t0 ordinary equivalent ratio of the inverted planetary,
    /// if the 3D body is rotating as in planetary gears.
    void SetTransmissionRatio(double t0) {
        r3 = (1. - t0);
        r1 = t0;
        r2 = -1.0;
    }

    /// 获取 transmission ratio t, as in w2=t*w1, or t=w2/w1.
    /// Also the t0 ordinary equivalent ratio of the inverted planetary,
    /// if the 3D body is rotating as in planetary gears.
    double GetTransmissionRatio() { return -r1 / r2; }

    /// 设置 direction of the shaft respect to 3D body, as a
    /// normalized vector expressed in the coordinates of the body.
    /// The shaft applies only torque, about this axis.
    void SetShaftDirection(MotionVector<> md) { shaft_dir = Vnorm(md); }

    /// 获取 direction of the shaft respect to 3D body, as a
    /// normalized vector expressed in the coordinates of the body.
    const MotionVector<>& GetShaftDirection() const { return shaft_dir; }

    /// 获取 reaction torque considered as applied to the 1st axis.
    double GetTorqueReactionOn1() const { return (r1 * torque_react); }

    /// 获取 reaction torque considered as applied to the 2nd axis.
    double GetTorqueReactionOn2() const { return (r2 * torque_react); }

    /// 获取 reaction torque considered as applied to the body
    /// (the truss of the gearbox), expressed in the coordinates of the body.
    MotionVector<> GetTorqueReactionOnBody() { return (shaft_dir * (r3 * torque_react)); }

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

MOTION_CLASS_VERSION(MotionShaftsGearbox,0)

}  // end namespace motion

#endif
