#ifndef MOTION_NODEFEAXYZDD_H
#define MOTION_NODEFEAXYZDD_H

#include "motion/solver/VariablesGenericDiagonalMass.h"
#include "motion/fea/NodeFEAxyzD.h"

namespace motion {
namespace fea {

/// @addtogroup fea_nodes
/// @{

/// Class for a generic 3D 有限元 node, with x,y,z displacement and 2 position vector derivatives.
/// Depending on the specific type of ANCF element, these derivative vectors can be gradients of the position vector in
/// two different directions or else a gradient and a curvature.
class MotionApi MotionNodeFEAxyzDD : public MotionNodeFEAxyzD {
  public:
    MotionNodeFEAxyzDD(MotionVector<> initial_pos = VNULL, MotionVector<> initial_dir = VECT_X, MotionVector<> initial_curv = VNULL);
    MotionNodeFEAxyzDD(const MotionNodeFEAxyzDD& other);
    ~MotionNodeFEAxyzDD();

    MotionNodeFEAxyzDD& operator=(const MotionNodeFEAxyzDD& other);

    /// 设置 2nd derivative vector.
    void SetDD(const MotionVector<>& d) { DD = d; }
    /// 获取 2nd derivative vector.
    const MotionVector<>& GetDD() const { return DD; }

    /// 设置 speed of the 2nd derivative vector.
    void SetDD_dt(const MotionVector<>& dt) { DD_dt = dt; }
    /// 获取 speed of the 2nd derivative vector.
    const MotionVector<>& GetDD_dt() const { return DD_dt; }

    /// 设置 acceleration of the 2nd derivative vector.
    void SetDD_dtdt(const MotionVector<>& dtt) { DD_dtdt = dtt; }
    /// 获取  acceleration of the 2nd derivative vector.
    const MotionVector<>& GetDD_dtdt() const { return DD_dtdt; }

    MotionVariables& Variables_DD() { return *variables_DD; }

    /// Reset to no speed and acceleration.
    virtual void SetNoSpeedNoAcceleration() override;

    /// Get mass of the node (for DD variables).
    MotionVectorDynamic<>& GetMassDiagonalDD() { return variables_DD->GetMassDiagonal(); }

    /// Fix/release this node.
    /// If fixed, its state variables are not changed by the 求解器.
    virtual void SetFixed(bool fixed) override;

    /// Return true if the node is fixed (i.e., its state variables are not changed by the 求解器).
    virtual bool IsFixed() const override;

    /// Fix/release the 2nd derivative vector states.
    /// If fixed, these states are not changed by the 求解器. Note that releasing the 3rd derivative vector forces the
    /// first derivative vector to also be released.
    void SetFixedDD(bool fixed);

    /// Return true if the 2nd derivative vector states are fixed.
    bool IsFixedDD() const;

    /// 获取 number of degrees of freedom.
    virtual int GetNdofX() const override { return 9; }

    /// 获取 number of degrees of freedom, derivative.
    virtual int GetNdofW() const override { return 9; }

    /// 获取 actual number of active degrees of freedom.
    virtual int GetNdofX_active() const override { return m_dof_actual; }

    /// 获取 actual number of active degrees of freedom, derivative.
    virtual int GetNdofW_active() const override { return m_dof_actual; }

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

    // INTERFACE to MotionLoadable

    /// 获取 number of DOFs affected by this element (position part).
    virtual int LoadableGet_ndof_x() override { return m_dof_actual; }

    /// 获取 number of DOFs affected by this element (speed part).
    virtual int LoadableGet_ndof_w() override { return m_dof_actual; }

    /// Gets all the DOFs packed in a single vector (position part).
    virtual void LoadableGetStateBlock_x(int block_offset, MotionState& S) override;

    /// Gets all the DOFs packed in a single vector (speed part).
    virtual void LoadableGetStateBlock_w(int block_offset, MotionStateDelta& S) override;

    /// Increment all DOFs using a delta.
    virtual void LoadableStateIncrement(const unsigned int off_x,
                                        MotionState& x_new,
                                        const MotionState& x,
                                        const unsigned int off_v,
                                        const MotionStateDelta& Dv) override;

    /// Number of coordinates in the interpolated field.
    virtual int Get_field_ncoords() override { return m_dof_actual; }

    /// 获取 size of the i-th sub-block of DOFs in global vector.
    virtual unsigned int GetSubBlockSize(int nblock) override { return m_dof_actual; }

    /// 获取 pointers to the contained MotionVariables, appending to the mvars vector.
    virtual void LoadableGetVariables(std::vector<MotionVariables*>& vars) override;

    /// Evaluate Q = N'*F, for Q generalized lagrangian load, where N is some type of matrix evaluated at point P(U,V,W)
    /// assumed in absolute coordinates, and F is a load assumed in absolute coordinates. Here, det[J] is unused.
    virtual void ComputeNF(
        const double U,              ///< x coordinate of application point in absolute space
        const double V,              ///< y coordinate of application point in absolute space
        const double W,              ///< z coordinate of application point in absolute space
        MotionVectorDynamic<>& Qi,       ///< Return result of N'*F  here, maybe with offset block_offset
        double& detJ,                ///< Return det[J] here
        const MotionVectorDynamic<>& F,  ///< Input F vector, containing Force xyz in absolute coords and a 'pseudo' torque.
        MotionVectorDynamic<>* state_x,  ///< if != 0, update state (pos. part) to this, then evaluate Q
        MotionVectorDynamic<>* state_w   ///< if != 0, update state (speed part) to this, then evaluate Q
        ) override;

    // SERIALIZATION

    virtual void ArchiveOUT(MotionArchiveOut& archive) override;
    virtual void ArchiveIN(MotionArchiveIn& archive) override;

  protected:
    /// Initial setup. Set number of degrees of freedom for this node.
    virtual void SetupInitial(MotionSystem* system) override;

  private:
    MotionVariablesGenericDiagonalMass* variables_DD;  ///< 2nd derivative vector
    MotionVector<> DD;
    MotionVector<> DD_dt;
    MotionVector<> DD_dtdt;
};

/// @} fea_nodes

}  // end namespace fea
}  // end namespace motion

#endif
