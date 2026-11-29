#ifndef MOTION_PARTICLE_CLOUD_H
#define MOTION_PARTICLE_CLOUD_H

#include <cmath>

#include "motion/collision/CollisionModel.h"
#include "motion/physics/Contactable.h"
#include "motion/physics/IndexedParticles.h"
#include "motion/solver/VariablesBodySharedMass.h"

namespace motion {

// Forward references (for parent hierarchy pointer)
class MotionSystem;
class MotionParticleCloud;

/// 类： a single particle clone in the MotionParticleCloud cluster.
/// It does not define mass, inertia and shape because those are _shared_ among them.
class MotionApi MotionAparticle : public MotionParticleBase, public MotionContactable_1vars<6> {
  public:
    MotionAparticle();
    MotionAparticle(const MotionAparticle& other);
    ~MotionAparticle();

    MotionAparticle& operator=(const MotionAparticle& other);

    // Access the variables of the node
    virtual MotionVariables& Variables() override { return variables; }

    // 获取 container
    MotionParticleCloud* GetContainer() const { return container; }
    // 设置 container
    void SetContainer(MotionParticleCloud* mc) { container = mc; }

    // INTERFACE TO MotionContactable

	virtual MotionContactable::eMotionContactableType GetContactableType() const override { return CONTACTABLE_6; }

    /// Access variables.
    virtual MotionVariables* GetVariables1() override { return &Variables(); }

    /// Tell if the object must be considered in 碰撞检测.
    virtual bool IsContactActive() override { return true; }

    /// 获取 number of DOFs affected by this object (position part).
    virtual int ContactableGet_ndof_x() override { return 7; }

    /// 获取 number of DOFs affected by this object (speed part).
    virtual int ContactableGet_ndof_w() override { return 6; }

    /// 获取一个ll the DOFs packed in a single vector (position part)
    virtual void ContactableGetStateBlock_x(MotionState& x) override {
        x.segment(0, 3) = GetCoord().pos.eigen();
        x.segment(3, 4) = GetCoord().rot.eigen();
    }

    /// 获取一个ll the DOFs packed in a single vector (speed part)
    virtual void ContactableGetStateBlock_w(MotionStateDelta& w) override;

    /// Increment the provided state of this object by the given state-delta increment.
    /// Compute: x_new = x + dw.
    virtual void ContactableIncrementState(const MotionState& x, const MotionStateDelta& dw, MotionState& x_new) override;

    /// Express the local point in absolute frame, for the given state position.
    virtual MotionVector<> GetContactPoint(const MotionVector<>& loc_point, const MotionState& state_x) override;

    /// 获取 absolute speed of a local point attached to the contactable.
    /// The given point is assumed to be expressed in the local frame of this object.
    /// This function must use the provided states.
    virtual MotionVector<> GetContactPointSpeed(const MotionVector<>& loc_point,
                                            const MotionState& state_x,
                                            const MotionStateDelta& state_w) override;

    /// 获取 absolute speed of point abs_point if attached to the surface.
    /// Easy in this case because there are no rotations..
    virtual MotionVector<> GetContactPointSpeed(const MotionVector<>& abs_point) override;

    /// 返回 coordinate system for the associated 碰撞模型.
    /// MotionCollisionModel might call this to get the position of the
    /// contact model (when rigid) and sync it.
    virtual MotionCoordsys<> GetCsysForCollisionModel() override { return this->coord; }

    /// Apply the force, expressed in absolute reference, applied in pos, to the
    /// coordinates of the variables. Force for example could come from a penalty model.
    virtual void ContactForceLoadResidual_F(const MotionVector<>& F,
                                            const MotionVector<>& abs_point,
                                            MotionVectorDynamic<>& R) override;

    /// Apply the given force at the given point and load the generalized force array.
    /// The force and its application point are specified in the global frame.
    /// Each object must set the entries in Q corresponding to its variables, starting at the specified offset.
    /// If needed, the object states must be extracted from the provided state position.
    virtual void ContactForceLoadQ(const MotionVector<>& F,
                                   const MotionVector<>& point,
                                   const MotionState& state_x,
                                   MotionVectorDynamic<>& Q,
                                   int offset) override;

    /// Compute the jacobian(s) part(s) for this contactable item. For example,
    /// if the contactable is a MotionBody, this should update the corresponding 1x6 jacobian.
    virtual void ComputeJacobianForContactPart(const MotionVector<>& abs_point,
                                               MotionMatrix33<>& contact_plane,
                                               MotionVariableTupleCarrier_1vars<6>::type_constraint_tuple& jacobian_tuple_N,
                                               MotionVariableTupleCarrier_1vars<6>::type_constraint_tuple& jacobian_tuple_U,
                                               MotionVariableTupleCarrier_1vars<6>::type_constraint_tuple& jacobian_tuple_V,
                                               bool second) override;

