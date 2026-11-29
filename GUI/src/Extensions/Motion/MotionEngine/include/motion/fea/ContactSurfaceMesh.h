#ifndef MOTION_CONTACTSURFACEMESH_H
#define MOTION_CONTACTSURFACEMESH_H

#include "motion/fea/ContactSurface.h"
#include "motion/fea/NodeFEAxyz.h"
#include "motion/fea/NodeFEAxyzrot.h"
#include "motion/collision/CollisionModel.h"
#include "motion/collision/CollisionUtils.h"
#include "motion/physics/LoaderUV.h"

namespace motion {
namespace fea {

/// @addtogroup fea_contact
/// @{

/// Contact element of triangular type.
/// This can be used to 'tessellate' the surface of FEA meshes for collision purposes.
class MotionApi MotionContactTriangleXYZ : public MotionContactable_3vars<3, 3, 3>, public MotionLoadableUV {
  public:
    MotionContactTriangleXYZ();
    MotionContactTriangleXYZ(std::shared_ptr<MotionNodeFEAxyz> n1,
                         std::shared_ptr<MotionNodeFEAxyz> n2,
                         std::shared_ptr<MotionNodeFEAxyz> n3,
                         MotionContactSurface* acontainer = 0);

    virtual ~MotionContactTriangleXYZ() { delete collision_model; }

    collision::MotionCollisionModel* GetCollisionModel() { return collision_model; }

    /// Access the FEA node to whom this is a proxy as triangle vertex
    std::shared_ptr<MotionNodeFEAxyz> GetNode1() const { return mnode1; }
    /// Access the FEA node to whom this is a proxy as triangle vertex
    std::shared_ptr<MotionNodeFEAxyz> GetNode2() const { return mnode2; }
    /// Access the FEA node to whom this is a proxy as triangle vertex
    std::shared_ptr<MotionNodeFEAxyz> GetNode3() const { return mnode3; }

    /// 设置 FEA node to whom this is a proxy
    void SetNode1(std::shared_ptr<MotionNodeFEAxyz> mn) { mnode1 = mn; }
    /// 设置 FEA node to whom this is a proxy
    void SetNode2(std::shared_ptr<MotionNodeFEAxyz> mn) { mnode2 = mn; }
    /// 设置 FEA node to whom this is a proxy
    void SetNode3(std::shared_ptr<MotionNodeFEAxyz> mn) { mnode3 = mn; }

    /// 获取 contact surface container
    MotionContactSurface* GetContactSurface() const { return container; }
    /// 设置 contact surface container
    void SetContactSurface(MotionContactSurface* mc) { container = mc; }

    // INTERFACE TO MotionContactable

    virtual MotionContactable::eMotionContactableType GetContactableType() const override { return CONTACTABLE_333; }

    /// Access variables for node 1
    virtual MotionVariables* GetVariables1() override { return &mnode1->Variables(); }
    /// Access variables for node 2
    virtual MotionVariables* GetVariables2() override { return &mnode2->Variables(); }
    /// Access variables for node 3
    virtual MotionVariables* GetVariables3() override { return &mnode3->Variables(); }

    /// Tell if the object must be considered in collision detection
    virtual bool IsContactActive() override { return true; }

    /// 获取 number of DOFs affected by this object (position part)
    virtual int ContactableGet_ndof_x() override { return 9; }

    /// 获取 number of DOFs affected by this object (speed part)
    virtual int ContactableGet_ndof_w() override { return 9; }

    /// 获取一个ll the DOFs packed in a single vector (position part)
    virtual void ContactableGetStateBlock_x(MotionState& x) override;

    /// 获取一个ll the DOFs packed in a single vector (speed part)
    virtual void ContactableGetStateBlock_w(MotionStateDelta& w) override;

    /// Increment the provided state of this object by the given state-delta increment.
    /// Compute: x_new = x + dw.
    virtual void ContactableIncrementState(const MotionState& x, const MotionStateDelta& dw, MotionState& x_new) override;

    /// Express the local point in absolute frame, for the given state position.
    virtual MotionVector<> GetContactPoint(const MotionVector<>& loc_point, const MotionState& state_x) override;

    /// 获取 absolute speed of a local point attached to the contactable.
    /// The given point is assumed to be expressed in the local frame of this object.
    /// This function must use the provided states.
    virtual MotionVector<> GetContactPointSpeed(const MotionVector<>& loc_point,
                                            const MotionState& state_x,
                                            const MotionStateDelta& state_w) override;

