#ifndef MOTION_LOADCONTACTSURFACEMESH_H
#define MOTION_LOADCONTACTSURFACEMESH_H

#include "motion/physics/LoadsXYZnode.h"
#include "motion/fea/ContactSurfaceMesh.h"

namespace motion {
namespace fea {

/// @addtogroup motion_fea
/// @{

/// 类： applying loads to a contact mesh as a cluster of forces
/// operating on the nodes of the underlying 有限元s.
/// It is useful for doing cosimulation: one can pass this object's vertex & faces
/// to an external software (ex. CFD) that in turn will perform collision detection
/// with its entities, compute forces, send forces back to Motion via this object.
/// Note, this is based on a cluster of  std::vector< std::shared_ptr<MotionLoadXYZnode> >, but
/// the class itself could bypass all methods of MotionLoadXYZnode and directly implement
/// a more efficient LoadIntLoadResidual_F, however this is left in this way for didactical reasons.

class MotionApi MotionLoadContactSurfaceMesh : public MotionLoadBase {
  public:
    MotionLoadContactSurfaceMesh(std::shared_ptr<MotionContactSurfaceMesh> cmesh);

    virtual ~MotionLoadContactSurfaceMesh() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLoadContactSurfaceMesh* Clone() const override { return new MotionLoadContactSurfaceMesh(*this); }

    //
    // FUNCTIONS
    //

    // Functions that can be used
    // for cosimulation  A <----> B

    /// 获取 collision mesh in a pointer-less way, where vertices are given in a vector of xyz points, and triangles
    /// are given as indexes to the three vertexes in that vector (similar to Wavefront OBJ meshes) Note, indexes are
    /// 0-based. These vectors can be later sent to another computing node that computes, say, CFD forces on the mesh.
    void OutputSimpleMesh(
        std::vector<MotionVector<>>& vert_pos,     ///< array of vertexes (absolute xyz positions)
        std::vector<MotionVector<>>& vert_vel,     ///< array of vertexes (absolute xyz velocities, might be useful)
        std::vector<MotionVector<int>>& triangles  ///< array of triangles (indexes to vertexes, ccw)
    );

    /// 设置 forces to the nodes in a pointer-less way, where forces are given as a vector of xyz vectors and indexes
    /// to the referenced vertex, as obtained by OutputSimpleMesh.
    /// NOTE: do not insert/remove nodes from the collision mesh between the OutputSimpleMesh-InputSimpleForces pair!
    void InputSimpleForces(
        const std::vector<MotionVector<>> vert_forces,  ///< array of forces (absolute xyz forces in [N])
        const std::vector<int> vert_ind             ///< array of indexes to vertexes to which forces are applied
    );

    /// 设置 contact mesh (also resets the applied nodes)
    void SetContactMesh(std::shared_ptr<MotionContactSurfaceMesh> mmesh);

    /// 获取 contact mesh
    std::shared_ptr<MotionContactSurfaceMesh> GetContactMesh() const { return contactmesh; }

    /// Access the list of applied forces, so you can add new ones by using push_back(),
    /// remove them, count them, etc.
    /// Note that if you add nodes, these should belong to the referenced mesh.
    std::vector<std::shared_ptr<MotionLoadXYZnode>>& GetForceList() { return forces; }

    //
    // MotionLoadBase interface
    //

    virtual int LoadGet_ndof_x() override;
    virtual int LoadGet_ndof_w() override;
    virtual void LoadGetStateBlock_x(MotionState& mD) override;
    virtual void LoadGetStateBlock_w(MotionStateDelta& mD) override;
    virtual void LoadStateIncrement(const MotionState& x, const MotionStateDelta& dw, MotionState& x_new) override;

    // simple.. field is x y z, hardcoded return val:
    virtual int LoadGet_field_ncoords() override { return 3; }

    /// Compute Q, the generalized load.
    virtual void ComputeQ(MotionState* state_x,      ///< state position to evaluate Q
                          MotionStateDelta* state_w  ///< state speed to evaluate Q
                          ) override;

    /// Compute jacobians.
    /// Not needed when forces are constant, btw.
    virtual void ComputeJacobian(MotionState* state_x,       ///< state position to evaluate jacobians
                                 MotionStateDelta* state_w,  ///< state speed to evaluate jacobians
                                 MotionMatrixRef mK,         ///< result dQ/dx
                                 MotionMatrixRef mR,         ///< result dQ/dv
                                 MotionMatrixRef mM          ///< result dQ/da
                                 ) override;

    virtual bool IsStiff() override { return false; }

    virtual void CreateJacobianMatrices() override;
    virtual void LoadIntLoadResidual_F(MotionVectorDynamic<>& R, double c) override;
    virtual void LoadIntLoadResidual_Mv(MotionVectorDynamic<>& R, const MotionVectorDynamic<>& w, double c) override {}
    virtual void InjectKRMmatrices(MotionSystemDescriptor& mdescriptor) override;
    virtual void KRMmatricesLoad(double Kfactor, double Rfactor, double Mfactor) override;

  private:
    std::shared_ptr<MotionContactSurfaceMesh> contactmesh;
    std::vector<std::shared_ptr<MotionLoadXYZnode>> forces;
};

/// @} motion_fea

}  // end namespace fea
}  // end namespace motion

#endif
