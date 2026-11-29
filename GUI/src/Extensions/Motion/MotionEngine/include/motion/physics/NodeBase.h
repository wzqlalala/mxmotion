#ifndef MOTION_NODEBASE_H
#define MOTION_NODEBASE_H

#include "motion/physics/PhysicsItem.h"
#include "motion/solver/VariablesBodyOwnMass.h"

namespace motion {

/// 类： a node, that has some degrees of freedom.
/// It is like a lightweight version of a MotionPhysicsItem; often a MotionPhysicsItem is used as a
/// container for a cluster of these MotionNodeBase.
class MotionApi MotionNodeBase {
  public:
    MotionNodeBase();
    MotionNodeBase(const MotionNodeBase& other);
    virtual ~MotionNodeBase() {}

    MotionNodeBase& operator=(const MotionNodeBase& other);

    // Functions for interfacing to the state bookkeeping

    /// 获取 number of degrees of freedom.
    virtual int GetNdofX() const = 0;

    /// 获取 number of degrees of freedom, derivative.
    /// This might be different from ndof_x if quaternions are used for rotations and derivative is angular velocity.
    virtual int GetNdofW() const { return GetNdofX(); }

    /// 获取 actual number of active degrees of freedom.
    /// The default implementation returns the full number of DOFs for this node, but derived classes may allow fixing
    /// some of the node variables.
    virtual int GetNdofX_active() const { return GetNdofX(); }

    /// 获取 actual number of active degrees of freedom, derivative.
    /// The default implementation returns the full number of DOFs for this node, but derived classes may allow fixing
    /// some of the node variables.
    virtual int GetNdofW_active() const { return GetNdofW(); }

    /// Return true if all node DOFs are active (no node variable is fixed).
    virtual bool UseFullDof() const { return true; }

    /// Get offset in the state vector (position part).
    unsigned int NodeGetOffsetX() { return offset_x; }

    /// Get offset in the state vector (speed part).
    unsigned int NodeGetOffsetW() { return offset_w; }

    /// Set offset in the state vector (position part).
    void NodeSetOffset_x(const unsigned int moff) { offset_x = moff; }
    /// Set offset in the state vector (speed part).
    void NodeSetOffset_w(const unsigned int moff) { offset_w = moff; }

    virtual void NodeIntStateGather(const unsigned int off_x,
                                    MotionState& x,
                                    const unsigned int off_v,
                                    MotionStateDelta& v,
                                    double& T) {}
    virtual void NodeIntStateScatter(const unsigned int off_x,
                                     const MotionState& x,
                                     const unsigned int off_v,
                                     const MotionStateDelta& v,
                                     const double T) {}
    virtual void NodeIntStateGatherAcceleration(const unsigned int off_a, MotionStateDelta& a) {}
    virtual void NodeIntStateScatterAcceleration(const unsigned int off_a, const MotionStateDelta& a) {}
    virtual void NodeIntStateIncrement(const unsigned int off_x,
                                       MotionState& x_new,
                                       const MotionState& x,
                                       const unsigned int off_v,
                                       const MotionStateDelta& Dv);
    virtual void NodeIntStateGetIncrement(const unsigned int off_x,
                                          const MotionState& x_new,
                                          const MotionState& x,
                                          const unsigned int off_v,
                                          MotionStateDelta& Dv);
    virtual void NodeIntLoadResidual_F(const unsigned int off, MotionVectorDynamic<>& R, const double c) {}
    virtual void NodeIntLoadResidual_Mv(const unsigned int off,
                                        MotionVectorDynamic<>& R,
                                        const MotionVectorDynamic<>& w,
                                        const double c) {}
    virtual void NodeIntToDescriptor(const unsigned int off_v, const MotionStateDelta& v, const MotionVectorDynamic<>& R) {}
    virtual void NodeIntFromDescriptor(const unsigned int off_v, MotionStateDelta& v) {}

    // Functions for interfacing to the solver

    /// Tell to a system descriptor that there are variables of type
    /// MotionVariables in this object (for further passing it to a solver).
    virtual void InjectVariables(MotionSystemDescriptor& mdescriptor) {}

    /// 设置 'fb' part (the known term) of the encapsulated MotionVariables to zero.
    virtual void VariablesFbReset() {}

    /// Add the current forces (applied to node) into the encapsulated MotionVariables.
    /// Include in the 'fb' part: qf+=forces*factor
    virtual void VariablesFbLoadForces(double factor = 1) {}

    /// Initialize the 'qb' part of the MotionVariables with the current value of speeds.
    virtual void VariablesQbLoadSpeed() {}

    /// Add M*q (masses multiplied current 'qb') to Fb, ex. if qb is initialized
    /// with v_old using VariablesQbLoadSpeed, this method can be used in
    /// timestepping schemes that do: M*v_new = M*v_old + forces*dt
    virtual void VariablesFbIncrementMq() {}

    /// Fetch the item speed (ex. linear velocity, in xyz nodes) from the
    /// 'qb' part of the MotionVariables and sets it as the current item speed.
    /// If 'step' is not 0, also should 计算 approximate acceleration of
    /// the item using backward differences, that is  accel=(new_speed-old_speed)/step.
    /// Mostly used after the solver provided the solution in MotionVariables.
    virtual void VariablesQbSetSpeed(double step = 0) {}

    /// Increment node positions by the 'qb' part of the MotionVariables,
    /// multiplied by a 'step' factor.
    ///     pos+=qb*step
    /// If qb is a speed, this behaves like a single step of 1-st order
    /// numerical integration (Eulero integration).
    virtual void VariablesQbIncrementPosition(double step) {}

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive);

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive);

  protected:
    unsigned int offset_x;  ///< offset in vector of state (position part)
    unsigned int offset_w;  ///< offset in vector of state (speed part)
};

MOTION_CLASS_VERSION(MotionNodeBase, 0)

}  // end namespace motion

#endif