    /// 获取 absolute speed of point abs_point if attached to the
    /// surface. Easy in this case because there are no rotations..
    virtual MotionVector<> GetContactPointSpeed(const MotionVector<>& abs_point) override;

    /// 返回 coordinate system for the associated collision model.
    /// MotionCollisionModel might call this to get the position of the
    /// contact model (when rigid) and sync it.
    virtual MotionCoordsys<> GetCsysForCollisionModel() override { return MotionCoordsys<>(VNULL, QUNIT); }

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
                                   int offset) override;

    /// Compute the jacobian(s) part(s) for this contactable item. For example,
    /// if the contactable is a MotionBody, this should update the corresponding 1x6 jacobian.
    virtual void ComputeJacobianForContactPart(const MotionVector<>& abs_point,
                                               MotionMatrix33<>& contact_plane,
                                               type_constraint_tuple& jacobian_tuple_N,
                                               type_constraint_tuple& jacobian_tuple_U,
                                               type_constraint_tuple& jacobian_tuple_V,
                                               bool second) override;

    /// Return mass of contactable object.
    virtual double GetContactableMass() override {
        //***TODO***!!!!!!!!!!!!!!!!!!!!
        return 1;
    }

    /// This is only for backward compatibility
    virtual MotionPhysicsItem* GetPhysicsItem() override;

    // INTERFACE TO MotionLoadable

    /// 获取 number of DOFs affected by this element (position part).
    virtual int LoadableGet_ndof_x() override { return 3 * 3; }

    /// 获取 number of DOFs affected by this element (velocity part).
    virtual int LoadableGet_ndof_w() override { return 3 * 3; }

    /// Gets all the DOFs packed in a single vector (position part).
    virtual void LoadableGetStateBlock_x(int block_offset, MotionState& mD) override;

    /// Gets all the DOFs packed in a single vector (velocity part).
    virtual void LoadableGetStateBlock_w(int block_offset, MotionStateDelta& mD) override;

    /// Increment all DOFs using a delta.
    virtual void LoadableStateIncrement(const unsigned int off_x,
                                        MotionState& x_new,
                                        const MotionState& x,
                                        const unsigned int off_v,
                                        const MotionStateDelta& Dv) override;

    /// Number of coordinates in the interpolated field, ex=3 for a
    /// tetrahedron 有限元 or a cable, = 1 for a thermal problem, etc.
    virtual int Get_field_ncoords() override { return 3; }

    /// 获取 number of DOFs sub-blocks.
    virtual int GetSubBlocks() override { return 3; }

    /// 获取 offset of the specified sub-block of DOFs in global vector.
    virtual unsigned int GetSubBlockOffset(int nblock) override;

    /// 获取 size of the specified sub-block of DOFs in global vector.
    virtual unsigned int GetSubBlockSize(int nblock) override { return 3; }

    /// 获取 pointers to the contained MotionVariables, appending to the mvars vector.
    virtual void LoadableGetVariables(std::vector<MotionVariables*>& mvars) override;

    /// Check if the specified sub-block of DOFs is active.
    virtual bool IsSubBlockActive(int nblock) const override;

    /// Evaluate N'*F , where N is some type of shape function
    /// evaluated at U,V coordinates of the surface, each ranging in 0..+1 (as IsTriangleIntegrationNeeded() is true)
    /// F is a load, N'*F is the resulting generalized load
    /// 返回一个lso det[J] with J=[dx/du,..], that might be useful in gauss quadrature.
    virtual void ComputeNF(const double U,              ///< parametric coordinate in surface
                           const double V,              ///< parametric coordinate in surface
                           MotionVectorDynamic<>& Qi,       ///< Return result of Q = N'*F  here
                           double& detJ,                ///< Return det[J] here
                           const MotionVectorDynamic<>& F,  ///< Input F vector, size is =n. field coords.
                           MotionVectorDynamic<>* state_x,  ///< if != 0, update state (pos. part) to this, then evaluate Q
                           MotionVectorDynamic<>* state_w   ///< if != 0, update state (speed part) to this, then evaluate Q
                           ) override;

    /// 获取 normal to the surface at the parametric coordinate U,V.
    /// Each coordinate ranging in -1..+1.
    virtual MotionVector<> ComputeNormal(const double U, const double V) override;

    /// If true, use quadrature over u,v in [0..1] range as triangle volumetric coords
    virtual bool IsTriangleIntegrationNeeded() override { return true; }

