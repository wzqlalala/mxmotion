#ifndef MOTION_CONTACTSURFACENODECLOUD_H
#define MOTION_CONTACTSURFACENODECLOUD_H

#include "motion/collision/CollisionModel.h"
#include "motion/fea/ContactSurface.h"
#include "motion/fea/NodeFEAxyz.h"
#include "motion/fea/NodeFEAxyzrot.h"

namespace motion {
namespace fea {

/// @addtogroup fea_contact
/// @{

/// Proxy to FEA nodes, to grant them the features needed for collision detection.
class MotionApi MotionContactNodeXYZ : public MotionContactable_1vars<3> {

  public:
    MotionContactNodeXYZ(MotionNodeFEAxyz* anode = 0, MotionContactSurface* acontainer = 0) {
        mnode = anode;
        container = acontainer;
    }

    //
    // FUNCTIONS
    //

    /// Access the FEA node to whom this is is a proxy
    MotionNodeFEAxyz* GetNode() { return mnode; }
    /// 设置 FEA node to whom this is a proxy
    void SetNode(MotionNodeFEAxyz* mn) { mnode = mn; }

    /// 获取 contact surface container
    MotionContactSurface* GetContactSurface() const { return container; }
    /// 设置 contact surface container
    void GetContactSurface(MotionContactSurface* mc) { container = mc; }

    //
    // INTERFACE TO MotionContactable
    //

	virtual MotionContactable::eMotionContactableType GetContactableType() const override { return CONTACTABLE_3; }

    /// Access variables
    virtual MotionVariables* GetVariables1() override { return &mnode->Variables(); }

    /// Tell if the object must be considered in collision detection
    virtual bool IsContactActive() override { return true; }

    /// 获取 number of DOFs affected by this object (position part)
    virtual int ContactableGet_ndof_x() override { return 3; }

    /// 获取 number of DOFs affected by this object (speed part)
    virtual int ContactableGet_ndof_w() override { return 3; }

    /// 获取一个ll the DOFs packed in a single vector (position part)
    virtual void ContactableGetStateBlock_x(MotionState& x) override { x.segment(0,3) = this->mnode->pos.eigen(); }

    /// 获取一个ll the DOFs packed in a single vector (speed part)
    virtual void ContactableGetStateBlock_w(MotionStateDelta& w) override { w.segment(0,3) = this->mnode->pos_dt.eigen(); }

    /// Increment the provided state of this object by the given state-delta increment.
    /// Compute: x_new = x + dw.
    virtual void ContactableIncrementState(const MotionState& x, const MotionStateDelta& dw, MotionState& x_new) override {
        this->mnode->NodeIntStateIncrement(0, x_new, x, 0, dw);
    }

    /// Express the local point in absolute frame, for the given state position.
    virtual MotionVector<> GetContactPoint(const MotionVector<>& loc_point, const MotionState& state_x) override {
        return state_x.segment(0, 3);
    }

    /// 获取 absolute speed of a local point attached to the contactable.
    /// The given point is assumed to be expressed in the local frame of this object.
    /// This function must use the provided states.
    virtual MotionVector<> GetContactPointSpeed(const MotionVector<>& loc_point,
                                            const MotionState& state_x,
                                            const MotionStateDelta& state_w) override {
        return state_w.segment(0, 3);
    }

    /// 获取 absolute speed of point abs_point if attached to the
    /// surface. Easy in this case because there are no rotations..
    virtual MotionVector<> GetContactPointSpeed(const MotionVector<>& abs_point) override { return this->mnode->pos_dt; }

    /// 返回 coordinate system for the associated collision model.
    /// MotionCollisionModel might call this to get the position of the
    /// contact model (when rigid) and sync it.
    virtual MotionCoordsys<> GetCsysForCollisionModel() override { return MotionCoordsys<>(this->mnode->pos, QNULL); }

    /// Apply the force, expressed in absolute reference, applied in pos, to the
    /// coordinates of the variables. Force for example could come from a penalty model.
    virtual void ContactForceLoadResidual_F(const MotionVector<>& F,
                                            const MotionVector<>& abs_point,
                                            MotionVectorDynamic<>& R) override;

    /// Apply the given force at the given point and load the generalized force array.
    /// The force and its application point are specified in the global frame.
    /// Each object must set the entries in Q corresponding to its variables, starting at the specified offset.
    /// If needed, the object states must be extracted from the provided state position.
    virtual void ContactForceLoadQ(const MotionVector<>& F,
                                   const MotionVector<>& point,
                                   const MotionState& state_x,
                                   MotionVectorDynamic<>& Q,
                                   int offset) override {
        Q.segment(offset, 3) = F.eigen();
    }

    /// Compute the jacobian(s) part(s) for this contactable item. For example,
    /// if the contactable is a MotionBody, this should update the corresponding 1x6 jacobian.
    virtual void ComputeJacobianForContactPart(const MotionVector<>& abs_point,
                                               MotionMatrix33<>& contact_plane,
                                               type_constraint_tuple& jacobian_tuple_N,
                                               type_constraint_tuple& jacobian_tuple_U,
                                               type_constraint_tuple& jacobian_tuple_V,
                                               bool second) override;

