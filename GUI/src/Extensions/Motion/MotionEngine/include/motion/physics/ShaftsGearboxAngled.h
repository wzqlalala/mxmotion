#ifndef MOTION_SHAFTSGEARBOXANGLED_H
#define MOTION_SHAFTSGEARBOXANGLED_H

#include "motion/physics/BodyFrame.h"
#include "motion/physics/PhysicsItem.h"
#include "motion/physics/Shaft.h"
#include "motion/solver/ConstraintThreeGeneric.h"

namespace motion {

// Forward references (for parent hierarchy pointer)

class MotionShaft;
class MotionBodyFrame;

///  类： defining a gearbox with 1D input and 1D output, but with
///  different directions in 3D space. Basically it defines a
///  transmission ratio between two 1D entities of MotionShaft type, and
///  transmits the reaction of the gearbox to a 3D body that acts as the
///  support truss.
///  A typical example is the case of a gearbox with bevel gears,
///  where input shaft and output shaft are at 90?
///  Note that the more basic MotionShaftsGear can do the same, except
///  that it does not provide a way to transmit reaction
///  to a truss body.

class MotionApi MotionShaftsGearboxAngled : public MotionPhysicsItem {

  private:
    double t0;

    double torque_react;  ///< reaction torque

    MotionConstraintThreeGeneric constraint;  ///< used as an interface to the solver

    MotionShaft* shaft1;    ///< first connected shaft
    MotionShaft* shaft2;    ///< second connected shaft
    MotionBodyFrame* body;  ///< connected body

    MotionVector<> shaft_dir1;  ///< direction of first shaft
    MotionVector<> shaft_dir2;  ///< direction of second shaft

  public:
    MotionShaftsGearboxAngled();
    MotionShaftsGearboxAngled(const MotionShaftsGearboxAngled& other);
    ~MotionShaftsGearboxAngled() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionShaftsGearboxAngled* Clone() const override { return new MotionShaftsGearboxAngled(*this); }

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
    virtual void ConstraintsBiLoad_Ct(double factor = 1) override;
    virtual void ConstraintsLoadJacobians() override;
    virtual void ConstraintsFetch_react(double factor = 1) override;

    // 其他 functions

    /// Use this function after gear creation, to initialize it, given
    /// two shafts to join, and the 3D body that acts as a truss and
    /// receives the reaction torque of the gearbox.
    /// Each shaft and body must belong to the same MotionSystem.
    /// Shafts directions are considered in local body coordinates.
    virtual bool
    Initialize(std::shared_ptr<MotionShaft> mshaft1,    ///< first (input) shaft to join
               std::shared_ptr<MotionShaft> mshaft2,    ///< second  (output) shaft to join
               std::shared_ptr<MotionBodyFrame> mbody,  ///< 3D body to use as truss (also carrier, if rotates as in planetary gearboxes)
               MotionVector<>& mdir1,  ///< the direction of the first shaft on 3D body defining the gearbox truss
               MotionVector<>& mdir2   ///< the direction of the first shaft on 3D body defining the gearbox truss
               );

    /// 获取 first shaft (carrier wheel)
    MotionShaft* GetShaft1() { return shaft1; }
    /// 获取 second shaft
    MotionShaft* GetShaft2() { return shaft2; }
    /// 获取 third shaft
    MotionBodyFrame* GetBodyTruss() { return body; }

    /// 设置 transmission ratio t, as in w2=t*w1, or t=w2/w1 , or  t*w1 - w2 = 0.
    /// For example, t=1 for equal bevel gears, etc.
    void SetTransmissionRatio(double mt0) { t0 = mt0; }

    /// 获取 transmission ratio t, as in w2=t*w1, or t=w2/w1.
    double GetTransmissionRatio() const { return t0; }

    /// 设置 direction of shaft 1 (input) respect to 3D body, as a
    /// normalized vector expressed in the coordinates of the body.
    /// The shaft applies only torque, about this axis.
    void SetShaftDirection1(MotionVector<> md) { shaft_dir1 = Vnorm(md); }

    /// 设置 direction of shaft 2 (output) respect to 3D body, as a
    /// normalized vector expressed in the coordinates of the body.
    /// The shaft applies only torque, about this axis.
    void SetShaftDirection2(MotionVector<> md) { shaft_dir2 = Vnorm(md); }

    /// 获取 direction of the shaft 1 (input) respect to 3D body, as a
    /// normalized vector expressed in the coordinates of the body.
    const MotionVector<>& GetShaftDirection1() const { return shaft_dir1; }

    /// 获取 direction of the shaft 2 (input) respect to 3D body, as a
    /// normalized vector expressed in the coordinates of the body.
    const MotionVector<>& GetShaftDirection2() const { return shaft_dir2; }

    /// 获取 reaction torque considered as applied to the 1st axis.
    double GetTorqueReactionOn1() const { return t0 * torque_react; }

    /// 获取 reaction torque considered as applied to the 2nd axis.
    double GetTorqueReactionOn2() const { return (-1.0 * torque_react); }

    /// 获取 reaction torque considered as applied to the body
    /// (the truss of the gearbox), expressed in local body coordinates.
    MotionVector<> GetTorqueReactionOnBody() const {
        return (shaft_dir1 * t0 - shaft_dir2) * torque_react;
    }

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

MOTION_CLASS_VERSION(MotionShaftsGearboxAngled,0)

}  // end namespace motion

#endif
