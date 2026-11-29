#ifndef MOTION_MESH_H
#define MOTION_MESH_H

#include <cstdlib>
#include <cmath>

#include "motion/core/Timer.h"
#include "motion/physics/IndexedNodes.h"
#include "motion/fea/ContinuumMaterial.h"
#include "motion/fea/ContactSurface.h"
#include "motion/fea/ElementBase.h"
#include "motion/fea/MeshSurface.h"
#include "motion/fea/NodeFEAbase.h"

namespace motion {

class MotionAssembly;

namespace fea {

/// @addtogroup motion_fea
/// @{

/// Class which defines a mesh of 有限元s of class MotionElementBase,
/// between nodes of class MotionNodeFEAbase.
class MotionApi MotionMesh : public MotionIndexedNodes {

  private:
    std::vector<std::shared_ptr<MotionNodeFEAbase>> vnodes;     ///<  nodes
    std::vector<std::shared_ptr<MotionElementBase>> velements;  ///<  elements

    unsigned int n_dofs;    ///< total degrees of freedom
    unsigned int n_dofs_w;  ///< total degrees of freedom, derivative (Lie algebra)

    std::vector<std::shared_ptr<MotionContactSurface>> vcontactsurfaces;  ///<  contact surfaces
    std::vector<std::shared_ptr<MotionMeshSurface>> vmeshsurfaces;        ///<  mesh surfaces, ex.for loads

    bool automatic_gravity_load;
    int num_points_gravity;

    MotionTimer<> timer_internal_forces;
    MotionTimer<> timer_KRMload;
    int ncalls_internal_forces;
    int ncalls_KRMload;

  public:
    MotionMesh()
        : n_dofs(0),
          n_dofs_w(0),
          automatic_gravity_load(true),
          num_points_gravity(1),
          ncalls_internal_forces(0),
          ncalls_KRMload(0) {}
    MotionMesh(const MotionMesh& other);
    ~MotionMesh() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionMesh* Clone() const override { return new MotionMesh(*this); }

    void AddNode(std::shared_ptr<MotionNodeFEAbase> m_node);
    void AddElement(std::shared_ptr<MotionElementBase> m_elem);
    void ClearNodes();
    void ClearElements();

    /// 获取 array of nodes of this mesh.
    const std::vector<std::shared_ptr<MotionNodeFEAbase>>& GetNodes() const { return vnodes; }

    /// 获取 array of elements of this mesh.
    const std::vector<std::shared_ptr<MotionElementBase>>& GetElements() const { return velements; }

    /// Access the N-th node
    virtual std::shared_ptr<MotionNodeBase> GetNode(unsigned int n) override { return vnodes[n]; }

    /// Access the N-th element
    std::shared_ptr<MotionElementBase> GetElement(unsigned int n) { return velements[n]; }

    /// 获取 number of nodes in the mesh.
    virtual unsigned int GetNnodes() const override { return (unsigned int)vnodes.size(); }

    /// 获取 number of elements in the mesh.
    unsigned int GetNelements() { return (unsigned int)velements.size(); }

    virtual int GetDOF() override { return n_dofs; }
    virtual int GetDOF_w() override { return n_dofs_w; }

    /// Override default in MotionPhysicsItem.
    virtual bool GetCollide() const override { return true; }

    /// Reset counters for internal force and Jacobian evaluations.
    void ResetCounters() {
        ncalls_internal_forces = 0;
        ncalls_KRMload = 0;
    }
    /// Get cumulative number of calls to internal forces evaluation.
    int GetNumCallsInternalForces() { return ncalls_internal_forces; }
    /// Get cumulative number of calls to load Jacobian information.
    int GetNumCallsJacobianLoad() { return ncalls_KRMload; }

    /// Reset timers for internal force and Jacobian evaluations.
    void ResetTimers() {
        timer_internal_forces.reset();
        timer_KRMload.reset();
    }
    /// Get cumulative time for internal force evaluation.
    double GetTimeInternalForces() { return timer_internal_forces(); }
    /// Get cumulative time for Jacobian load calls.
    double GetTimeJacobianLoad() { return timer_KRMload(); }

    /// Add a contact surface.
    void AddContactSurface(std::shared_ptr<MotionContactSurface> m_surf);

    /// Access the N-th contact surface.
    std::shared_ptr<MotionContactSurface> GetContactSurface(unsigned int n) { return vcontactsurfaces[n]; }

    /// Get number of added contact surfaces.
    unsigned int GetNcontactSurfaces() { return (unsigned int)vcontactsurfaces.size(); }

    /// Remove all contact surfaces.
    void ClearContactSurfaces();

    /// Add a mesh surface (set of MotionLoadableUV items that support area loads such as pressure).
    void AddMeshSurface(std::shared_ptr<MotionMeshSurface> m_surf);

    /// Access the N-th mesh surface.
    std::shared_ptr<MotionMeshSurface> GetMeshSurface(unsigned int n) { return vmeshsurfaces[n]; }

