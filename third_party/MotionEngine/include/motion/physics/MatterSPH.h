#ifndef MOTION_MATTERSPH_H
#define MOTION_MATTERSPH_H

#include <cmath>

#include "motion/collision/CollisionModel.h"
#include "motion/physics/IndexedNodes.h"
#include "motion/physics/NodeXYZ.h"
#include "motion/fea/ContinuumMaterial.h"
#include "motion/solver/VariablesNode.h"

namespace motion {

// Forward references (for parent hierarchy pointer)
class MotionSystem;
class MotionMatterSPH;

/// 类： a single node in the SPH cluster.
/// Does not define mass, inertia and shape because those are shared among them.

class MotionApi MotionNodeSPH : public MotionNodeXYZ, public MotionContactable_1vars<3> {
  public:
    MotionNodeSPH();
    MotionNodeSPH(const MotionNodeSPH& other);
    ~MotionNodeSPH();

    MotionNodeSPH& operator=(const MotionNodeSPH& other);

    //
    // 函数
    //

    // 获取 kernel radius (max. radius while checking surrounding particles)
    double GetKernelRadius() const { return h_rad; }
    void SetKernelRadius(double mr);

    // Set collision radius (for colliding with bodies, boundaries, etc.)
    double GetCollisionRadius() const { return coll_rad; }
    void SetCollisionRadius(double mr);

    // 设置 mass of the node
    void SetMass(double mmass) override { variables.SetNodeMass(mmass); }
    // 获取 mass of the node
    double GetMass() const override { return variables.GetNodeMass(); }

    // Access the variables of the node
    virtual MotionVariablesNode& Variables() override { return variables; }

    // 获取 SPH container
    MotionMatterSPH* GetContainer() const { return container; }
    // 设置 SPH container
    void SetContainer(MotionMatterSPH* mc) { container = mc; }

    //
    // INTERFACE TO MotionContactable
    //

	virtual MotionContactable::eMotionContactableType GetContactableType() const override { return CONTACTABLE_3; }

    /// Access variables.
    virtual MotionVariables* GetVariables1() override { return &Variables(); }

    /// Tell if the object must be considered in 碰撞检测.
    virtual bool IsContactActive() override { return true; }

    /// 获取 number of DOFs affected by this object (position part).
    virtual int ContactableGet_ndof_x() override { return 3; }

    /// 获取 number of DOFs affected by this object (speed part).
    virtual int ContactableGet_ndof_w() override { return 3; }

    /// 获取一个ll the DOFs packed in a single vector (position part)
    virtual void ContactableGetStateBlock_x(MotionState& x) override { x.segment(0, 3) = pos.eigen(); }

    /// 获取一个ll the DOFs packed in a single vector (speed part)
    virtual void ContactableGetStateBlock_w(MotionStateDelta& w) override { w.segment(0, 3) = pos_dt.eigen(); }

    /// Increment the provided state of this object by the given state-delta increment.
    /// Compute: x_new = x + dw.
    virtual void ContactableIncrementState(const MotionState& x, const MotionStateDelta& dw, MotionState& x_new) override {
        NodeIntStateIncrement(0, x_new, x, 0, dw);
    }

    /// Express the local point in absolute frame, for the given state position.
    virtual MotionVector<> GetContactPoint(const MotionVector<>& loc_point, const MotionState& state_x) override {
        return MotionVector<>(state_x.segment(0, 3));
    }

    /// 获取 absolute speed of a local point attached to the contactable.
    /// The given point is assumed to be expressed in the local frame of this object.
    /// This function must use the provided states.
    virtual MotionVector<> GetContactPointSpeed(const MotionVector<>& loc_point,
                                            const MotionState& state_x,
                                            const MotionStateDelta& state_w) override {
        return MotionVector<>(state_w.segment(0, 3));
    }

    /// 获取 absolute speed of point abs_point if attached to the surface.
    /// Easy in this case because there are no rotations..
    virtual MotionVector<> GetContactPointSpeed(const MotionVector<>& abs_point) override { return pos_dt; }

    /// 返回 coordinate system for the associated 碰撞模型.
    /// MotionCollisionModel might call this to get the position of the
    /// contact model (when rigid) and sync it.
    virtual MotionCoordsys<> GetCsysForCollisionModel() override { return MotionCoordsys<>(pos, QUNIT); }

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
                                   int offset) override {
        Q.segment(offset, 3) = F.eigen();
    }

