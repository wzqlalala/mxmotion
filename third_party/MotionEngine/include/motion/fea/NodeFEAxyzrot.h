#ifndef MOTION_NODEFEAXYZROT_H
#define MOTION_NODEFEAXYZROT_H

#include "motion/core/FrameMoving.h"
#include "motion/physics/BodyFrame.h"
#include "motion/physics/Loadable.h"
#include "motion/solver/VariablesBodyOwnMass.h"
#include "motion/fea/NodeFEAbase.h"

namespace motion {
namespace fea {

/// @addtogroup fea_nodes
/// @{

/// Class for a generic ED 有限元 node, with x,y,z displacement and a 3D rotation.
/// This is the typical node that can be used for beams, etc.
class MotionApi MotionNodeFEAxyzrot : public MotionNodeFEAbase, public MotionBodyFrame, public MotionVariableTupleCarrier_1vars<6>, public MotionLoadableUVW {
  public:
    MotionNodeFEAxyzrot(MotionFrame<> initialf = MotionFrame<>());
    MotionNodeFEAxyzrot(const MotionNodeFEAxyzrot& other);
    ~MotionNodeFEAxyzrot() {}

    MotionNodeFEAxyzrot& operator=(const MotionNodeFEAxyzrot& other);

    virtual MotionVariables& Variables() override { return variables; }

    /// 设置 rest position as the actual position.
    virtual void Relax() override {
        X0 = *this;
        SetNoSpeedNoAcceleration();
    }

    /// Reset to no speed and acceleration.
    virtual void SetNoSpeedNoAcceleration() override;

    /// Fix/release this node.
    /// If fixed, its state variables are not changed by the 求解器.
    virtual void SetFixed(bool fixed) override;

    /// Return true if the node is fixed (i.e., its state variables are not changed by the 求解器).
    virtual bool IsFixed() const override;

    /// 获取一个tomic mass of the node.
    double GetMass() { return variables.GetBodyMass(); }
    /// 设置一个tomic mass of the node.
    void SetMass(double mm) { variables.SetBodyMass(mm); }

    /// Access atomic inertia of the node.
    MotionMatrix33<>& GetInertia() { return variables.GetBodyInertia(); }

    /// 设置 initial (reference) frame
    void SetX0(MotionFrame<> mx) { X0 = mx; }
    /// 获取 initial (reference) frame
    const MotionFrame<>& GetX0() const { return X0; }
    /// Access  the initial (reference) frame
    MotionFrame<>& GetX0ref() { return X0; }

    /// 设置 3d applied force, in absolute reference
    void SetForce(MotionVector<> mf) { Force = mf; }
    /// 获取 3d applied force, in absolute reference
    const MotionVector<>& GetForce() const { return Force; }

    /// 设置 3d applied torque, in node reference
    void SetTorque(MotionVector<> mf) { Torque = mf; }
    /// 获取 3d applied torque, in node reference
    const MotionVector<>& GetTorque() const { return Torque; }

    /// Access the frame of the node - in absolute csys,
    /// with infos on actual position, speed, acceleration, etc.
    MotionFrameMoving<>& Frame() { return *this; }

    /// 获取 number of degrees of freedom (7 because quaternion for rotation).
    virtual int GetNdofX() const override { return 7; }

    /// 获取 number of degrees of freedom, derivative (6 because angular velocity for rotation derivative).
    virtual int GetNdofW() const override { return 6; }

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

    virtual void InjectVariables(MotionSystemDescriptor& mdescriptor) override;
    virtual void VariablesFbReset() override;
    virtual void VariablesFbLoadForces(double factor = 1) override;
    virtual void VariablesQbLoadSpeed() override;
    virtual void VariablesQbSetSpeed(double step = 0) override;
    virtual void VariablesFbIncrementMq() override;
    virtual void VariablesQbIncrementPosition(double step) override;

    // INTERFACE to MotionLoadableUVW

    /// 获取 number of DOFs affected by this element (position part)
    virtual int LoadableGet_ndof_x() override { return 7; }

    /// 获取 number of DOFs affected by this element (speed part)
    virtual int LoadableGet_ndof_w() override { return 6; }

    /// Gets all the DOFs packed in a single vector (position part)
    virtual void LoadableGetStateBlock_x(int block_offset, MotionState& mD) override;

    /// Gets all the DOFs packed in a single vector (speed part)
    virtual void LoadableGetStateBlock_w(int block_offset, MotionStateDelta& mD) override;

    /// Increment all DOFs using a delta.
    virtual void LoadableStateIncrement(const unsigned int off_x,
                                        MotionState& x_new,
                                        const MotionState& x,
                                        const unsigned int off_v,
                                        const MotionStateDelta& Dv) override;

    /// Number of coordinates in the interpolated field, ex=3 for a
    /// tetrahedron 有限元 or a cable, etc. Here is 6: xyz displ + xyz rots
    virtual int Get_field_ncoords() override { return 6; }

    /// 获取 number of DOFs sub-blocks.
    virtual int GetSubBlocks() override { return 1; }

    /// 获取 offset of the specified sub-block of DOFs in global vector.
    virtual unsigned int GetSubBlockOffset(int nblock) override { return this->NodeGetOffsetW(); }

    /// 获取 size of the specified sub-block of DOFs in global vector.
    virtual unsigned int GetSubBlockSize(int nblock) override { return 6; }

    /// Check if the specified sub-block of DOFs is active.
    virtual bool IsSubBlockActive(int nblock) const override { return true; }

    /// 获取 pointers to the contained MotionVariables, appending to the mvars vector.
    virtual void LoadableGetVariables(std::vector<MotionVariables*>& mvars) override;

    /// Evaluate Q=N'*F, for Q generalized lagrangian load, where N is some type of matrix evaluated at point P(U,V,W)
    /// assumed in absolute coordinates, and F is a load assumed in absolute coordinates. det[J] is unused.
    virtual void ComputeNF(
        const double U,              ///< x coordinate of application point in absolute space
        const double V,              ///< y coordinate of application point in absolute space
        const double W,              ///< z coordinate of application point in absolute space
        MotionVectorDynamic<>& Qi,       ///< Return result of N'*F  here, maybe with offset block_offset
        double& detJ,                ///< Return det[J] here
        const MotionVectorDynamic<>& F,  ///< Input F vector, size is 6, it is {Force,Torque} both in absolute coords.
        MotionVectorDynamic<>* state_x,  ///< if != 0, update state (pos. part) to this, then evaluate Q
        MotionVectorDynamic<>* state_w   ///< if != 0, update state (speed part) to this, then evaluate Q
        ) override;

    /// This is not needed because not used in quadrature.
    virtual double GetDensity() override { return 1; }

    // SERIALIZATION

    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  private:
    MotionVariablesBodyOwnMass variables;  ///< 3D node variables, with x,y,z displ. and 3D rot.
    MotionFrame<> X0;                      ///< reference frame
    MotionVector<> Force;                  ///< applied force
    MotionVector<> Torque;                 ///< applied torque
};

/// @} fea_nodes

}  // end namespace fea
}  // end namespace motion

#endif
