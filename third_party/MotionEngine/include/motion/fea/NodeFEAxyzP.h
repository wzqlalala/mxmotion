#ifndef MOTION_NODEFEAXYZP_H
#define MOTION_NODEFEAXYZP_H

#include "motion/solver/VariablesGeneric.h"
#include "motion/fea/NodeFEAbase.h"

namespace motion {
namespace fea {

/// @addtogroup fea_nodes
/// @{

/// Class for a generic 有限元 node in 3D space, with scalar field P.
/// This can be used for typical Poisson-type problems (ex. thermal, if the
/// scalar field is temperature T, or electrostatics if the scalar field is
/// electric potential V)
class MotionApi MotionNodeFEAxyzP : public MotionNodeFEAbase {
  public:
    MotionNodeFEAxyzP(MotionVector<> initial_pos = VNULL);
    MotionNodeFEAxyzP(const MotionNodeFEAxyzP& other);
    ~MotionNodeFEAxyzP() {}

    MotionNodeFEAxyzP& operator=(const MotionNodeFEAxyzP& other);

    virtual MotionVariables& Variables() { return variables; }

    virtual void Relax() override;

    /// Reset to no speed and acceleration.
    virtual void SetNoSpeedNoAcceleration() override { P_dt = 0; }

    /// Fix/release this node.
    /// If fixed, its state variables are not changed by the 求解器.
    virtual void SetFixed(bool fixed) override;

    /// Return true if the node is fixed (i.e., its state variables are not changed by the 求解器).
    virtual bool IsFixed() const override;

    /// Position of the node - in absolute csys.
    const MotionVector<>& GetPos() const { return pos; }
    /// Position of the node - in absolute csys.
    void SetPos(const MotionVector<>& mpos) { pos = mpos; }

    /// 设置 scalar field at node.
    void SetP(double mp) { P = mp; }
    /// 获取 scalar field at node.
    double GetP() const { return P; }

    /// 设置 scalar field time derivative at node.
    void SetP_dt(double mp) { P_dt = mp; }
    /// 获取 scalar field time derivative at node.
    double GetP_dt() const { return P_dt; }

    /// 设置 applied term (right hand term in Poisson formulations).
    void SetF(double mf) { F = mf; }
    /// 获取 applied term (right hand term in Poisson formulations).
    double GetF() const { return F; }

    /// Get mass of the node. Not meaningful except for transients.
    /// Meaning of 'mass' changes depending on the problem type.
    double GetMass() { return variables.GetMass()(0); }
    /// Set mass of the node.  Not meaningful except for transients.
    /// Meaning of 'mass' changes depending on the problem type.
    void SetMass(double mm) { variables.GetMass()(0) = mm; }

    /// 获取 number of degrees of freedom
    virtual int GetNdofX() const override { return 1; }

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

    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  private:
    MotionVariablesGeneric variables;  /// 求解器 proxy: variable with scalar field P
    double P;                      ///< field
    double P_dt;                   ///< field derivative, if needed
    double F;                      ///< applied term
    MotionVector<> pos;
};

/// @} fea_nodes

}  // end namespace fea
}  // end namespace motion

#endif