  private:
    /// Compute u,v of contact point respect to triangle.
    /// u is node1->node2 direction,
    /// v is node1->node3 direction
    void ComputeUVfromP(const MotionVector<> P, double& u, double& v);

    collision::MotionCollisionModel* collision_model;

    std::shared_ptr<MotionNodeFEAxyz> mnode1;
    std::shared_ptr<MotionNodeFEAxyz> mnode2;
    std::shared_ptr<MotionNodeFEAxyz> mnode3;

    MotionContactSurface* container;
};

// -----------------------------------------------------------------------------

/// Contact element of triangular type - version for triangles where the
/// nodes are of MotionNodeFEAxyzrot type.
/// NOTE! if in future we could have MotionNodeFEAxyzrot inherited from MotionNodeFEAxyz,
/// probably this class would be unnecessary! (Now, it is a bit redundant with MotionContactTriangleXYZ)
/// This can be used to 'tessellate' a generic surface like the
/// outer of tetrahedral meshes
class MotionApi MotionContactTriangleXYZROT : public MotionContactable_3vars<6, 6, 6>, public MotionLoadableUV {
  public:
    MotionContactTriangleXYZROT();
    MotionContactTriangleXYZROT(std::shared_ptr<MotionNodeFEAxyzrot> n1,
                            std::shared_ptr<MotionNodeFEAxyzrot> n2,
                            std::shared_ptr<MotionNodeFEAxyzrot> n3,
                            MotionContactSurface* acontainer = 0);

    virtual ~MotionContactTriangleXYZROT() { delete collision_model; }

    collision::MotionCollisionModel* GetCollisionModel() { return collision_model; }

    // FUNCTIONS

    /// Access the FEA node to whom this is a proxy as triangle vertex
    std::shared_ptr<MotionNodeFEAxyzrot> GetNode1() const { return mnode1; }
    /// Access the FEA node to whom this is a proxy as triangle vertex
    std::shared_ptr<MotionNodeFEAxyzrot> GetNode2() const { return mnode2; }
    /// Access the FEA node to whom this is a proxy as triangle vertex
    std::shared_ptr<MotionNodeFEAxyzrot> GetNode3() const { return mnode3; }

    /// 设置 FEA node to whom this is a proxy
    void SetNode1(std::shared_ptr<MotionNodeFEAxyzrot> mn) { mnode1 = mn; }
    /// 设置 FEA node to whom this is a proxy
    void SetNode2(std::shared_ptr<MotionNodeFEAxyzrot> mn) { mnode2 = mn; }
    /// 设置 FEA node to whom this is a proxy
    void SetNode3(std::shared_ptr<MotionNodeFEAxyzrot> mn) { mnode3 = mn; }

    /// 获取 contact surface container
    MotionContactSurface* GetContactSurface() const { return container; }
    /// 设置 contact surface container
    void SetContactSurface(MotionContactSurface* mc) { container = mc; }

    // INTERFACE TO MotionContactable

    virtual MotionContactable::eMotionContactableType GetContactableType() const override { return CONTACTABLE_666; }

    /// Access variables for node 1
    virtual MotionVariables* GetVariables1() override { return &mnode1->Variables(); }
    /// Access variables for node 2
    virtual MotionVariables* GetVariables2() override { return &mnode2->Variables(); }
    /// Access variables for node 3
    virtual MotionVariables* GetVariables3() override { return &mnode3->Variables(); }

    /// Tell if the object must be considered in collision detection
    virtual bool IsContactActive() override { return true; }

    /// 获取 number of DOFs affected by this object (position part)
    virtual int ContactableGet_ndof_x() override { return 21; }

    /// 获取 number of DOFs affected by this object (speed part)
    virtual int ContactableGet_ndof_w() override { return 18; }

    /// 获取一个ll the DOFs packed in a single vector (position part)
    virtual void ContactableGetStateBlock_x(MotionState& x) override;

    /// 获取一个ll the DOFs packed in a single vector (speed part)
    virtual void ContactableGetStateBlock_w(MotionStateDelta& w) override;

    /// Increment the provided state of this object by the given state-delta increment.
    /// Compute: x_new = x + dw.
    virtual void ContactableIncrementState(const MotionState& x, const MotionStateDelta& dw, MotionState& x_new) override;

    /// Express the local point in absolute frame, for the given state position.
    virtual MotionVector<> GetContactPoint(const MotionVector<>& loc_point, const MotionState& state_x) override;

