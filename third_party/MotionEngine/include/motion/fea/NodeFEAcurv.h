#ifndef MOTION_NODEFEACURV_H
#define MOTION_NODEFEACURV_H

#include "motion/solver/VariablesGenericDiagonalMass.h"
#include "motion/fea/NodeFEAbase.h"

namespace motion {
namespace fea {

/// @addtogroup fea_nodes
/// @{

/// Generic 有限元 node with 9 degrees of freedom representing curvature.
class MotionApi MotionNodeFEAcurv : public MotionNodeFEAbase {
  public:
    MotionNodeFEAcurv(const MotionVector<>& rxx = VNULL,  ///< initial value of xx 2nd derivative of position vector
                  const MotionVector<>& ryy = VNULL,  ///< initial value of yy 2nd derivative of position vector
                  const MotionVector<>& rzz = VNULL   ///< initial value of zz 2nd derivative of position vector
                  );
    MotionNodeFEAcurv(const MotionNodeFEAcurv& other);
    ~MotionNodeFEAcurv();

    MotionNodeFEAcurv& operator=(const MotionNodeFEAcurv& other);

    /// 设置 xx 2nd derivative of position vector.
    void SetCurvatureXX(const MotionVector<>& rxx) { m_rxx = rxx; }
    /// 获取 xx 2nd derivative of position vector.
    const MotionVector<>& GetCurvatureXX() const { return m_rxx; }

    /// 设置 yy 2nd derivative of position vector.
    void SetCurvatureYY(const MotionVector<>& ryy) { m_ryy = ryy; }
    /// 获取 yy 2nd derivative of position vector.
    const MotionVector<>& GetCurvatureYY() const { return m_ryy; }

    /// 设置 zz 2nd derivative of position vector.
    void SetCurvatureZZ(const MotionVector<>& rzz) { m_rzz = rzz; }
    /// 获取 zz 2nd derivative of position vector.
    const MotionVector<>& GetCurvatureZZ() const { return m_rzz; }

    /// 设置 time derivative of the xx 2nd derivative of position vector.
    void SetCurvatureXX_dt(const MotionVector<>& rxx_dt) { m_rxx_dt = rxx_dt; }
    /// 获取 time derivative of the xx 2nd derivative of position vector.
    const MotionVector<>& GetCurvatureXX_dt() const { return m_rxx_dt; }

    /// 设置 time derivative of the yy 2nd derivative of position vector.
    void SetCurvatureYY_dt(const MotionVector<>& ryy_dt) { m_ryy_dt = ryy_dt; }
    /// 获取 time derivative of the yy 2nd derivative of position vector.
    const MotionVector<>& GetCurvatureYY_dt() const { return m_ryy_dt; }

    /// 设置 time derivative of the zz 2nd derivative of position vector.
    void SetCurvatureZZ_dt(const MotionVector<>& rzz_dt) { m_rzz_dt = rzz_dt; }
    /// 获取 time derivative of the zz 2nd derivative of position vector.
    const MotionVector<>& GetCurvatureZZ_dt() const { return m_rzz_dt; }

    /// Get mass of the node.
    //// TODO  is this even meaningful/needed for this type of node?
    MotionVectorDynamic<>& GetMassDiagonal() { return m_variables->GetMassDiagonal(); }

    /// Set mass of the node.
    //// TODO  is this even meaningful/needed for this type of node?
    void SetMass(double mass) { m_variables->GetMassDiagonal().setConstant(mass); }

    MotionVariables& Variables() { return *m_variables; }

    /// Reset the 2nd derivatives of position vector and their time derivatives.
    virtual void Relax() override;

    /// Reset to no speed and acceleration.
    virtual void SetNoSpeedNoAcceleration() override;

    /// Fix/release this node.
    /// If fixed, its state variables are not changed by the 求解器.
    virtual void SetFixed(bool fixed) override;

    /// Return true if the node is fixed (i.e., its state variables are not changed by the 求解器).
    virtual bool IsFixed() const override;

    /// 获取 number of degrees of freedom.
    virtual int GetNdofX() const override { return 9; }

    /// 获取 number of degrees of freedom, derivative.
    virtual int GetNdofW() const override { return 9; }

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

    // SERIALIZATION

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  private:
    MotionVariablesGenericDiagonalMass* m_variables;

    MotionVector<> m_rxx;
    MotionVector<> m_ryy;
    MotionVector<> m_rzz;

    MotionVector<> m_rxx_dt;
    MotionVector<> m_ryy_dt;
    MotionVector<> m_rzz_dt;

    //// TODO do we really need these?
    MotionVector<> m_rxx_dtdt;
    MotionVector<> m_ryy_dtdt;
    MotionVector<> m_rzz_dtdt;
};

/// @} fea_nodes

}  // end namespace fea
}  // end namespace motion

#endif