    virtual double GetContactableMass() override {
        //***TODO***!!!!!!!!!!!!!!!!!!!!
        return 1;
        // return this->mnode->GetMass(); // no!! could be zero in nodes of non-lumped-masses meshes!
    }

    /// This is only for backward compatibility
    virtual MotionPhysicsItem* GetPhysicsItem() override;

  private:
    MotionNodeFEAxyz* mnode;

    MotionContactSurface* container;
};

/// Proxy to FEA nodes for collisions, with spheres associated to nodes, for point-cloud
/// type of collisions.
class MotionApi MotionContactNodeXYZsphere : public MotionContactNodeXYZ {

  public:
    MotionContactNodeXYZsphere(MotionNodeFEAxyz* anode = 0, MotionContactSurface* acontainer = 0);

    virtual ~MotionContactNodeXYZsphere() { delete collision_model; }

    collision::MotionCollisionModel* GetCollisionModel() { return collision_model; }

  private:
    collision::MotionCollisionModel* collision_model;
};

/// Proxy to FEA nodes with 3 xyz + 3 rot coords, to grant them the features
/// needed for collision detection.
/// **Note: the MotionContactNodeXYZ would be sufficient if MotionNodeFEAxyz were inherited
/// from MotionNodeFEAxyzrot, but this does not happen -hopefully it will be, in future API-, so we need
/// to implement also this MotionContactNodeXYZROT as a proxy to MotionNodeFEAxyzrot, sorry for code redundancy.
class MotionApi MotionContactNodeXYZROT : public MotionContactable_1vars<6> {

  public:
    MotionContactNodeXYZROT(MotionNodeFEAxyzrot* anode = 0, MotionContactSurface* acontainer = 0) {
        mnode = anode;
        container = acontainer;
    }

    //
    // FUNCTIONS
    //

    /// Access the FEA node to whom this is is a proxy
    MotionNodeFEAxyzrot* GetNode() { return mnode; }
    /// 设置 FEA node to whom this is a proxy
    void SetNode(MotionNodeFEAxyzrot* mn) { mnode = mn; }

    /// 获取 contact surface container
    MotionContactSurface* GetContactSurface() const { return container; }
    /// 设置 contact surface container
    void GetContactSurface(MotionContactSurface* mc) { container = mc; }

    //
    // INTERFACE TO MotionContactable
    //

	virtual MotionContactable::eMotionContactableType GetContactableType() const override { return CONTACTABLE_6; }

    /// Access variables
    virtual MotionVariables* GetVariables1() override { return &mnode->Variables(); }

    /// Tell if the object must be considered in collision detection
    virtual bool IsContactActive() override { return true; }

    /// 获取 number of DOFs affected by this object (position part)
    virtual int ContactableGet_ndof_x() override { return 7; }

    /// 获取 number of DOFs affected by this object (speed part)
    virtual int ContactableGet_ndof_w() override { return 6; }

    /// 获取一个ll the DOFs packed in a single vector (position part)
    virtual void ContactableGetStateBlock_x(MotionState& x) override { x.segment(0,3) = this->mnode->GetPos().eigen(); }

    /// 获取一个ll the DOFs packed in a single vector (speed part)
    virtual void ContactableGetStateBlock_w(MotionStateDelta& w) override { w.segment(0,3) = this->mnode->GetPos_dt().eigen(); }

    /// Increment the provided state of this object by the given state-delta increment.
    /// Compute: x_new = x + dw.
    virtual void ContactableIncrementState(const MotionState& x, const MotionStateDelta& dw, MotionState& x_new) override {
        this->mnode->NodeIntStateIncrement(0, x_new, x, 0, dw);  // no need for angular, assuming contact is centered
    }

    /// Express the local point in absolute frame, for the given state position.
    virtual MotionVector<> GetContactPoint(const MotionVector<>& loc_point, const MotionState& state_x) override {
        return state_x.segment(0, 3);
    }

    /// 获取 absolute speed of a local point attached to the contactable.
    /// The given point is assumed to be expressed in the local frame of this object.
    /// This function must use the provided states.
    virtual MotionVector<> GetContactPointSpeed(const MotionVector<>& loc_point,
                                            const MotionState& state_x,
                                            const MotionStateDelta& state_w) override {
        return state_w.segment(0, 3);
    }

    /// 获取 absolute speed of point abs_point if attached to the
    /// surface. Easy in this case because there are no rotations..
    virtual MotionVector<> GetContactPointSpeed(const MotionVector<>& abs_point) override { return this->mnode->GetPos_dt(); }

    /// 返回 coordinate system for the associated collision model.
    /// MotionCollisionModel might call this to get the position of the
    /// contact model (when rigid) and sync it.
    virtual MotionCoordsys<> GetCsysForCollisionModel() override { return this->mnode->GetCoord(); }

    /// Apply the force, expressed in absolute reference, applied in pos, to the
    /// coordinates of the variables. Force for example could come from a penalty model.
    virtual void ContactForceLoadResidual_F(const MotionVector<>& F,
                                            const MotionVector<>& abs_point,
                                            MotionVectorDynamic<>& R) override;

