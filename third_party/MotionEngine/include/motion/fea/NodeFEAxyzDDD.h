#ifndef MOTION_NODEFEAXYZDDD_H
#define MOTION_NODEFEAXYZDDD_H

#include "motion/solver/VariablesGenericDiagonalMass.h"
#include "motion/fea/NodeFEAxyzDD.h"

namespace motion {
namespace fea {

/// @addtogroup fea_nodes
/// @{

/// Class for a generic 3D 有限元 node, with x,y,z displacement, and 3 position vector derivatives.
/// For a Fully Parameterized ANCF element:
///   - The variable D represents the position vector gradient with respect to the 1st element coordinate line.
///   - The variable DD represents the position vector gradient with respect to the 2nd element coordinate line.
///   - The variable DDD represents the position vector gradient with respect to the 3rd element coordinate line.
/// Other ANCF elements may use these derivative vectors differently.
class MotionApi MotionNodeFEAxyzDDD : public MotionNodeFEAxyzDD {
  public:
    MotionNodeFEAxyzDDD(MotionVector<> initial_pos = VNULL,
                    MotionVector<> initial_dir_u = VECT_X,
                    MotionVector<> initial_dir_v = VECT_Y,
                    MotionVector<> initial_dir_w = VECT_Z);
    MotionNodeFEAxyzDDD(const MotionNodeFEAxyzDDD& other);
    ~MotionNodeFEAxyzDDD();

    MotionNodeFEAxyzDDD& operator=(const MotionNodeFEAxyzDDD& other);

    /// 设置 3rd derivative vector.
    void SetDDD(const MotionVector<>& d) { DDD = d; }
    /// 获取 3rd derivative vector.
    const MotionVector<>& GetDDD() const { return DDD; }

    /// 设置 speed of the 3rd derivative vector.
    void SetDDD_dt(const MotionVector<>& dt) { DDD_dt = dt; }
    /// 获取 speed of the 3rd derivative vector.
    const MotionVector<>& GetDDD_dt() const { return DDD_dt; }

    /// 设置 acceleration of the 3rd derivative vector.
    void SetDDD_dtdt(const MotionVector<>& dtt) { DDD_dtdt = dtt; }
    /// 获取  acceleration of the 3rd derivative vector.
    const MotionVector<>& GetDDD_dtdt() const { return DDD_dtdt; }

    MotionVariables& Variables_DDD() { return *variables_DDD; }

    /// Reset to no speed and acceleration.
    virtual void SetNoSpeedNoAcceleration() override;

    /// Get mass of the node (for DDD variables).
    MotionVectorDynamic<>& GetMassDiagonalDDD() { return variables_DDD->GetMassDiagonal(); }

    /// Fix/release this node.
    /// If fixed, its state variables are not changed by the 求解器.
    virtual void SetFixed(bool fixed) override;

    /// Return true if the node is fixed (i.e., its state variables are not changed by the 求解器).
    virtual bool IsFixed() const override;

    /// Fix/release the 3rd derivative vector states.
    /// If fixed, these states are not changed by the 求解器. Note that releasing the 3rd derivative vector forces the
    /// first 2 derivatives vector to also be released.
    void SetFixedDDD(bool fixed);

    /// Return true if the 3rd derivative vector states are fixed.
    bool IsFixedDDD() const;

    /// 获取 number of degrees of freedom.
    virtual int GetNdofX() const override { return 12; }

    /// 获取 number of degrees of freedom, derivative.
    virtual int GetNdofW() const override { return 12; }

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
    MotionVariablesGenericDiagonalMass* variables_DDD;  ///< 3rd derivative vector
    MotionVector<> DDD;
    MotionVector<> DDD_dt;
    MotionVector<> DDD_dtdt;
};

/// @} fea_nodes

}  // end namespace fea
}  // end namespace motion

#endif