    /// Get number of added mesh surfaces
    unsigned int GetNmeshSurfaces() { return (unsigned int)vmeshsurfaces.size(); }

    /// Remove all mesh surfaces.
    void ClearMeshSurfaces() { vmeshsurfaces.clear(); }

    /// Set reference position of nodes as current position, for all nodes.
    void Relax();

    /// Set no speed and no accelerations in nodes (but does not change reference positions).
    void SetNoSpeedNoAcceleration() override;

    /// This recomputes the number of DOFs, constraints,
    /// as well as state offsets of contained items.
    virtual void Setup() override;

    /// Update time dependent data, for all elements.
    /// Updates all [A] coord.systems for all (corotational) elements.
    virtual void Update(double m_time, bool update_assets = true) override;

    // Functions to interface this with MotionPhysicsItem container
    virtual void SyncCollisionModels() override;
    virtual void AddCollisionModelsToSystem() override;
    virtual void RemoveCollisionModelsFromSystem() override;

    /// If true, as by default, this mesh will add automatically a gravity load
    /// to all contained elements (that support gravity) using the G value from the MotionSystem.
    /// So this saves you from adding many MotionLoad<MotionLoaderGravity> to all elements.
    void SetAutomaticGravity(bool mg, int num_points = 1) {
        automatic_gravity_load = mg;
        num_points_gravity = num_points;
    }
    /// Tell if this mesh will add automatically a gravity load to all contained elements.
    bool GetAutomaticGravity() { return automatic_gravity_load; }

    /// Get MotionMesh mass properties
    void ComputeMassProperties(double& mass,          ///< MotionMesh object mass
                               MotionVector<>& com,       ///< MotionMesh center of gravity
                               MotionMatrix33<>& inertia  ///< MotionMesh inertia tensor
                               );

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

    //
    // SYSTEM FUNCTIONS        for interfacing all elements with 求解器
    //

    /// Tell to a system descriptor that there are items of type
    /// MotionKblock in this object (for further passing it to a 求解器)
    /// Basically does nothing, but maybe that inherited classes may specialize this.
    virtual void InjectKRMmatrices(MotionSystemDescriptor& mdescriptor) override;

    /// Adds the current stiffness K and damping R and mass M matrices in encapsulated
    /// MotionKblock item(s), if any. The K, R, M matrices are added with scaling
    /// values Kfactor, Rfactor, Mfactor.
    virtual void KRMmatricesLoad(double Kfactor, double Rfactor, double Mfactor) override;

    /// 设置 'fb' part (the known term) of the encapsulated MotionVariables to zero.
    virtual void VariablesFbReset() override;

    /// Adds the current forces (applied to item) into the
    /// encapsulated MotionVariables, in the 'fb' part: qf+=forces*factor.
    virtual void VariablesFbLoadForces(double factor = 1) override;

    /// Initialize the 'qb' part of the MotionVariables with the
    /// current value of speeds. Note: since 'qb' is the unknown, this
    /// function seems unnecessary, unless used before VariablesFbIncrementMq().
    virtual void VariablesQbLoadSpeed() override;

    /// Adds M*q (masses multiplied current 'qb') to Fb, ex. if qb is initialized
    /// with v_old using VariablesQbLoadSpeed, this method can be used in
    /// timestepping schemes that do: M*v_new = M*v_old + forces*dt.
    virtual void VariablesFbIncrementMq() override;

    /// Fetches the item speed (ex. linear and angular vel.in rigid bodies) from the
    /// 'qb' part of the MotionVariables and sets it as the current item speed.
    /// If 'step' is not 0, also should 计算 approximate acceleration of
    /// the item using backward differences, that is  accel=(new_speed-old_speed)/step.
    /// Mostly used after the 求解器 provided the solution in MotionVariables.
    virtual void VariablesQbSetSpeed(double step = 0) override;

    /// Increment item positions by the 'qb' part of the MotionVariables,
    /// multiplied by a 'step' factor.
    /// <pre>
    ///     pos += qb * step
    /// </pre>
    /// If qb is a speed, this behaves like a single step of 1-st order
    /// 数值 integration (Eulero integration).
    virtual void VariablesQbIncrementPosition(double step) override;

    /// Tell to a system descriptor that there are variables of type
    /// MotionVariables in this object (for further passing it to a 求解器)
    /// Basically does nothing, but maybe that inherited classes may specialize this.
    virtual void InjectVariables(MotionSystemDescriptor& mdescriptor) override;

  private:
    /// Initial setup (before analysis).
    /// This function is called from MotionSystem::SetupInitial, marking a point where system
    /// construction is completed.
    /// <pre>
    ///   - Computes the total number of degrees of freedom
    ///   - Precompute auxiliary data, such as (local) stiffness matrices Kl, if any, for each element.
    /// </pre>
    virtual void SetupInitial() override;

    friend class motion::MotionSystem;
    friend class motion::MotionAssembly;
    friend class motion::modal::MotionModalAssembly;
};

/// @} motion_fea

}  // end namespace fea
}  // end namespace motion

#endif
