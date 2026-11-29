#ifndef MOTION_LINKPOINTPOINT_H
#define MOTION_LINKPOINTPOINT_H

#include "motion/physics/LinkBase.h"
#include "motion/solver/ConstraintTwoGeneric.h"
#include "motion/fea/NodeFEAxyz.h"

namespace motion {

class MotionIndexedNodes;  // forward ref

namespace fea {

/// @addtogroup fea_constraints
/// @{

/// 类： creating a constraint between two xyz FEA nodes (points).
/// The two nodes will be joined, as overlapping. Nodes are 3-DOF points that are used in point-based primitives, such
/// as 有限元s.
class MotionApi MotionLinkPointPoint : public MotionLinkBase {
  private:
    MotionVector<> react;

    // used as an interface to the 求解器.
    MotionConstraintTwoGeneric constraint1;
    MotionConstraintTwoGeneric constraint2;
    MotionConstraintTwoGeneric constraint3;

    std::shared_ptr<fea::MotionNodeFEAxyz> mnodeA;
    std::shared_ptr<fea::MotionNodeFEAxyz> mnodeB;

  public:
    MotionLinkPointPoint();
    MotionLinkPointPoint(const MotionLinkPointPoint& other);
    ~MotionLinkPointPoint() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkPointPoint* Clone() const override { return new MotionLinkPointPoint(*this); }

    /// 获取 number of scalar variables affected by constraints in this link
    virtual int GetNumCoords() override { return 3 + 3; }

    /// Number of scalar constraints
    virtual int GetDOC_c() override { return 3; }

    /// To get reaction force, expressed in link coordinate system:
    virtual MotionVector<> Get_react_force() override { return GetReactionOnNode(); }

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

    virtual MotionCoordsys<> GetLinkAbsoluteCoords() override { return CSYSNORM; }

    /// Use this function after object creation, to initialize it, given
    /// the two nodes join.
    /// The attachment position is the actual position of the node.
    /// Note, mnodes must belong to the same MotionSystem.
    virtual int Initialize(std::shared_ptr<MotionNodeFEAxyz> anodeA,  ///< xyz node (point) to join
                           std::shared_ptr<MotionNodeFEAxyz> anodeB   ///< xyz node (point) to join
                           );

    /// 获取 1st connected xyz node (point)
    std::shared_ptr<fea::MotionNodeFEAxyz> GetConstrainedNodeA() const { return this->mnodeA; }

    /// 获取 2nd connected xyz node (point)
    std::shared_ptr<fea::MotionNodeFEAxyz> GetConstrainedNodeB() const { return this->mnodeB; }

    /// 获取 reaction force considered as applied to MotionShaft.
    MotionVector<> GetReactionOnNode() const { return -react; }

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