    /// Compute the jacobian(s) part(s) for this contactable item. For example,
    /// if the contactable is a MotionBody, this should update the corresponding 1x6 jacobian.
    virtual void ComputeJacobianForContactPart(const MotionVector<>& abs_point,
                                               MotionMatrix33<>& contact_plane,
                                               type_constraint_tuple& jacobian_tuple_N,
                                               type_constraint_tuple& jacobian_tuple_U,
                                               type_constraint_tuple& jacobian_tuple_V,
                                               bool second) override;

    virtual double GetContactableMass() override { return GetMass(); }

    /// This is only for backward compatibility
    virtual MotionPhysicsItem* GetPhysicsItem() override;

    // SERIALIZATION

    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

    //
    // DATA
    //

    MotionMatterSPH* container;

    MotionVariablesNode variables;

    collision::MotionCollisionModel* collision_model;

    MotionVector<> UserForce;

    double volume;
    double density;
    double h_rad;
    double coll_rad;
    double pressure;
};

/// 类： SPH fluid material, with basic property of incompressible fluid.

class MotionApi MotionContinuumSPH : public fea::MotionContinuumMaterial {

  private:
    double viscosity;
    double surface_tension;
    double pressure_stiffness;

  public:
    /// Create a continuum isotropic elastoplastic material,
    /// where you can define also plastic and elastic max. stress (yield limits
    /// for transition elastic->blastic and plastic->fracture).
    MotionContinuumSPH(double m_refdensity = 1000, double mviscosity = 0.1, double mtension = 0)
        : viscosity(mviscosity),
          surface_tension(mtension),
          pressure_stiffness(100),
          MotionContinuumMaterial(m_refdensity) {}
    MotionContinuumSPH(const MotionContinuumSPH& other);
    virtual ~MotionContinuumSPH() {}

    /// 设置 viscosity, in [Pa s] units.
    void Set_viscosity(double mvisc) { viscosity = mvisc; }
    /// 获取 viscosity.
    double Get_viscosity() const { return viscosity; }

    /// 设置 surface tension coefficient.
    void Set_surface_tension(double mten) { surface_tension = mten; }
    /// 获取 surface tension coefficient.
    double Get_surface_tension() const { return surface_tension; }

    /// 设置 pressure stiffness (should be infinite for water
    /// or other almost-incompressible fluids, but too large
    /// values can cause numerical troubles).
    void Set_pressure_stiffness(double mst) { pressure_stiffness = mst; }
    /// 设置 pressure stiffness.
    double Get_pressure_stiffness() const { return pressure_stiffness; }

    // SERIALIZATION

    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

/// 类： clusters of point nodes that can simulate a fluid or an elastic/plastic
/// solid with the Smooth Particle Hydrodynamics (SPH) approach, that is with a
/// 'meshless' FEA approach.

class MotionApi MotionMatterSPH : public MotionIndexedNodes {

  private:
    std::vector<std::shared_ptr<MotionNodeSPH> > nodes;     ///< the nodes (markers)
    MotionContinuumSPH material;                            ///< continuum material properties
    std::shared_ptr<MotionMaterialSurface> matsurface;  ///< data for surface contact and impact
    bool do_collide;                                    ///< flag indicating whether or not nodes collide

  public:
    /// Build a cluster of nodes for SPH and meshless FEM.
    /// By default the cluster will contain 0 particles.
    MotionMatterSPH();
    MotionMatterSPH(const MotionMatterSPH& other);
    ~MotionMatterSPH();

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionMatterSPH* Clone() const override { return new MotionMatterSPH(*this); }

    /// Enable/disable the collision for this cluster of particles.
    /// before anim starts (it is not automatically
    /// recomputed here because of performance issues.)
    void SetCollide(bool mcoll);
    virtual bool GetCollide() const override { return do_collide; }

    /// 获取 number of scalar coordinates (variables), if any, in this item
    virtual int GetDOF() override { return 3 * GetNnodes(); }

    //
    // 函数
    //

    /// 获取 number of nodes
    virtual unsigned int GetNnodes() const override { return (unsigned int)nodes.size(); }

    /// Access the N-th node
    virtual std::shared_ptr<MotionNodeBase> GetNode(unsigned int n) override {
        assert(n < nodes.size());
        return nodes[n];
    }

    /// Resize the node cluster. Also clear the state of
    /// previously created particles, if any.
    void ResizeNnodes(int newsize);

