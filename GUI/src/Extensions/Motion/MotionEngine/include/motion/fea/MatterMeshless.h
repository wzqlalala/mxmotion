#ifndef MOTION_MATTERMESHLESS_H
#define MOTION_MATTERMESHLESS_H

#include <cmath>

#include "motion/collision/CollisionModel.h"
#include "motion/physics/IndexedNodes.h"
#include "motion/physics/NodeXYZ.h"
#include "motion/fea/ContinuumMaterial.h"
#include "motion/solver/VariablesNode.h"

namespace motion {

// Forward references (for parent hierarchy pointer)
class MotionSystem;

namespace fea {

/// @addtogroup motion_fea
/// @{

// Forward
class MotionMatterMeshless;

/// 类： a single node in the meshless FEA  cluster
class MotionApi MotionNodeMeshless : public MotionNodeXYZ, public MotionContactable_1vars<3> {
  public:
    MotionNodeMeshless();
    MotionNodeMeshless(const MotionNodeMeshless& other);
    ~MotionNodeMeshless();

    MotionNodeMeshless& operator=(const MotionNodeMeshless& other);

    //
    // FUNCTIONS
    //

    /// Reference (initial) position of the node - in absolute csys.
    /// Note that the simulation algorithm might reset this once in a while, exp. for highly plastic objects.
    MotionVector<> GetPosReference() { return pos_ref; }
    /// Reference (initial) position of the node - in absolute csys.
    void SetPosReference(const MotionVector<>& mpos) { pos_ref = mpos; }

    /// 获取 kernel radius (max. radius while checking surrounding particles).
    double GetKernelRadius() { return h_rad; }
    /// 设置 kernel radius (max. radius while checking surrounding particles).
    void SetKernelRadius(double mr);

    /// Get collision radius (for colliding with bodies, boundaries, etc.).
    double GetCollisionRadius() { return coll_rad; }
    /// Set collision radius (for colliding with bodies, boundaries, etc.)
    void SetCollisionRadius(double mr);

    /// 设置 mass of the node.
    void SetMass(double mmass) override { this->variables.SetNodeMass(mmass); }
    /// 获取 mass of the node.
    double GetMass() const override { return variables.GetNodeMass(); }

    /// Access the variables of the node.
    virtual MotionVariablesNode& Variables() override { return variables; }

    // 获取 SPH container
    MotionMatterMeshless* GetMatterContainer() const { return container; }
    // 设置 SPH container
    void SetMatterContainer(MotionMatterMeshless* mc) { container = mc; }

    //
    // INTERFACE TO MotionContactable
    //

	virtual MotionContactable::eMotionContactableType GetContactableType() const override { return CONTACTABLE_3; }

    /// Access variables.
    virtual MotionVariables* GetVariables1() override { return &Variables(); }

    /// Tell if the object must be considered in collision detection.
    virtual bool IsContactActive() override { return true; }

    /// 获取 number of DOFs affected by this object (position part).
    virtual int ContactableGet_ndof_x() override { return 3; }

    /// 获取 number of DOFs affected by this object (speed part).
    virtual int ContactableGet_ndof_w() override { return 3; }

    /// 获取一个ll the DOFs packed in a single vector (position part).
    virtual void ContactableGetStateBlock_x(MotionState& x) override { x.segment(0,3) = this->pos.eigen(); }

    /// 获取一个ll the DOFs packed in a single vector (speed part).
    virtual void ContactableGetStateBlock_w(MotionStateDelta& w) override { w.segment(0,3) = this->pos_dt.eigen(); }

    /// Increment the provided state of this object by the given state-delta increment.
    /// Compute: x_new = x + dw.
    virtual void ContactableIncrementState(const MotionState& x, const MotionStateDelta& dw, MotionState& x_new) override {
        NodeIntStateIncrement(0, x_new, x, 0, dw);
    }

    /// Express the local point in absolute frame, for the given state position.
    virtual MotionVector<> GetContactPoint(const MotionVector<>& loc_point, const MotionState& state_x) override {
        return state_x.segment(0, 3);
    }

    /// 获取 absolute speed of a local point attached to the contactable.
    /// The given point is assumed to be expressed in the local frame of this object.
    /// This function must use the provided states.
    virtual MotionVector<> GetContactPointSpeed(const MotionVector<>& loc_point,
                                            const MotionState& state_x,
                                            const MotionStateDelta& state_w) override {
        return state_w.segment(0, 3);
    }

    /// 获取 absolute speed of point abs_point if attached to the surface.
    /// Easy in this case because there are no roations..
    virtual MotionVector<> GetContactPointSpeed(const MotionVector<>& abs_point) override { return this->pos_dt; }

    /// 返回 coordinate system for the associated collision model.
    /// MotionCollisionModel might call this to get the position of the
    /// contact model (when rigid) and sync it.
    virtual MotionCoordsys<> GetCsysForCollisionModel() override { return MotionCoordsys<>(this->pos, QNULL); }

    /// Apply the force, expressed in absolute reference, applied in pos, to the
    /// coordinates of the variables. Force for example could come from a penalty model.
    virtual void ContactForceLoadResidual_F(const MotionVector<>& F,
                                            const MotionVector<>& abs_point,
                                            MotionVectorDynamic<>& R) override;

    /// Apply the given force at the given point and load the generalized force array.
    /// The force and its application point are specified in the gloabl frame.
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

    /// Used by some SMC code.
    virtual double GetContactableMass() override { return this->GetMass(); }

    /// This is only for backward compatibility.
    virtual MotionPhysicsItem* GetPhysicsItem() override;

    //
    // DATA
    //

    MotionMatterMeshless* container;

    MotionVector<> pos_ref;

    MotionMatrix33<> Amoment;
    MotionMatrix33<> J;
    MotionMatrix33<> FA;

