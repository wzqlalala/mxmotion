#ifndef MOTION_CONVEYOR_H
#define MOTION_CONVEYOR_H

#include <cmath>

#include "motion/physics/Body.h"
#include "motion/physics/LinkLock.h"

namespace motion {

/// 类： conveyor belt.
/// A conveyor belt is approximated by a box collision shape, where the upper surface
/// has continuous motion in X direction. No cylindrical rounding is used at the ends.

class MotionApi MotionConveyor : public MotionPhysicsItem {
  private:
    double conveyor_speed;                            ///< speed of conveyor, along the X direction of the box.
    MotionLinkLockLock* internal_link;                    ///< link between this body and conveyor plate
    MotionBody* conveyor_truss;                           ///< used for the conveyor truss
    MotionBody* conveyor_plate;                           ///< used for the conveyor plate
    std::shared_ptr<MotionMaterialSurface> conveyor_mat;  ///< surface contact material for the conveyor plate

  public:
    /// Build a conveyor belt, with motion along x axis
    MotionConveyor(double xlength = 1, double ythick = 0.1, double zwidth = 0.5);
    MotionConveyor(const MotionConveyor& other);
    ~MotionConveyor();

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionConveyor* Clone() const override { return new MotionConveyor(*this); }

    /// 设置 pointer to the parent MotionSystem() and
    /// also add to new collision system / remove from old coll.system
    virtual void SetSystem(MotionSystem* m_system) override;

    /// 设置 speed of the conveyor belt (upper part, X direction)
    void SetConveyorSpeed(double mspeed) { conveyor_speed = mspeed; }
    /// 获取 speed of the conveyor belt (upper part, X direction)
    double GetConveyorSpeed() { return conveyor_speed; }

    /// Access the internal body used as the truss of the moving belt
    MotionBody* GetTruss() { return conveyor_truss; }

    /// Access the internal body used as the moving belt (a plate with const.vel.)
    MotionBody* GetPlate() { return conveyor_plate; }

    // Shortcuts for MotionBody-like transformations etc.
    // These, and others, can also be done as my_conveyor->GetTruss()->Ch***(...).
    void SetBodyFixed(bool mev) { GetTruss()->SetBodyFixed(mev); }
    bool GetBodyFixed() { return GetTruss()->GetBodyFixed(); }

    MotionCoordsys<>& GetCoord() { return GetTruss()->GetCoord(); }
    MotionVector<>& GetPos() { return GetTruss()->GetPos(); }
    MotionQuaternion<>& GetRot() { return GetTruss()->GetRot(); }
    void SetCoord(const MotionCoordsys<>& mcoord) { return GetTruss()->SetCoord(mcoord); }
    void SetCoord(const MotionVector<>& mv, const MotionQuaternion<>& mq) { GetTruss()->SetCoord(mv, mq); }
    void SetRot(const MotionQuaternion<>& mrot) { GetTruss()->SetRot(mrot); }
    void SetPos(const MotionVector<>& mpos) { GetTruss()->SetPos(mpos); }

    /// 设置 material surface properties by passing a MotionMaterialSurfaceNSC or MotionMaterialSurfaceSMC object.
    void SetMaterialSurface(std::shared_ptr<MotionMaterialSurface> mat) { conveyor_mat = mat; }

    /// Access the material surface properties of the conveyor belt (shortcut)
    std::shared_ptr<MotionMaterialSurface> GetMaterialSurface() const { return conveyor_mat; }

    //
    // STATE FUNCTIONS
    //

    /// Number of coordinates: this contains an auxiliary body, so it is 14 (with quaternions for rotations)
    virtual int GetDOF() override { return 7 + 7; }
    /// Number of coordinates of the particle cluster (for two bodies).
    virtual int GetDOF_w() override { return 6 + 6; }
    /// 获取 number of scalar constraints. In this case, a lock constraint is embedded.
    virtual int GetDOC_c() override { return 6; }

    // Override/implement interfaces for global state vectors (see MotionPhysicsItem for details)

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
    virtual void IntStateGatherReactions(const unsigned int off_L, MotionVectorDynamic<>& L) override;
    virtual void IntStateScatterReactions(const unsigned int off_L, const MotionVectorDynamic<>& L) override;
    virtual void IntStateIncrement(const unsigned int off_x,
                                   MotionState& x_new,
                                   const MotionState& x,
                                   const unsigned int off_v,
                                   const MotionStateDelta& Dv) override;
    virtual void IntStateGetIncrement(const unsigned int off_x,
                                   const MotionState& x_new,
                                   const MotionState& x,
                                   const unsigned int off_v,
                                   MotionStateDelta& Dv) override;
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

    // Override/implement system functions of MotionPhysicsItem
    // (to assemble/manage data for system solver)

    virtual void InjectVariables(MotionSystemDescriptor& mdescriptor) override;
    virtual void VariablesFbReset() override;
    virtual void VariablesFbLoadForces(double factor = 1) override;
    virtual void VariablesQbLoadSpeed() override;
    virtual void VariablesFbIncrementMq() override;
    virtual void VariablesQbSetSpeed(double step = 0) override;
    virtual void VariablesQbIncrementPosition(double step) override;

    virtual void InjectConstraints(MotionSystemDescriptor& mdescriptor) override;
    virtual void ConstraintsBiReset() override;
    virtual void ConstraintsBiLoad_C(double factor = 1, double recovery_clamp = 0.1, bool do_clamp = false) override;
    virtual void ConstraintsBiLoad_Ct(double factor = 1) override;
    virtual void ConstraintsBiLoad_Qc(double factor = 1) override;
    virtual void ConstraintsLoadJacobians() override;
    virtual void ConstraintsFetch_react(double factor = 1) override;

    // 其他 functions

    virtual bool GetCollide() const override { return true; }
    virtual void SyncCollisionModels() override;
    virtual void AddCollisionModelsToSystem() override;
    virtual void RemoveCollisionModelsFromSystem() override;

    //
    // UPDATE FUNCTIONS
    //

    /// Update all auxiliary data of the conveyor at given time
    virtual void Update(double mytime, bool update_assets = true) override;

    //
    // SERIALIZATION
    //

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

MOTION_CLASS_VERSION(MotionConveyor,0)


}  // end namespace motion

#endif