    /// Apply the given force at the given point and load the generalized force array.
    /// The force and its application point are specified in the global frame.
    /// Each object must set the entries in Q corresponding to its variables, starting at the specified offset.
    /// If needed, the object states must be extracted from the provided state position.
    virtual void ContactForceLoadQ(const MotionVector<>& F,
                                   const MotionVector<>& point,
                                   const MotionState& state_x,
                                   MotionVectorDynamic<>& Q,
                                   int offset) override {
        Q.segment(offset, 3) = F.eigen();
    }

    /// Compute the jacobian(s) part(s) for this contactable item. For example,
    /// if the contactable is a MotionBody, this should update the corresponding 1x6 jacobian.
    virtual void ComputeJacobianForContactPart(const MotionVector<>& abs_point,
                                               MotionMatrix33<>& contact_plane,
                                               MotionVariableTupleCarrier_1vars<6>::type_constraint_tuple& jacobian_tuple_N,
                                               MotionVariableTupleCarrier_1vars<6>::type_constraint_tuple& jacobian_tuple_U,
                                               MotionVariableTupleCarrier_1vars<6>::type_constraint_tuple& jacobian_tuple_V,
                                               bool second) override;

    virtual double GetContactableMass() override {
        //***TODO***!!!!!!!!!!!!!!!!!!!!
        return 1;
        // return this->mnode->GetMass(); // no!! could be zero in nodes of non-lumped-masses meshes!
    }

    /// This is only for backward compatibility
    virtual MotionPhysicsItem* GetPhysicsItem() override;

  private:
    MotionNodeFEAxyzrot* mnode;

    MotionContactSurface* container;
};

/// Proxy to FEA nodes for collisions, with spheres associated to nodes, for point-cloud
/// type of collisions.
class MotionApi MotionContactNodeXYZROTsphere : public MotionContactNodeXYZROT {

  public:
    MotionContactNodeXYZROTsphere(MotionNodeFEAxyzrot* anode = 0, MotionContactSurface* acontainer = 0);

    virtual ~MotionContactNodeXYZROTsphere() { delete collision_model; }

    collision::MotionCollisionModel* GetCollisionModel() { return collision_model; }

  private:
    collision::MotionCollisionModel* collision_model;
};

/// Class which defines a contact surface for FEA elements.
/// Only xyz nodes in the FEA model are used as contact items for the collision detection.
/// Might be an efficient option in case of dense tessellations (but misses the node-vs-face and edge-vs-edge cases)
class MotionApi MotionContactSurfaceNodeCloud : public MotionContactSurface {
  public:
    MotionContactSurfaceNodeCloud(std::shared_ptr<MotionMaterialSurface> material, MotionMesh* mesh = nullptr);

    virtual ~MotionContactSurfaceNodeCloud() {}
    /// Add a specific node to this collision cloud.
    void AddNode(std::shared_ptr<MotionNodeFEAxyz> mnode, const double point_radius = 0.001);

    /// Add a specific node to this collision cloud.
    void AddNode(std::shared_ptr<MotionNodeFEAxyzrot> mnode, const double point_radius = 0.001);

    /// Add all nodes of the mesh to this collision cloud.
    void AddAllNodes(const double point_radius = 0.001);

    /// Add nodes of the mesh, belonging to the node_set, to this collision cloud
    void AddFacesFromNodeSet(std::vector<std::shared_ptr<MotionNodeFEAbase> >& node_set, const double point_radius = 0.001);

    /// 获取 list of nodes.
    std::vector<std::shared_ptr<MotionContactNodeXYZsphere>>& GetNodeList() { return vnodes; }

    /// 获取 list of nodes with rotational dofs.
    std::vector<std::shared_ptr<MotionContactNodeXYZROTsphere>>& GetNodeListRot() { return vnodes_rot; }

    /// 获取 number of nodes.
    unsigned int GetNnodes() const { return (unsigned int)vnodes.size(); }

    /// 获取 number of nodes with rotational dofs.
    unsigned int GetNnodesRot() const { return (unsigned int)vnodes_rot.size(); }

    /// Access the n-th node.
    std::shared_ptr<MotionContactNodeXYZsphere> GetNode(unsigned int n) { return vnodes[n]; };

    /// Access the n-th node with rotational dofs.
    std::shared_ptr<MotionContactNodeXYZROTsphere> GetNodeRot(unsigned int n) { return vnodes_rot[n]; };

    // Functions to interface this with MotionPhysicsItem container
    virtual void SurfaceSyncCollisionModels();
    virtual void SurfaceAddCollisionModelsToSystem(MotionSystem* msys);
    virtual void SurfaceRemoveCollisionModelsFromSystem(MotionSystem* msys);

  private:
    std::vector<std::shared_ptr<MotionContactNodeXYZsphere> > vnodes;         //  nodes
    std::vector<std::shared_ptr<MotionContactNodeXYZROTsphere> > vnodes_rot;  //  nodes with rotations
};

/// @} fea_contact

}  // end namespace fea
}  // end namespace motion

#endif