    /// Compute the jacobian(s) part(s) for this contactable item, for rolling about N,u,v
    /// (used only for rolling friction NSC contacts)
    virtual void ComputeJacobianForRollingContactPart(
        const MotionVector<>& abs_point,
        MotionMatrix33<>& contact_plane,
        MotionVariableTupleCarrier_1vars<6>::type_constraint_tuple& jacobian_tuple_N,
        MotionVariableTupleCarrier_1vars<6>::type_constraint_tuple& jacobian_tuple_U,
        MotionVariableTupleCarrier_1vars<6>::type_constraint_tuple& jacobian_tuple_V,
        bool second) override;

    /// used by some SMC code
    virtual double GetContactableMass() override { return variables.GetBodyMass(); }

    /// This is only for backward compatibility
    virtual MotionPhysicsItem* GetPhysicsItem() override;

    // SERIALIZATION
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

    // DATA
    MotionParticleCloud* container;
    MotionVariablesBodySharedMass variables;
    collision::MotionCollisionModel* collision_model;
    MotionVector<> UserForce;
    MotionVector<> UserTorque;
};

/// 类： clusters of 'clone' particles, that is many rigid objects with the same shape and mass.
/// This can be used to make granular flows, where you have thousands of objects with the same shape. In fact, a single
/// MotionParticleCloud object can be more memory-efficient than many MotionBody objects, because they share many features,
/// such as mass and collision shape. If you have N different families of shapes in your granular simulations (ex. 50%
/// of particles are large spheres, 25% are small spheres and 25% are polyhedrons) you can simply add three
/// MotionParticleCloud objects to the MotionSystem. This would be more efficient anyway than creating all shapes as MotionBody.
class MotionApi MotionParticleCloud : public MotionIndexedParticles {
  public:
    MotionParticleCloud();
    MotionParticleCloud(const MotionParticleCloud& other);
    ~MotionParticleCloud();

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionParticleCloud* Clone() const override { return new MotionParticleCloud(*this); }

    /// Enable/disable the collision for this cluster of particles.
    /// before anim starts (it is not automatically
    /// recomputed here because of performance issues.)
    void SetCollide(bool mcoll);
    virtual bool GetCollide() const override { return do_collide; }

    /// 设置 state of all particles in the cluster to 'fixed' (default: false).
    /// If true, the particles do not move.
    void SetFixed(bool state) { fixed = state; }

    /// Return true if the particle cluster is currently active and thereofre included into the system solver.
    /// A cluster is inactive if it is fixed to ground.
    virtual bool IsActive() const override { return !fixed; }

    /// 设置 maximum linear speed (beyond this limit it will be clamped).
    /// This is useful in virtual reality and real-time simulations, because it reduces the risk of bad collision
    /// detection. The realism is limited, but the simulation is more stable.
    void SetLimitSpeed(bool mlimit) { do_limit_speed = mlimit; };
    bool GetLimitSpeed() const { return do_limit_speed; };

    /// 获取 number of particles.
    size_t GetNparticles() const override { return particles.size(); }

    /// 获取一个ll particles in the cluster.
    std::vector<MotionAparticle*> GetParticles() const { return particles; }

    /// Access the N-th particle.
    MotionParticleBase& GetParticle(unsigned int n) override {
        assert(n < particles.size());
        return *particles[n];
    }

    /// Resize the particle cluster. Also clear the state of
    /// previously created particles, if any.
    /// NOTE! Define the sample collision shape using GetCollisionModel()->...
    /// before adding particles!
    void ResizeNparticles(int newsize) override;

    /// 添加 new particle to the particle cluster, passing a
    /// coordinate system as initial state.
    /// NOTE! Define the sample collision shape using GetCollisionModel()->...
    /// before adding particles!
    void AddParticle(MotionCoordsys<double> initial_state = CSYSNORM) override;

    /// 设置 material surface for contacts
    void SetMaterialSurface(const std::shared_ptr<MotionMaterialSurface>& mnewsurf) { matsurface = mnewsurf; }

    /// 设置 material surface for contacts
    std::shared_ptr<MotionMaterialSurface>& GetMaterialSurface() { return matsurface; }

    // STATE FUNCTIONS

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
    virtual void IntStateGatherAcceleration(const unsigned int off_a, MotionStateDelta& a) override;
    virtual void IntStateScatterAcceleration(const unsigned int off_a, const MotionStateDelta& a) override;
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

    // SOLVER FUNCTIONS

    // Override/implement system functions of MotionPhysicsItem
    // (to assemble/manage data for system solver)

    virtual void VariablesFbReset() override;
    virtual void VariablesFbLoadForces(double factor = 1) override;
    virtual void VariablesQbLoadSpeed() override;
    virtual void VariablesFbIncrementMq() override;
    virtual void VariablesQbSetSpeed(double step = 0) override;
    virtual void VariablesQbIncrementPosition(double step) override;
    virtual void InjectVariables(MotionSystemDescriptor& mdescriptor) override;