    /// 获取 absolute speed of a local point attached to the contactable.
    /// The given point is assumed to be expressed in the local frame of this object.
    /// This function must use the provided states.
    virtual MotionVector<> GetContactPointSpeed(const MotionVector<>& loc_point,
                                            const MotionState& state_x,
                                            const MotionStateDelta& state_w) override;

    /// 获取 absolute speed of point abs_point if attached to the
    /// surface. Easy in this case because there are no rotations..
    virtual MotionVector<> GetContactPointSpeed(const MotionVector<>& abs_point) override;

    /// 返回 coordinate system for the associated collision model.
    /// MotionCollisionModel might call this to get the position of the
    /// contact model (when rigid) and sync it.
    virtual MotionCoordsys<> GetCsysForCollisionModel() override { return MotionCoordsys<>(VNULL, QUNIT); }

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
                                   int offset) override;

    /// Compute the jacobian(s) part(s) for this contactable item. For example,
    /// if the contactable is a MotionBody, this should update the corresponding 1x6 jacobian.
    virtual void ComputeJacobianForContactPart(const MotionVector<>& abs_point,
                                               MotionMatrix33<>& contact_plane,
                                               type_constraint_tuple& jacobian_tuple_N,
                                               type_constraint_tuple& jacobian_tuple_U,
                                               type_constraint_tuple& jacobian_tuple_V,
                                               bool second) override;

    /// Return mass of contactable object.
    virtual double GetContactableMass() override {
        //***TODO***!!!!!!!!!!!!!!!!!!!!
        return 1;
    }

    /// This is only for backward compatibility
    virtual MotionPhysicsItem* GetPhysicsItem() override;

    // INTERFACE TO MotionLoadable

    /// 获取 number of DOFs affected by this element (position part).
    virtual int LoadableGet_ndof_x() override { return 3 * 7; }

    /// 获取 number of DOFs affected by this element (velocity part).
    virtual int LoadableGet_ndof_w() override { return 3 * 6; }

    /// Gets all the DOFs packed in a single vector (position part).
    virtual void LoadableGetStateBlock_x(int block_offset, MotionState& mD) override;

    /// Gets all the DOFs packed in a single vector (velocity part).
    virtual void LoadableGetStateBlock_w(int block_offset, MotionStateDelta& mD) override;

    /// Increment all DOFs using a delta.
    virtual void LoadableStateIncrement(const unsigned int off_x,
                                        MotionState& x_new,
                                        const MotionState& x,
                                        const unsigned int off_v,
                                        const MotionStateDelta& Dv) override;

    /// Number of coordinates in the interpolated field, ex=3 for a
    /// tetrahedron 有限元 or a cable, = 1 for a thermal problem, etc.
    virtual int Get_field_ncoords() override { return 6; }

    /// 获取 number of DOFs sub-blocks.
    virtual int GetSubBlocks() override { return 3; }

    /// 获取 offset of the specified sub-block of DOFs in global vector.
    virtual unsigned int GetSubBlockOffset(int nblock) override;

    /// 获取 size of the specified sub-block of DOFs in global vector.
    virtual unsigned int GetSubBlockSize(int nblock) override { return 6; }

    /// Check if the specified sub-block of DOFs is active.
    virtual bool IsSubBlockActive(int nblock) const override;

    /// 获取 pointers to the contained MotionVariables, appending to the mvars vector.
    virtual void LoadableGetVariables(std::vector<MotionVariables*>& mvars) override;

    /// Evaluate N'*F , where N is some type of shape function
    /// evaluated at U,V coordinates of the surface, each ranging in 0..+1 (as IsTriangleIntegrationNeeded() is true)
    /// F is a load, N'*F is the resulting generalized load
    /// 返回一个lso det[J] with J=[dx/du,..], that might be useful in gauss quadrature.
    virtual void ComputeNF(const double U,              ///< parametric coordinate in surface
                           const double V,              ///< parametric coordinate in surface
                           MotionVectorDynamic<>& Qi,       ///< Return result of Q = N'*F  here
                           double& detJ,                ///< Return det[J] here
                           const MotionVectorDynamic<>& F,  ///< Input F vector, size is =n. field coords.
                           MotionVectorDynamic<>* state_x,  ///< if != 0, update state (pos. part) to this, then evaluate Q
                           MotionVectorDynamic<>* state_w   ///< if != 0, update state (speed part) to this, then evaluate Q
                           ) override;

