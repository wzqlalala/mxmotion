#ifndef MOTION_LINKBEAMIGASLIDER_H
#define MOTION_LINKBEAMIGASLIDER_H

#include "motion/physics/BodyFrame.h"
#include "motion/physics/LinkBase.h"
#include "motion/solver/ConstraintNgeneric.h"

#include "motion/fea/ElementBeamIGA.h"
#include "motion/fea/NodeFEAxyzrot.h"

namespace motion {

class MotionIndexedNodes;  // forward ref

namespace fea {

/// @addtogroup fea_constraints
/// @{

/// 类： allowin an IGA beam to slide inside a 'outlet' represented
/// by the x axis of a coordinate system floating with a MotionBodyFrame.
/// The parameteric coordinate of the point of the spline that correspond
/// to the outlet is automatically updated during the sliding motion.

class MotionApi MotionLinkBeamIGAslider : public MotionLinkBase {
  private:
    MotionVector<> m_react;

    // used as an interface to the 求解器.
    // MotionConstraintNgeneric constraint1;
    MotionConstraintNgeneric constraint2;
    MotionConstraintNgeneric constraint3;

    std::vector<std::shared_ptr<fea::MotionElementBeamIGA>> m_beams;
    std::shared_ptr<MotionBodyFrame> m_body;

    std::vector<std::shared_ptr<MotionNodeFEAxyzrot>> m_nodes;

    int order;
    size_t active_element;
    double tau;

    // Coordinate system, attached to the body, whose origin is
    // constrained to coincide with the node's position.
    MotionCoordsys<> m_csys;

  public:
    MotionLinkBeamIGAslider();
    MotionLinkBeamIGAslider(const MotionLinkBeamIGAslider& other);
    ~MotionLinkBeamIGAslider() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkBeamIGAslider* Clone() const override { return new MotionLinkBeamIGAslider(*this); }

    /// 获取 number of scalar variables affected by constraints in this link
    virtual int GetNumCoords() override { return (int)m_nodes.size() * 3 + 7; }

    /// Number of scalar constraints.
    virtual int GetDOC_c() override { return 2; }

    /// Reaction force on the body, at the attachment point, expressed in the link coordinate frame.
    virtual MotionVector<> Get_react_force() override { return GetReactionOnBody(); }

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

    /// Initialize this constraint, given the node and element(s).
    /// The attachment position is the actual position of the node (unless
    /// otherwise defined, using the optional 'pos' parameter).
    /// Note: the node and body must belong to the same MotionSystem.
    virtual int Initialize(
        std::vector<std::shared_ptr<fea::MotionElementBeamIGA>>& melements,  ///< elements that must slide
        std::shared_ptr<MotionBodyFrame> body,  ///< body (frame) representing the slider outlet
        MotionVector<>* pos = 0                 ///< attachment position in absolute coordinates (X axis is outlet dir)
    );

    /// 获取 connected elements
    std::vector<std::shared_ptr<MotionElementBeamIGA>>& GetConstrainedElements() { return m_beams; }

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
    MotionVector<> GetReactionOnSpline() const { return m_react; }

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

  private:
    virtual void UpdateNodes();
};

/// @} fea_constraints

}  // end namespace fea
}  // end namespace motion

#endif
