#ifndef MOTION_LINKDIRFRAME_H
#define MOTION_LINKDIRFRAME_H

#include "motion/physics/BodyFrame.h"
#include "motion/physics/LinkBase.h"
#include "motion/solver/ConstraintTwoGeneric.h"
#include "motion/fea/NodeFEAxyzD.h"

namespace motion {

class MotionIndexedNodes;  // forward ref

namespace fea {

/// @addtogroup fea_constraints
/// @{

/// 类： creating a constraint between the direction of a FEA node of MotionNodeFEAxyzD class, and a MotionBodyFrame
/// (frame). The D direction of the MotionNodeFEAxyzD is enforced to stay parallel to a given direction associated to the
/// MotionBodyFrame.
class MotionApi MotionLinkDirFrame : public MotionLinkBase {
  private:
    MotionVector<> m_react;

    // used as an interface to the 求解器.
    MotionConstraintTwoGeneric constraint1;
    MotionConstraintTwoGeneric constraint2;

    std::shared_ptr<fea::MotionNodeFEAxyzD> m_node;
    std::shared_ptr<MotionBodyFrame> m_body;

    // Coordinate system, attached to the body, whose X direction is
    // constrained to remain parallel to the node's D direction.
    MotionCoordsys<> m_csys;

  public:
    MotionLinkDirFrame();
    MotionLinkDirFrame(const MotionLinkDirFrame& other);
    ~MotionLinkDirFrame() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkDirFrame* Clone() const override { return new MotionLinkDirFrame(*this); }

    /// 获取 number of scalar variables affected by constraints in this link.
    virtual int GetNumCoords() override { return 3 + 4; }

    /// Number of scalar constraints.
    virtual int GetDOC_c() override { return 2; }

    /// 获取 reaction torque on the body, expressed in the link coordinate system.
    virtual MotionVector<> Get_react_torque() override { return GetReactionOnBody(); }

    // Get constraint violations
    virtual MotionVectorDynamic<> GetConstraintViolation() const override;

    //
    // STATE FUNCTIONS
    //

    virtual void IntStateGatherReactions(const unsigned int off_L, MotionVectorDynamic<>& L) override;
    virtual void IntStateScatterReactions(const unsigned int off_L, const MotionVectorDynamic<>& L) override;
    virtual void IntLoadResidual_CqL(const unsigned int off_L,
                                     MotionVectorDynamic<>& R,
                                     const MotionVectorDynamic<>& L,
                                     const double c) override;
    virtual void IntLoadConstraint_C(const unsigned int off,
                                     MotionVectorDynamic<>& Qc,
                                     const double c,
                                     bool do_clamp,
                                     double recovery_clamp) override;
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

    // Override/implement system functions of MotionPhysicsItem
    // (to assemble/manage data for system 求解器)

    virtual void InjectConstraints(MotionSystemDescriptor& mdescriptor) override;
    virtual void ConstraintsBiReset() override;
    virtual void ConstraintsBiLoad_C(double factor = 1., double recovery_clamp = 0.1, bool do_clamp = false) override;
    virtual void ConstraintsBiLoad_Ct(double factor = 1.) override;
    virtual void ConstraintsLoadJacobians() override;
    virtual void ConstraintsFetch_react(double factor = 1.) override;

    // Other functions

    // 获取 link coordinate system, expressed in the absolute frame.
    virtual MotionCoordsys<> GetLinkAbsoluteCoords() override;

    /// Initialize this constraint, given the node and body frame to join.
    /// The constrained direction is the actual direction of the node (unless
    /// otherwise defined, using the optional 'dir' parameter).
    /// Note: the node and body must belong to the same MotionSystem.
    virtual int Initialize(std::shared_ptr<MotionNodeFEAxyzD> node,  ///< xyzD node to join (with the direction)
                           std::shared_ptr<MotionBodyFrame> body,    ///< body (frame) to join
                           MotionVector<>* dir = nullptr             ///< direction in absolute coordinates
                           );

    /// 获取 connected xyzD node (point).
    virtual std::shared_ptr<MotionNodeFEAxyzD> GetConstrainedNode() { return m_node; }

    /// 获取 connected body (frame).
    virtual std::shared_ptr<MotionBodyFrame> GetConstrainedBodyFrame() { return m_body; }

    /// 获取 constrained direction, expressed in the reference coordinates of the body.
    MotionVector<> GetDirection() const { return m_csys.rot.GetXaxis(); }

    /// 设置 constrained direction, expressed in the reference coordinates of the body.
    /// This function may be called only after initialization.
    void SetDirectionInBodyCoords(const MotionVector<>& dir_loc);

    /// 设置 constrained direction, expressed in absolute coordinates.
    /// This function may be called only after initialization.
    void SetDirectionInAbsoluteCoords(const MotionVector<>& dir_abs);

    /// 获取 reaction torque on the node, expressed in the link coordinate system.
    MotionVector<> GetReactionOnNode() const { return -GetReactionOnBody(); }

    /// 获取 reaction torque on the body, expressed in the link coordinate system.
    MotionVector<> GetReactionOnBody() const;

    //
    // UPDATE FUNCTIONS
    //

    /// Update all auxiliary data of the gear transmission at given time
    virtual void Update(double mytime, bool update_assets = true) override;

    //
    // STREAMING
    //

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

/// @} fea_constraints

}  // end namespace fea
}  // end namespace motion

#endif