    MotionStrainTensor<> t_strain;
    MotionStrainTensor<> p_strain;  ///< plastic strain
    MotionStrainTensor<> e_strain;  ///< elastic strain
    MotionStressTensor<> e_stress;  ///< stress

    MotionVariablesNode variables;
    collision::MotionCollisionModel* collision_model;

    MotionVector<> UserForce;

    double volume;
    double density;
    double h_rad;
    double coll_rad;
    double hardening;
};

/// 类： clusters of nodes that can simulate a visco-elasto-plastic deformable
/// solid using the approach in Mueller ("Point based.." 2004 paper), that is with
/// a 'meshless' FEA approach.
class MotionApi MotionMatterMeshless : public MotionIndexedNodes {

  private:
    std::vector<std::shared_ptr<MotionNodeMeshless> > nodes;  ///< nodes
    std::shared_ptr<MotionContinuumElastoplastic> material;   ///< continuum material
    double viscosity;                                     ///< viscosity
    bool do_collide;                                      ///< flag indicating whether or not nodes collide
    std::shared_ptr<MotionMaterialSurface> matsurface;        ///< data for surface contact and impact

  public:
    /// Build a cluster of nodes for Meshless and meshless FEA.
    /// By default the cluster will contain 0 particles.
    MotionMatterMeshless();
    MotionMatterMeshless(const MotionMatterMeshless& other);
    ~MotionMatterMeshless();

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionMatterMeshless* Clone() const override { return new MotionMatterMeshless(*this); }

    /// Enable/disable the collision for this cluster of particles.
    /// before anim starts (it is not automatically
    /// recomputed here because of performance issues.)
    void SetCollide(bool mcoll);
    virtual bool GetCollide() const override { return do_collide; }

    /// 获取 number of scalar coordinates (variables), if any, in this item.
    virtual int GetDOF() override { return 3 * GetNnodes(); }

    /// 获取 number of nodes.
    virtual unsigned int GetNnodes() const override { return (unsigned int)nodes.size(); }

    /// Access the N-th node.
    virtual std::shared_ptr<MotionNodeBase> GetNode(unsigned int n) override {
        assert(n < nodes.size());
        return nodes[n];
    }

    /// Resize the node cluster. Also clear the state of
    /// previously created particles, if any.
    void ResizeNnodes(int newsize);

    /// Add a new node to the particle cluster, passing a
    /// vector as initial position.
    void AddNode(MotionVector<double> initial_state);

    /// 设置 material surface for 'boundary contact'.
    void SetMaterialSurface(const std::shared_ptr<MotionMaterialSurface>& mnewsurf) { matsurface = mnewsurf; }

    /// 设置 material surface for 'boundary contact'.
    std::shared_ptr<MotionMaterialSurface>& GetMaterialSurface() { return matsurface; }

    //
    // STATE FUNCTIONS
    //

    // Override/implement interfaces for global state vectors, see MotionPhysicsItem for comments.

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

    // Override/implement system functions of MotionPhysicsItem (to assemble/manage data for system 求解器))

    virtual void VariablesFbReset() override;
    virtual void VariablesFbLoadForces(double factor = 1) override;
    virtual void VariablesQbLoadSpeed() override;
    virtual void VariablesFbIncrementMq() override;
    virtual void VariablesQbSetSpeed(double step = 0) override;
    virtual void VariablesQbIncrementPosition(double step) override;
    virtual void InjectVariables(MotionSystemDescriptor& mdescriptor) override;

    // Other functions

    /// Set no speed and no accelerations (but does not change the position).
    void SetNoSpeedNoAcceleration() override;

    /// Synchronize coll.models coordinates and bounding boxes to the positions of the particles.
    virtual void SyncCollisionModels() override;
    virtual void AddCollisionModelsToSystem() override;
    virtual void RemoveCollisionModelsFromSystem() override;

    void UpdateParticleCollisionModels();

    /// Access the material.
    std::shared_ptr<MotionContinuumElastoplastic>& GetMaterial() { return material; }

    /// Change the default material (by default it is a MotionContinuumPlasticVonMises )
    /// with a new one, that you create and handle with smart pointer, so you do not have to worry about deletion.
    void ReplaceMaterial(std::shared_ptr<MotionContinuumElastoplastic> newmaterial);

    /// 设置 Newtonian viscosity of the material.
    void SetViscosity(double mvisc) { viscosity = mvisc; }
    /// 获取 Newtonian viscosity of the material.
    double GetViscosity() const { return viscosity; }

    /// Initialize the material as a prismatic region filled with nodes,
    /// initially well ordered as a lattice. This is a helper function
    /// so that you avoid to create all nodes one by one with many calls
    /// to AddNode() .
    void FillBox(
        const MotionVector<> size,         ///< x,y,z sizes of the box to fill (better if integer multiples of spacing)
        const double spacing,          ///< the spacing between two near nodes
        const double initial_density,  ///< density of the material inside the box, for initialization of node's masses
        const MotionCoordsys<> cords = CSYSNORM,  ///< position and rotation of the box
        const bool do_centeredcube =
            false,  ///< if false, array is simply cubic, if true is centered cubes (highest regularity)
        const double kernel_sfactor = 2.2,  ///< the radius of kernel of the particle is 'spacing' multiplied this value
        const double randomness = 0.0       ///< randomness of the initial distribution lattice, 0...1
        );

    //
    // UPDATE FUNCTIONS
    //

    /// Update all auxiliary data of the particles.
    virtual void Update(double mytime, bool update_assets = true) override;
    /// Update all auxiliary data of the particles.
    virtual void Update(bool update_assets = true) override;

    //
    // STREAMING
    //

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

/// @} motion_fea

}  // end namespace fea
}  // end namespace motion

#endif
