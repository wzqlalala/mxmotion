#ifndef MOTION_NODEFEAXYZ_H
#define MOTION_NODEFEAXYZ_H

#include "motion/physics/NodeXYZ.h"
#include "motion/solver/VariablesNode.h"
#include "motion/fea/NodeFEAbase.h"

namespace motion {
namespace fea {

/// @addtogroup fea_nodes
/// @{

// Forward declaration
class MotionMesh;

/// Class for a generic 3D 有限元 node, with x,y,z displacement.
/// This is the typical node that can be used for tetrahedrons, etc.
class MotionApi MotionNodeFEAxyz : public MotionNodeFEAbase, public MotionNodeXYZ, public MotionVariableTupleCarrier_1vars<3> {
  public:
    MotionNodeFEAxyz(MotionVector<> initial_pos = VNULL);
    MotionNodeFEAxyz(const MotionNodeFEAxyz& other);
    virtual ~MotionNodeFEAxyz() {}

    MotionNodeFEAxyz& operator=(const MotionNodeFEAxyz& other);

    virtual MotionVariablesNode& Variables() override { return variables; }

    /// 设置 rest position as the actual position.
    virtual void Relax() override;

    /// Reset to no speed and acceleration.
    virtual void SetNoSpeedNoAcceleration() override;

    /// Fix/release this node.
    /// If fixed, its state variables are not changed by the 求解器.
    virtual void SetFixed(bool fixed) override;

    /// Return true if the node is fixed (i.e., its state variables are not changed by the 求解器).
    virtual bool IsFixed() const override;

    /// Get mass of the node.
    virtual double GetMass() const override { return variables.GetNodeMass(); }
    /// Set mass of the node.
    virtual void SetMass(double m) override { variables.SetNodeMass(m); }

    /// 设置 initial (reference) position
    virtual void SetX0(MotionVector<> x) { X0 = x; }
    /// 获取 initial (reference) position
    virtual MotionVector<> GetX0() { return X0; }

    /// 设置 3d applied force, in absolute reference
    virtual void SetForce(MotionVector<> f) { Force = f; }
    /// 获取 3d applied force, in absolute reference
    virtual MotionVector<> GetForce() { return Force; }

    /// 获取 number of degrees of freedom
    virtual int GetNdofX() const override { return 3; }

    // INTERFACE to MotionVariableTupleCarrier_1vars
    virtual MotionVariables* GetVariables1() override { return &Variables(); }

    // Functions for interfacing to the state bookkeeping

    virtual void NodeIntStateGather(const unsigned int off_x,
                                    MotionState& x,
                                    const unsigned int off_v,
                                    MotionStateDelta& v,
                                    double& T) override;
    virtual void NodeIntStateScatter(const unsigned int off_x,
                                     const MotionState& x,
                                     const unsigned int off_v,
                                     const MotionStateDelta& v,
                                     const double T) override;
    virtual void NodeIntStateGatherAcceleration(const unsigned int off_a, MotionStateDelta& a) override;
    virtual void NodeIntStateScatterAcceleration(const unsigned int off_a, const MotionStateDelta& a) override;
    virtual void NodeIntStateIncrement(const unsigned int off_x,
                                       MotionState& x_new,
                                       const MotionState& x,
                                       const unsigned int off_v,
                                       const MotionStateDelta& Dv) override;
    virtual void NodeIntStateGetIncrement(const unsigned int off_x,
                                          const MotionState& x_new,
                                          const MotionState& x,
                                          const unsigned int off_v,
                                          MotionStateDelta& Dv) override;
    virtual void NodeIntLoadResidual_F(const unsigned int off, MotionVectorDynamic<>& R, const double c) override;
    virtual void NodeIntLoadResidual_Mv(const unsigned int off,
                                        MotionVectorDynamic<>& R,
                                        const MotionVectorDynamic<>& w,
                                        const double c) override;
    virtual void NodeIntToDescriptor(const unsigned int off_v,
                                     const MotionStateDelta& v,
                                     const MotionVectorDynamic<>& R) override;
    virtual void NodeIntFromDescriptor(const unsigned int off_v, MotionStateDelta& v) override;

    // Functions for interfacing to the 求解器

    virtual void InjectVariables(MotionSystemDescriptor& descriptor) override;
    virtual void VariablesFbReset() override;
    virtual void VariablesFbLoadForces(double factor = 1) override;
    virtual void VariablesQbLoadSpeed() override;
    virtual void VariablesQbSetSpeed(double step = 0) override;
    virtual void VariablesFbIncrementMq() override;
    virtual void VariablesQbIncrementPosition(double step) override;

    // SERIALIZATION

    virtual void ArchiveOUT(MotionArchiveOut& archive) override;
    virtual void ArchiveIN(MotionArchiveIn& archive) override;

  protected:
    MotionVariablesNode variables;  ///< 3D node variables, with x,y,z
    MotionVector<> X0;              ///< reference position
    MotionVector<> Force;           ///< applied force
};

/// @} fea_nodes

}  // end namespace fea
}  // end namespace motion

#endif