    // 其他 functions

    /// Set no speed and no accelerations (but does not change the position)
    void SetNoSpeedNoAcceleration() override;

    /// Access the 碰撞模型 for the collision engine: this is the 'sample'
    /// 碰撞模型 that is used by all particles.
    /// To get a non-null pointer, remember to SetCollide(true), before.
    collision::MotionCollisionModel* GetCollisionModel() { return particle_collision_model; }

    /// Synchronize coll.models coordinates and bounding boxes to the positions of the particles.
    virtual void SyncCollisionModels() override;
    virtual void AddCollisionModelsToSystem() override;
    virtual void RemoveCollisionModelsFromSystem() override;

    /// After you added collision shapes to the sample coll.model (the one
    /// that you access with GetCollisionModel() ) you need to call this
    /// function so that all 碰撞模型s of particles will reference the sample coll.model.
    void UpdateParticleCollisionModels();

    /// Mass of each particle. Must be positive.
    void SetMass(double newmass) {
        if (newmass > 0)
            particle_mass.SetBodyMass(newmass);
    }
    double GetMass() const { return particle_mass.GetBodyMass(); }

    /// 设置 inertia tensor of each particle
    void SetInertia(const MotionMatrix33<>& newXInertia);
    /// 设置 diagonal part of the inertia tensor of each particle
    void SetInertiaXX(const MotionVector<>& iner);
    /// 获取 diagonal part of the inertia tensor of each particle
    MotionVector<> GetInertiaXX() const;
    /// 设置 extra-diagonal part of the inertia tensor of each particle
    /// (xy, yz, zx values, the rest is symmetric)
    void SetInertiaXY(const MotionVector<>& iner);
    /// 获取 extra-diagonal part of the inertia tensor of each particle
    /// (xy, yz, zx values, the rest is symmetric)
    MotionVector<> GetInertiaXY() const;

    /// Trick. 设置 maximum linear speed (beyond this limit it will
    /// be clamped). This is useful in virtual reality and real-time
    /// simulations, because it reduces the risk of bad 碰撞检测.
    /// This speed limit is active only if you set  SetLimitSpeed(true);
    void SetMaxSpeed(float m_max_speed) { max_speed = m_max_speed; }
    float GetMaxSpeed() const { return max_speed; }

    /// Trick. 设置 maximum angular speed (beyond this limit it will
    /// be clamped). This is useful in virtual reality and real-time
    /// simulations, because it reduces the risk of bad 碰撞检测.
    /// This speed limit is active only if you set  SetLimitSpeed(true);
    void SetMaxWvel(float m_max_wvel) { max_wvel = m_max_wvel; }
    float GetMaxWvel() const { return max_wvel; }

    /// When this function is called, the speed of particles is clamped
    /// into limits posed by max_speed and max_wvel  - but remember to
    /// put the body in the SetLimitSpeed(true) mode.
    void ClampSpeed();

    /// 设置 amount of time which must pass before going automatically in
    /// sleep mode when the body has very small movements.
    void SetSleepTime(float m_t) { sleep_time = m_t; }
    float GetSleepTime() const { return sleep_time; }

    /// 设置 max linear speed to be kept for 'sleep_time' before freezing.
    void SetSleepMinSpeed(float m_t) { sleep_minspeed = m_t; }
    float GetSleepMinSpeed() const { return sleep_minspeed; }

    /// 设置 max linear speed to be kept for 'sleep_time' before freezing.
    void SetSleepMinWvel(float m_t) { sleep_minwvel = m_t; }
    float GetSleepMinWvel() const { return sleep_minwvel; }

    // UPDATE FUNCTIONS

    /// Update all auxiliary data of the particles
    virtual void Update(double mytime, bool update_assets = true) override;
    /// Update all auxiliary data of the particles
    virtual void Update(bool update_assets = true) override;

    // SERIALIZATION
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  private:
    std::vector<MotionAparticle*> particles;  ///< the parricles

    MotionSharedMassBody particle_mass;  ///< shared mass of particles

    collision::MotionCollisionModel* particle_collision_model;  ///< sample 碰撞模型

    std::shared_ptr<MotionMaterialSurface> matsurface;  ///< data for surface contact and impact

    bool fixed;
    bool do_collide;
    bool do_limit_speed;

    float max_speed;  ///< limit on linear speed (useful for increased simulation speed)
    float max_wvel;   ///< limit on angular vel. (useful for increased simulation speed)

    float sleep_time;
    float sleep_minspeed;
    float sleep_minwvel;
    float sleep_starttime;
};

MOTION_CLASS_VERSION(MotionParticleCloud,0)

}  // end namespace motion

#endif