    /// 获取 normal to the surface at the parametric coordinate U,V.
    /// Each coordinate ranging in -1..+1.
    virtual MotionVector<> ComputeNormal(const double U, const double V) override;

    /// If true, use quadrature over u,v in [0..1] range as triangle volumetric coords
    virtual bool IsTriangleIntegrationNeeded() override { return true; }

  private:
    /// Compute u,v of contact point respect to triangle.
    /// u is node1->node2 direction,
    /// v is node1->node3 direction
    void ComputeUVfromP(const MotionVector<> P, double& u, double& v);

    collision::MotionCollisionModel* collision_model;

    std::shared_ptr<MotionNodeFEAxyzrot> mnode1;
    std::shared_ptr<MotionNodeFEAxyzrot> mnode2;
    std::shared_ptr<MotionNodeFEAxyzrot> mnode3;

    MotionContactSurface* container;
};

// -----------------------------------------------------------------------------

/// Class which defines a contact surface for FEA elements, using a mesh of triangles.
/// Differently from MotionContactSurfaceNodeCloud, this also captures the FEAnodes-vs-FEAfaces
/// and FEAedge-vs-FEAedges cases, but it has a higher computational overhead
class MotionApi MotionContactSurfaceMesh : public MotionContactSurface {
  public:
    MotionContactSurfaceMesh(std::shared_ptr<MotionMaterialSurface> material, MotionMesh* mesh = nullptr);

    virtual ~MotionContactSurfaceMesh() {}

    /// Given a FEA mesh (ex a mesh of tetrahedrons) it finds the faces on the outer boundary.
    /// That is, it scans all the 有限元s already added in the parent MotionMesh and adds the faces
    /// that are not shared (ie. the faces on the boundary 'skin').
    /// For shells, the argument 'ccw' indicates whether the face vertices are provided in a counter-clockwise (default)
    /// or clockwise order, this has a reason: shells collisions are oriented and might work only from the "outer" side.
    /// Supported elements that generate boundary skin:
    /// - solids:
    ///     - MotionElementTetrahedron: all solid tetrahedrons
    ///     - MotionElementHexahedron: all solid hexahedrons
    /// - shells:
    ///     - MotionElementShellANCF_3423 ANCF: shells (only one side)
    ///     - MotionElementShellANCF_3443 ANCF: shells (only one side)
    ///     - MotionElementShellANCF_3833 ANCF: shells (only one side)
    ///     - MotionElementShellReissner: Reissner 4-nodes shells (only one side)
    /// - beams:
    ///     - MotionElementCableANCF: ANCF beams (as sphere-swept lines, i.e. sequence of capsules)
    ///     - MotionElementBeamEuler: Euler-Bernoulli beams (as sphere-swept lines, i.e. sequence of capsules)
    /// More will follow in future.
    void AddFacesFromBoundary(double sphere_swept = 0.0,  ///< radius of swept sphere
                              bool ccw = true             ///< indicate clockwise or counterclockwise vertex ordering
    );

    /// As AddFacesFromBoundary, but only for faces containing selected nodes in node_set.
    // void AddFacesFromNodeSet(std::vector<std::shared_ptr<MotionNodeFEAbase> >& node_set); ***TODO***

    /// 获取 list of triangles.
    std::vector<std::shared_ptr<MotionContactTriangleXYZ>>& GetTriangleList() { return vfaces; }

    /// 获取 list of triangles for nodes with rotational dofs.
    std::vector<std::shared_ptr<MotionContactTriangleXYZROT>>& GetTriangleListRot() { return vfaces_rot; }

    /// 获取 number of triangles.
    unsigned int GetNumTriangles() const { return (unsigned int)(vfaces.size() + vfaces_rot.size()); }

    /// 获取 number of vertices.
    unsigned int GetNumVertices() const;

    // Functions to interface this with MotionPhysicsItem container
    virtual void SurfaceSyncCollisionModels() override;
    virtual void SurfaceAddCollisionModelsToSystem(MotionSystem* msys) override;
    virtual void SurfaceRemoveCollisionModelsFromSystem(MotionSystem* msys) override;

  private:
    std::vector<std::shared_ptr<MotionContactTriangleXYZ>> vfaces;         ///< faces that collide
    std::vector<std::shared_ptr<MotionContactTriangleXYZROT>> vfaces_rot;  ///<  faces that collide
};

/// @} fea_contact

}  // end namespace fea
}  // end namespace motion

#endif
