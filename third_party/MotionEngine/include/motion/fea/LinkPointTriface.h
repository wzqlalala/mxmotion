#ifndef MOTION_LINKPOINTTRIFACE_H
#define MOTION_LINKPOINTTRIFACE_H

#include <array>

#include "motion/physics/LinkBase.h"
#include "motion/solver/ConstraintTwoTuplesContactN.h"

#include "motion/fea/NodeFEAxyz.h"
#include "motion/fea/NodeFEAxyzrot.h"

namespace motion {

class MotionIndexedNodes;  // forward ref

namespace fea {

/// @addtogroup fea_constraints
/// @{

/// 工具函数 class for using the MotionLinkPointTriface constraint
class MotionApi MotionTriangleOfXYZnodes : public MotionVariableTupleCarrier_3vars<3, 3, 3> {
  public:
    std::shared_ptr<fea::MotionNodeFEAxyz> mnodeB1;
    std::shared_ptr<fea::MotionNodeFEAxyz> mnodeB2;
    std::shared_ptr<fea::MotionNodeFEAxyz> mnodeB3;

    virtual MotionVariables* GetVariables1() override { return &mnodeB1->Variables(); }
    virtual MotionVariables* GetVariables2() override { return &mnodeB2->Variables(); }
    virtual MotionVariables* GetVariables3() override { return &mnodeB3->Variables(); }
};

/// 类： creating a constraint between a xyz FEA node (point)
/// and a triangular face given by three xyz FEA nodes, with linear
/// shape function (ex. the face of a tetrahedron or a triangular shell)
/// The node can be offset respect to the face.

class MotionApi MotionLinkPointTriface : public MotionLinkBase {
  private:
    MotionVector<> react;

    // used as an interface to the 求解器.
    MotionConstraintTwoTuples<MotionNodeFEAxyz, MotionTriangleOfXYZnodes> constraint1;
    MotionConstraintTwoTuples<MotionNodeFEAxyz, MotionTriangleOfXYZnodes> constraint2;
    MotionConstraintTwoTuples<MotionNodeFEAxyz, MotionTriangleOfXYZnodes> constraint3;

    std::shared_ptr<MotionNodeFEAxyz> mnodeA;
    MotionTriangleOfXYZnodes mtriangle;

    double s2, s3;
    double d;

  public:
    MotionLinkPointTriface();
    MotionLinkPointTriface(const MotionLinkPointTriface& other);
    ~MotionLinkPointTriface() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkPointTriface* Clone() const override { return new MotionLinkPointTriface(*this); }

    /// 获取 number of scalar variables affected by constraints in this link
    virtual int GetNumCoords() override { return 3 + 3 + 3 + 3; }

    /// Number of scalar constraints
    virtual int GetDOC_c() override { return 3; }

    /// To get reaction force, expressed in link coordinate system:
    virtual MotionVector<> Get_react_force() override { return GetReactionOnNode(); }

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

    virtual MotionCoordsys<> GetLinkAbsoluteCoords() override { return MotionCoordsys<>(mnodeA->GetPos()); }

    /// Use this function after object creation, to initialize it, given
    /// the node and the triangle to join.
    /// The attachment position is the actual position of the node.
    /// Note, nodes must belong to the same MotionSystem.
    virtual int Initialize(std::shared_ptr<MotionNodeFEAxyz> anodeA,   ///< xyz node (point) to join
                           std::shared_ptr<MotionNodeFEAxyz> anodeB1,  ///< triangle: corner n.1
                           std::shared_ptr<MotionNodeFEAxyz> anodeB2,  ///< triangle: corner n.2
                           std::shared_ptr<MotionNodeFEAxyz> anodeB3   ///< triangle: corner n.3
    );

    /// 设置 area coordinates to specify where the point A is connected on triangle.
    /// These are 0..1 values, one respect to point B2, the other respect to B3
    /// (the third area coord follows automatically as 1-s2-s3).
    /// The Initialize() function initialize this automatically.
    virtual void SetAreaCoords(const double ms2, const double ms3) {
        s2 = ms2;
        s3 = ms3;
    }

    /// 获取 area coordinates, as set respect to B2 and B3
    ///(the third area coord follows automatically as 1-s2-s3).
    virtual void GetAreaCoords(double& ms2, double& ms3) const {
        ms2 = s2;
        ms3 = s3;
    }

    /// 设置一个n optional offset of point A respect to triangle, along triangle normal.
    /// Note that it is better to avoid large offsets. Better if offset is zero.
    /// The Initialize() function initialize this automatically.
    virtual void SetOffset(const double md) { d = md; }

    /// 获取 imposed offset of point A respect to triangle
    virtual double GetOffset(double md) const { return d; }

    /// 获取 connected xyz node (point)
    std::shared_ptr<fea::MotionNodeFEAxyz> GetConstrainedNodeA() const { return this->mnodeA; }

    /// 获取 connected triangle
    std::array<std::shared_ptr<fea::MotionNodeFEAxyz>, 3> GetConstrainedTriangle() const {
        return std::array<std::shared_ptr<fea::MotionNodeFEAxyz>, 3>{
            {this->mtriangle.mnodeB1, this->mtriangle.mnodeB2, this->mtriangle.mnodeB3}};
    }

