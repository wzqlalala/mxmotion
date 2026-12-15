#ifndef MOTION_LINKPOINTFRAME_H
#define MOTION_LINKPOINTFRAME_H

#include "motion/physics/BodyFrame.h"
#include "motion/physics/LinkBase.h"
#include "motion/solver/ConstraintTwoGeneric.h"
#include "motion/fea/NodeFEAxyz.h"

namespace motion {

class MotionIndexedNodes;  // forward ref

namespace fea {

/// @addtogroup fea_constraints
/// @{

/// 类： creating a constraint between an FEA node of MotionNodeFEAxyz type and a MotionBodyFrame (frame) object.
/// The node position is enforced to coincide to a given position associated with the MotionBodyFrame.
class MotionApi MotionLinkPointFrame : public MotionLinkBase {

  private:
    MotionVector<> m_react;

    // used as an interface to the 求解器.
    MotionConstraintTwoGeneric constraint1;
    MotionConstraintTwoGeneric constraint2;
    MotionConstraintTwoGeneric constraint3;

    std::shared_ptr<fea::MotionNodeFEAxyz> m_node;
    std::shared_ptr<MotionBodyFrame> m_body;

    // Coordinate system, attached to the body, whose origin is
    // constrained to coincide with the node's position.
    MotionCoordsys<> m_csys;

  public:
    MotionLinkPointFrame();
    MotionLinkPointFrame(const MotionLinkPointFrame& other);
    ~MotionLinkPointFrame() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkPointFrame* Clone() const override { return new MotionLinkPointFrame(*this); }

    /// 获取 number of scalar variables affected by constraints in this link
    virtual int GetNumCoords() override { return 3 + 7; }

    /// Number of scalar constraints.
    virtual int GetDOC_c() override { return 3; }

    /// Reaction force on the body, at the attachment point, expressed in the link coordinate frame.
    virtual MotionVector<> Get_react_force() override { return GetReactionOnBody(); }

    // Get constraint violations
    virtual MotionVectorDynamic<> GetConstraintViolation() const override;

    //
    // STATE FUNCTIONS
    //

    // (override/implement interfaces for global state vectors, see MotionPhysicsItem for comments.)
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
    virtual void ConstraintsBiLoad_C(double factor = 1, double recovery_clamp = 0.1, bool do_clamp = false) override;
    virtual void ConstraintsBiLoad_Ct(double factor = 1) override;
    virtual void ConstraintsLoadJacobians() override;
    virtual void ConstraintsFetch_react(double factor = 1) override;

    // Other functions

    virtual MotionCoordsys<> GetLinkAbsoluteCoords() override;


    /// Initialize this constraint, given the node and body frame to join.
    /// The attachment position is the actual position of the node (unless
    /// otherwise defined, using the optional 'pos' parameter).
    /// Note: the node and body must belong to the same MotionSystem.
    virtual int Initialize(std::shared_ptr<MotionNodeFEAxyz> node,  ///< xyz node (point) to join
                           std::shared_ptr<MotionBodyFrame> body,   ///< body (frame) to join
                           MotionVector<>* pos = 0                  ///< attachment position in absolute coordinates
                           );

    /// 获取 connected xyz node (point).
    std::shared_ptr<fea::MotionNodeFEAxyz> GetConstrainedNode() { return m_node; }

    /// 获取 connected body (frame).
    std::shared_ptr<MotionBodyFrame> GetConstrainedBodyFrame() { return m_body; }

    /// 获取 attachment position, in the coordinates of the body.
    const MotionVector<>& GetAttachPosition() const { return m_csys.pos; }

    /// 获取 attachment reference, in the coordinates of the body.
    const MotionCoordsys<>& GetAttachReference() const { return m_csys; }

    /// 设置 attachment position, expressed in the coordinates of the body.
    /// This function may be called only after initialization.
    void SetAttachPositionInBodyCoords(const MotionVector<>& pos_loc) { m_csys.pos = pos_loc; }

    /// 设置 attachment position, expressed in absolute coordinates.
    /// This function may be called only after initialization.
    void SetAttachPositionInAbsoluteCoords(const MotionVector<>& pos_abs) {
        m_csys.pos = m_body->TransformPointParentToLocal(pos_abs);
    }

    /// 设置 attachment reference, expressed in the coordinates of the body.
    /// This function may be called only after initialization.
    void SetAttachReferenceInBodyCoords(const MotionCoordsys<>& csys_loc) { m_csys = csys_loc; }

    /// 设置 attachment position, expressed in absolute coordinates.
    /// This function may be called only after initialization.
    void SetAttachReferenceInAbsoluteCoords(const MotionCoordsys<>& csys_abs) {
        m_csys = m_body->coord.TransformParentToLocal(csys_abs);
    }

    /// 获取 reaction force on the node, expressed in the link coordinate system.
    MotionVector<> GetReactionOnNode() const { return m_react; }

    /// 获取 reaction force on the body, at the attachment point, expressed in the link coordinate system.
    MotionVector<> GetReactionOnBody() const { return -m_react; }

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

/// 类： creating a constraint between an FEA node of MotionNodeFEAxyz type and a MotionBodyFrame (frame) object.
/// The node position is constrained to a given coordinate system CSYS that moves with the MotionBodyFrame. The movements of
/// the node respect to X, Y, Z  axes of such CSYS can be costrained or not,  depending on three boolean toggles. By
/// default, XYZ are all constrained and the node follows the center of CSYS,  s it is completely locked to it, but
/// other options are, for example, that you just enable the X constraint (so the node moves on the flat YZ plane) or
/// you just enable XY constraints (so the node moves along the Z direction), etc.
class MotionApi MotionLinkPointFrameGeneric : public MotionLinkBase {
  private:
    MotionVector<> m_react;