    /// 添加 new node to the particle cluster, passing a
    /// vector as initial position.
    void AddNode(MotionVector<double> initial_state);

    /// 设置 material surface for 'boundary contact'
    void SetMaterialSurface(const std::shared_ptr<MotionMaterialSurface>& mnewsurf) { matsurface = mnewsurf; }

    /// 设置 material surface for 'boundary contact'
    std::shared_ptr<MotionMaterialSurface>& GetMaterialSurface() { return matsurface; }

    //
    // STATE FUNCTIONS
    //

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

    //
    // SOLVER INTERFACE
    //

    // Override/implement system functions of MotionPhysicsItem
    // (to assemble/manage data for system solver)

    /// 设置 'fb' part of the encapsulated MotionVariablesBody to zero.
    virtual void VariablesFbReset() override;

    /// Adds the current forces applied to body (including gyroscopic torque) in
    /// encapsulated MotionVariablesBody, in the 'fb' part: qf+=forces*factor
    virtual void VariablesFbLoadForces(double factor = 1) override;

    /// Initialize the 'qb' part of the MotionVariablesBody with the
    /// current value of body speeds. Note: since 'qb' is the unknown, this
    /// function seems unuseful, unless used before VariablesFbIncrementMq()
    virtual void VariablesQbLoadSpeed() override;

    /// Adds M*q (masses multiplied current 'qb') to Fb, ex. if qb is initialized
    /// with v_old using VariablesQbLoadSpeed, this method can be used in
    /// timestepping schemes that do: M*v_new = M*v_old + forces*dt
    virtual void VariablesFbIncrementMq() override;

    /// Fetches the body speed (both linear and angular) from the
    /// 'qb' part of the MotionVariablesBody (does not updates the full body&markers state)
    /// and sets it as the current body speed.
    /// If 'step' is not 0, also computes the approximate acceleration of
    /// the body using backward differences, that is  accel=(new_speed-old_speed)/step.
    /// Mostly used after the solver provided the solution in MotionVariablesBody .
    virtual void VariablesQbSetSpeed(double step = 0) override;

    /// Increment body position by the 'qb' part of the MotionVariablesBody,
    /// multiplied by a 'step' factor.
    ///     pos+=qb*step
    /// If qb is a speed, this behaves like a single step of 1-st order
    /// numerical integration (Eulero integration).
    /// Does not automatically update markers & forces.
    virtual void VariablesQbIncrementPosition(double step) override;

    /// Tell to a system descriptor that there are variables of type
    /// MotionVariables in this object (for further passing it to a solver)
    /// Basically does nothing, but maybe that inherited classes may specialize this.
    virtual void InjectVariables(MotionSystemDescriptor& mdescriptor) override;

    // 其他 functions

    /// Set no speed and no accelerations (but does not change the position)
    void SetNoSpeedNoAcceleration() override;

    /// Synchronize coll.models coordinates and bounding boxes to the positions of the particles.
    virtual void SyncCollisionModels() override;
    virtual void AddCollisionModelsToSystem() override;
    virtual void RemoveCollisionModelsFromSystem() override;

    void UpdateParticleCollisionModels();

    /// Access the material
    MotionContinuumSPH& GetMaterial() { return material; }

    /// Initialize the fluid as a prismatic region filled with nodes,
    /// initially well ordered as a lattice. This is a helper function
    /// so that you avoid to create all nodes one by one with many calls
    /// to AddNode() .
    void FillBox(
        const MotionVector<> size,                ///< x,y,z sizes of the box to fill (better if integer multiples of spacing)
        const double spacing,                 ///< the spacing between two near nodes
        const double initial_density,         ///< density of the material inside the box, for initialization of node's masses
        const MotionCoordsys<> cords = CSYSNORM,  ///< position and rotation of the box
        const bool do_centeredcube = true,    ///< if false, array is simply cubic, if true is centered cubes (highest regularity)
        const double kernel_sfactor = 2.2,    ///< the radius of kernel of the particle is 'spacing' multiplied this value
        const double randomness = 0.0         ///< randomness of the initial distribution lattice, 0...1
        );

    //
    // UPDATE FUNCTIONS
    //

    /// Update all auxiliary data of the particles
    virtual void Update(double mytime, bool update_assets = true) override;
    /// Update all auxiliary data of the particles
    virtual void Update(bool update_assets = true) override;

    // SERIALIZATION

    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

}  // end namespace motion

#endif