    /// 获取 reaction force considered as applied to node A, in abs coords.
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

////////////////////////////////////////////////////////////////////////////////////

// The following classes might be removed if MotionNodeFEAxyzrot were inherited from MotionNodeFEAxys.
// Planned for future

/// 工具函数 class for using the MotionLinkPointTriface constraint
class MotionApi MotionTriangleOfXYZROTnodes : public MotionVariableTupleCarrier_3vars<6, 6, 6> {
  public:
    std::shared_ptr<fea::MotionNodeFEAxyzrot> mnodeB1;
    std::shared_ptr<fea::MotionNodeFEAxyzrot> mnodeB2;
    std::shared_ptr<fea::MotionNodeFEAxyzrot> mnodeB3;

    virtual MotionVariables* GetVariables1() { return &mnodeB1->Variables(); };
    virtual MotionVariables* GetVariables2() { return &mnodeB2->Variables(); };
    virtual MotionVariables* GetVariables3() { return &mnodeB3->Variables(); };
};

/// 类： creating a constraint between a xyz FEA node (point)
/// and a triangular face given by three xyzrot FEA nodes, with linear
/// shape function (ex. the face of a tetrahedron or a triangular shell)
/// The node can be offset respect to the face.
class MotionApi MotionLinkPointTrifaceRot : public MotionLinkBase {
  private:
    MotionVector<> react;

    // used as an interface to the 求解器.
    MotionConstraintTwoTuples<MotionNodeFEAxyz, MotionTriangleOfXYZROTnodes> constraint1;
    MotionConstraintTwoTuples<MotionNodeFEAxyz, MotionTriangleOfXYZROTnodes> constraint2;
    MotionConstraintTwoTuples<MotionNodeFEAxyz, MotionTriangleOfXYZROTnodes> constraint3;

    std::shared_ptr<MotionNodeFEAxyz> mnodeA;
    MotionTriangleOfXYZROTnodes mtriangle;

    double s2, s3;
    double d;

  public:
    MotionLinkPointTrifaceRot();
    MotionLinkPointTrifaceRot(const MotionLinkPointTrifaceRot& other);
    ~MotionLinkPointTrifaceRot() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkPointTrifaceRot* Clone() const override { return new MotionLinkPointTrifaceRot(*this); }

    /// 获取 number of scalar variables affected by constraints in this link
    virtual int GetNumCoords() override { return 3 + 6 + 6 + 6; }

    /// Number of scalar constraints
    virtual int GetDOC_c() override { return 3; }

    /// To get reaction force, expressed in link coordinate system:
    virtual MotionVector<> Get_react_force() override { return GetReactionOnNode(); }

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

    virtual MotionCoordsys<> GetLinkAbsoluteCoords() override { return MotionCoordsys<>(mnodeA->GetPos()); }

    /// Use this function after object creation, to initialize it, given
    /// the node and the triangle to join.
    /// The attachment position is the actual position of the node.
    /// Note, nodes must belong to the same MotionSystem.
    virtual int Initialize(std::shared_ptr<MotionNodeFEAxyz> anodeA,      ///< xyz node (point) to join
                           std::shared_ptr<MotionNodeFEAxyzrot> anodeB1,  ///< triangle: corner n.1
                           std::shared_ptr<MotionNodeFEAxyzrot> anodeB2,  ///< triangle: corner n.2
                           std::shared_ptr<MotionNodeFEAxyzrot> anodeB3   ///< triangle: corner n.3
    );

    /// 设置 area coordinates to specify where the point A is connected on triangle.
    /// These are 0..1 values, one respect to point B2, the other respect to B3
    /// (the third area coord follows automatically as 1-s2-s3).
    /// The Initialize() function initialize this automatically.
    virtual void SetAreaCoords(const double ms2, const double ms3) {
        s2 = ms2;
        s3 = ms3;
    }

    /// 获取 area coordinates, as set respect to B2 and B3
    ///(the third area coord follows automatically as 1-s2-s3).
    virtual void GetAreaCoords(double& ms2, double& ms3) const {
        ms2 = s2;
        ms3 = s3;
    }

    /// 设置一个n optional offset of point A respect to triangle, along triangle normal.
    /// Note that it is better to avoid large offsets. Better if offset is zero.
    /// The Initialize() function initialize this automatically.
    virtual void SetOffset(const double md) { d = md; }

    /// 获取 imposed offset of point A respect to triangle
    virtual double GetOffset(double md) const { return d; }

    /// 获取 connected xyz node (point)
    std::shared_ptr<fea::MotionNodeFEAxyz> GetConstrainedNodeA() const { return this->mnodeA; }

    /// 获取 connected triangle
    std::array<std::shared_ptr<fea::MotionNodeFEAxyzrot>, 3> GetConstrainedTriangle() const {
        return std::array<std::shared_ptr<fea::MotionNodeFEAxyzrot>, 3>{
            {this->mtriangle.mnodeB1, this->mtriangle.mnodeB2, this->mtriangle.mnodeB3}};
    }

    /// 获取 reaction force considered as applied to node A, in abs coords.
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
