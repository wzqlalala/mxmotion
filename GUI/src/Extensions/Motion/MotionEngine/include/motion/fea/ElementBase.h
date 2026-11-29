#ifndef MOTION_ELEMENTBASE_H
#define MOTION_ELEMENTBASE_H

#include "motion/physics/Loadable.h"
#include "motion/core/Math.h"
#include "motion/solver/SystemDescriptor.h"
#include "motion/fea/ContinuumMaterial.h"
#include "motion/fea/NodeFEAbase.h"

namespace motion {
namespace fea {

/// @addtogroup fea_elements
/// @{

struct MotionStrainStress3D {
    MotionVectorN<double, 6> strain;
    MotionVectorN<double, 6> stress;
};

/// 基类 for all 有限元s, that can be used in the MotionMesh physics item.
class MotionApi MotionElementBase {
  public:
    MotionElementBase() {}
    virtual ~MotionElementBase() {}

    /// 获取 number of nodes used by this element.
    virtual int GetNnodes() = 0;

    /// 获取 number of coordinates in the field used by the referenced nodes.
    /// This is for example the size (number of rows/columns) of the local stiffness matrix.
    virtual int GetNdofs() = 0;

    /// 获取 actual number of active degrees of freedom.
    /// The default implementation returns the full number of DOFs for this element, but some elements may have nodes
    /// with fixed variables.
    virtual int GetNdofs_active() { return GetNdofs(); }

    /// 获取 number of coordinates from the specified node that are used by this element.
    /// Note that this may be different from the value returned by GetNodeN(n)->GetNdofW().
    virtual int GetNodeNdofs(int n) = 0;

    /// 获取 actual number of active coordinates from the specified node that are used by this element.
    /// The default implementation returns the full number of DOFs for this element, but some elements may have nodes
    /// with fixed variables.
    virtual int GetNodeNdofs_active(int n) { return GetNodeNdofs(n); }

    /// Access the nth node.
    virtual std::shared_ptr<MotionNodeFEAbase> GetNodeN(int n) = 0;

    // FEM functions

    /// Fill the D vector with the current field values at the nodes of the element, with proper ordering.
    /// If the D vector size is not this->GetNdofs(), it will be resized.
    /// For corotational elements, field is assumed in local reference!
    virtual void GetStateBlock(MotionVectorDynamic<>& mD) = 0;

    /// Calculate the mass matrix, expressed in global reference.
    virtual void ComputeMmatrixGlobal(MotionMatrixRef M) = 0;

    /// Compute element's nodal masses.
    virtual void ComputeNodalMass() {}

    /// Set H as the stiffness matrix K, scaled  by Kfactor. Optionally, also
    /// superimposes global damping matrix R, scaled by Rfactor, and mass matrix M,
    /// scaled by Mfactor. Matrices are expressed in global reference.
    /// Corotational elements can take the local Kl & Rl matrices and rotate them.
    virtual void ComputeKRMmatricesGlobal(MotionMatrixRef H, double Kfactor, double Rfactor = 0, double Mfactor = 0) = 0;

    /// Compute the internal forces.
    /// Set values in the provided Fi vector (of size equal to the number of dof of element).
    virtual void ComputeInternalForces(MotionVectorDynamic<>& Fi) = 0;

    /// Compute the gravitational forces.
    /// Set values in the provided Fi vector (of size equal to the number of dof of element).
    virtual void ComputeGravityForces(MotionVectorDynamic<>& Fi, const MotionVector<>& G_acc) = 0;

    /// Update, called at least at each time step.
    /// If the element has to keep updated some auxiliary data, such as the rotation matrices for corotational approach,
    /// this should be implemented in this function.
    virtual void Update() {}

    // Functions for interfacing to the state bookkeeping

    /// This is optionally implemented if there is some internal state that requires 积分.
    virtual void EleDoIntegration() {}

    /// Add the internal forces (pasted at global nodes offsets) into
    /// a global vector R, multiplied by a scaling factor c, as
    ///   R += forces * c
    virtual void EleIntLoadResidual_F(MotionVectorDynamic<>& R, const double c) {}

    /// Add the product of element mass M by a vector w (pasted at global nodes offsets) into
    /// a global vector R, multiplied by a scaling factor c, as
    ///   R += M * w * c
    virtual void EleIntLoadResidual_Mv(MotionVectorDynamic<>& R, const MotionVectorDynamic<>& w, const double c) {}

    /// Add the contribution of gravity loads, multiplied by a scaling factor c, as:
    ///   R += M * g * c
    /// Note that it is up to the element implementation to build a proper g vector that
    /// contains G_acc values in the proper stride (ex. tetahedrons have 4x copies of G_acc in g).
    /// Note that elements can provide fast implementations that do not need to build any internal M matrix,
    /// and not even the g vector, for instance if using lumped masses.
    virtual void EleIntLoadResidual_F_gravity(MotionVectorDynamic<>& R, const MotionVector<>& G_acc, const double c) = 0;

    // Functions for interfacing to the 求解器

    /// Indicate that there are item(s) of type MotionKblock in this object (for further passing it to a 求解器)
    virtual void InjectKRMmatrices(MotionSystemDescriptor& mdescriptor) = 0;

    /// Add the current stiffness K and damping R and mass M matrices in encapsulated MotionKblock item(s), if any.
    /// The K, R, M matrices are added with scaling values Kfactor, Rfactor, Mfactor.
    virtual void KRMmatricesLoad(double Kfactor, double Rfactor, double Mfactor) = 0;

    /// Add the internal forces, expressed as nodal forces, into the encapsulated MotionVariables.
    /// Update the 'fb' part: qf+=forces*factor
    /// WILL BE DEPRECATED - see EleIntLoadResidual_F
    virtual void VariablesFbLoadInternalForces(double factor = 1.0) {}

    /// Add M*q (internal masses multiplied current 'qb').
    /// Update fb. For example, if qb is initialized with v_old using VariablesQbLoadSpeed, this method can be used in
    /// timestepping schemes that do: M*v_new = M*v_old + forces*dt.
    /// WILL BE DEPRECATED
    virtual void VariablesFbIncrementMq() {}

  private:
    /// Initial setup (called once before start of simulation).
    /// This is used mostly to precompute matrices that do not change during the simulation, i.e. the local stiffness of
    /// each element, if any, the mass, etc.
    virtual void SetupInitial(MotionSystem* system) {}

    friend class MotionMesh;
};

/// @} fea_elements

}  // end namespace fea
}  // end namespace motion

#endif
