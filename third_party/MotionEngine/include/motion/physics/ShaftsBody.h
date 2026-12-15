#ifndef MOTION_SHAFTSBODY_H
#define MOTION_SHAFTSBODY_H

#include "motion/physics/BodyFrame.h"
#include "motion/physics/Shaft.h"
#include "motion/solver/ConstraintTwoGeneric.h"

namespace motion {

// Forward references (for parent hierarchy pointer)
class MotionShaft;
class MotionBodyFrame;

/// 类： creating a constraint between a 3D MotionBody object and a 1D MotionShaft object.
/// A rotation axis must be specified (to tell along which direction the shaft inertia
/// and rotation affects the body).
/// This constraint is useful, for example, when you have modeled a 3D car using MotionBody
/// items and a 1D powertrain (gears, differential, etc.) using MotionShaft objects: you
/// can connect the former (at least, the wheels) to the latter using this constraint.

class MotionApi MotionShaftsBody : public MotionPhysicsItem {

  private:
    double torque_react;                ///< reaction torque
    MotionConstraintTwoGeneric constraint;  ///< used as an interface to the solver
    MotionShaft* shaft;                     ///< connected shaft
    MotionBodyFrame* body;                  ///< connected body
    MotionVector<> shaft_dir;               ///< shaft direction

  public:
    MotionShaftsBody();
    MotionShaftsBody(const MotionShaftsBody& other);
    ~MotionShaftsBody() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionShaftsBody* Clone() const override { return new MotionShaftsBody(*this); }

    /// 获取 number of scalar variables affected by constraints in this link
    virtual int GetNumCoords() const { return 6 + 1; }

    /// Number of scalar constraints
    virtual int GetDOC_c() override { return 1; }

    // Override/implement interfaces for global state vectors, see MotionPhysicsItem for comments.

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

    /// Use this function after object creation, to initialize it, given
    /// the 1D shaft and 3D body to join.
    /// Each item must belong to the same MotionSystem.
    /// Direction is expressed in the local coordinates of the body.
    bool Initialize(std::shared_ptr<MotionShaft> mshaft,  ///< shaft to join
                    std::shared_ptr<MotionBodyFrame>
                        mbody,              ///< body to join
                    const MotionVector<>& mdir  ///< the direction of the shaft on 3D body (applied on COG: pure torque)
                    );

    /// 获取 shaft
    MotionShaft* GetShaft() { return shaft; }
    /// 获取 body
    MotionBodyFrame* GetBody() { return body; }

    /// 设置 direction of the shaft respect to 3D body, as a
    /// normalized vector expressed in the coordinates of the body.
    /// The shaft applies only torque, about this axis.
    void SetShaftDirection(MotionVector<> md) { shaft_dir = Vnorm(md); }

    /// 获取 direction of the shaft respect to 3D body, as a
    /// normalized vector expressed in the coordinates of the body.
    const MotionVector<>& GetShaftDirection() const { return shaft_dir; }

    /// 获取 reaction torque considered as applied to MotionShaft.
    double GetTorqueReactionOnShaft() const { return -(torque_react); }

    /// 获取 reaction torque considered as applied to MotionBody,
    /// expressed in the coordinates of the body.
    MotionVector<> GetTorqueReactionOnBody() const { return (shaft_dir * torque_react); }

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

MOTION_CLASS_VERSION(MotionShaftsBody,0)




/// 类： creating a constraint between a 3D MotionBody object and a 1D MotionShaft object
/// that represents a 1D translational DOF (differently from the MotionShaftsBody constraint 
/// that connects to a rotational DOF)
/// A translation axis must be specified (to tell along which direction the 1D shaft inertia
/// rotation affects the body).

class MotionApi MotionShaftsBodyTranslation : public MotionPhysicsItem {

  private:
    double force_react;                 ///< reaction force
    MotionConstraintTwoGeneric constraint;  ///< used as an interface to the solver
    MotionShaft* shaft;                     ///< connected shaft (translation dof)
    MotionBodyFrame* body;                  ///< connected body
    MotionVector<> shaft_dir;               ///< shaft direction
    MotionVector<> shaft_pos;               ///< shaft anchor to body

  public:
    MotionShaftsBodyTranslation();
    MotionShaftsBodyTranslation(const MotionShaftsBodyTranslation& other);
    ~MotionShaftsBodyTranslation() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionShaftsBodyTranslation* Clone() const override { return new MotionShaftsBodyTranslation(*this); }

    /// 获取 number of scalar variables affected by constraints in this link
    virtual int GetNumCoords() const { return 6 + 1; }

    /// Number of scalar constraints
    virtual int GetDOC_c() override { return 1; }

    // Override/implement interfaces for global state vectors, see MotionPhysicsItem for comments.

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

    /// Use this function after object creation, to initialize it, given
    /// the 1D shaft and 3D body to join.
    /// Each item must belong to the same MotionSystem.
    /// Direction is expressed in the local coordinates of the body.
    bool Initialize(std::shared_ptr<MotionShaft> mshaft,  ///< shaft to join, representing translational dof
                    std::shared_ptr<MotionBodyFrame> mbody, ///< body to join
                    const MotionVector<>& mdir,  ///< the direction of the shaft on 3D body, in body coords
                    const MotionVector<>& mpos  ///< the anchro position of the shaft on 3D body, in body coords
                    );

    /// 获取 shaft
    MotionShaft* GetShaft() { return shaft; }
    /// 获取 body
    MotionBodyFrame* GetBody() { return body; }

    /// 设置 direction of the shaft respect to 3D body, as a
    /// normalized vector expressed in the coordinates of the body.
    void SetShaftDirection(MotionVector<> md) { shaft_dir = Vnorm(md); }

    /// 获取 direction of the shaft respect to 3D body, as a
    /// normalized vector expressed in the coordinates of the body.
    const MotionVector<>& GetShaftDirection() const { return shaft_dir; }

    /// 设置 anchor point of the shaft respect to 3D body, as a
    /// vector expressed in the coordinates of the body.
    void SetShaftPos(MotionVector<> md) { shaft_pos = md; }

    /// 获取 anchor point of the shaft respect to 3D body, as a
    /// vector expressed in the coordinates of the body.
    const MotionVector<>& GetShaftPos() const { return shaft_pos; }


    /// 获取 reaction force considered as applied to MotionShaft.
    double GetForceReactionOnShaft() const { return -(force_react); }

    /// 获取 reaction torque considered as applied to MotionBody,
    /// expressed in the coordinates of the body.
    MotionVector<> GetForceReactionOnBody() const { return (shaft_dir * force_react); }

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

MOTION_CLASS_VERSION(MotionShaftsBodyTranslation,0)





}  // end namespace motion

#endif