	bool c_x;
    bool c_y;
    bool c_z;

    // used as an interface to the 求解器.
    MotionConstraintTwoGeneric constraint1;
    MotionConstraintTwoGeneric constraint2;
    MotionConstraintTwoGeneric constraint3;

    std::shared_ptr<fea::MotionNodeFEAxyz> m_node;
    std::shared_ptr<MotionBodyFrame> m_body;

    // Coordinate system, attached to the body, whose origin is
    // constrained to coincide with the node's position.
    MotionCoordsys<> m_csys;

  public:
    MotionLinkPointFrameGeneric(bool mc_x = true, bool mc_y = true, bool mc_z = true);
    MotionLinkPointFrameGeneric(const MotionLinkPointFrameGeneric& other);
    ~MotionLinkPointFrameGeneric() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkPointFrameGeneric* Clone() const override { return new MotionLinkPointFrameGeneric(*this); }

    /// 获取 number of scalar variables affected by constraints in this link
    virtual int GetNumCoords() override { return 3 + 7; }

    /// Number of scalar constraints.
    virtual int GetDOC_c() override { return ((int)c_x+(int)c_y+(int)c_z); }

    /// Reaction force on the body, at the attachment point, expressed in the link coordinate frame.
    virtual MotionVector<> Get_react_force() override { return GetReactionOnBody(); }

    // Get constraint violations
    virtual MotionVectorDynamic<> GetConstraintViolation() const override;

	bool IsConstrainedX() { return c_x; }
    bool IsConstrainedY() { return c_y; }
    bool IsConstrainedZ() { return c_z; }

	/// Sets which movements (of frame 1 respect to frame 2) are constrained
    void SetConstrainedCoords(bool mc_x, bool mc_y, bool mc_z);

    //
    // STATE FUNCTIONS
    //

    // (override/implement interfaces for global state vectors, see MotionPhysicsItem for comments.)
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
    virtual void ConstraintsBiLoad_C(double factor = 1, double recovery_clamp = 0.1, bool do_clamp = false) override;
    virtual void ConstraintsBiLoad_Ct(double factor = 1) override;
    virtual void ConstraintsLoadJacobians() override;
    virtual void ConstraintsFetch_react(double factor = 1) override;

    // Other functions

    virtual MotionCoordsys<> GetLinkAbsoluteCoords() override;


    /// Initialize this constraint, given the node and body frame to join.
    /// The attachment position is the actual position of the node (unless
    /// otherwise defined, using the optional 'pos' parameter).
    /// Note: the node and body must belong to the same MotionSystem.
    virtual int Initialize(std::shared_ptr<MotionNodeFEAxyz> node,  ///< xyz node (point) to join
                           std::shared_ptr<MotionBodyFrame> body,   ///< body (frame) to join
                           MotionVector<>* pos = 0                  ///< attachment position in absolute coordinates
                           );

    /// Initialize this constraint, given the node and body frame to join.
    /// The constraint frame is a coordinate system passed with the csys parameter,
	/// where csys is expressed in absolute coordinates
    virtual int Initialize(std::shared_ptr<MotionNodeFEAxyz> node,  ///< xyz node (point) to join
                           std::shared_ptr<MotionBodyFrame> body,   ///< body (frame) to join
                           motion::MotionCoordsys<>  csys_abs       ///< attachment position in absolute coordinates
                           );

    /// 获取 connected xyz node (point).
    std::shared_ptr<fea::MotionNodeFEAxyz> GetConstrainedNode() { return m_node; }

    /// 获取 connected body (frame).
    std::shared_ptr<MotionBodyFrame> GetConstrainedBodyFrame() { return m_body; }

    /// 获取 attachment position, in the coordinates of the body.
    const MotionVector<>& GetAttachPosition() const { return m_csys.pos; }

    /// 获取 attachment reference, in the coordinates of the body.
    const MotionCoordsys<>& GetAttachReference() const { return m_csys; }

    /// 设置 attachment position, expressed in the coordinates of the body.
    /// This function may be called only after initialization.
    void SetAttachPositionInBodyCoords(const MotionVector<>& pos_loc) { m_csys.pos = pos_loc; }

    /// 设置 attachment position, expressed in absolute coordinates.
    /// This function may be called only after initialization.
    void SetAttachPositionInAbsoluteCoords(const MotionVector<>& pos_abs) {
        m_csys.pos = m_body->TransformPointParentToLocal(pos_abs);
    }

    /// 设置 attachment reference, expressed in the coordinates of the body.
    /// This function may be called only after initialization.
    void SetAttachReferenceInBodyCoords(const MotionCoordsys<>& csys_loc) { m_csys = csys_loc; }

    /// 设置 attachment position, expressed in absolute coordinates.
    /// This function may be called only after initialization.
    void SetAttachReferenceInAbsoluteCoords(const MotionCoordsys<>& csys_abs) {
        m_csys = m_body->coord.TransformParentToLocal(csys_abs);
    }

    /// 获取 reaction force on the node, expressed in the link coordinate system.
    MotionVector<> GetReactionOnNode() const { return m_react; }

    /// 获取 reaction force on the body, at the attachment point, expressed in the link coordinate system.
    MotionVector<> GetReactionOnBody() const { return -m_react; }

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
