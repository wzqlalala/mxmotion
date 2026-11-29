#ifndef MOTION_ELEMENTGENERIC_H
#define MOTION_ELEMENTGENERIC_H

#include "motion/solver/KblockGeneric.h"
#include "motion/solver/VariablesNode.h"
#include "motion/fea/ElementBase.h"

namespace motion {
namespace fea {

/// @addtogroup fea_elements
/// @{

/// 类： all elements whose stiffness matrix can be seen as an NxN block-matrix split among N nodes.
/// Most FEA elements inherited from MotionElementGeneric need to implement at most the two fundamental methods
/// ComputeKRMmatricesGlobal(), ComputeInternalForces(), and optionally ComputeGravityForces().
class MotionApi MotionElementGeneric : public MotionElementBase {
  public:
    MotionElementGeneric() {}
    virtual ~MotionElementGeneric() {}

    /// Access the proxy to stiffness, for sparse 求解器
    MotionKblockGeneric& Kstiffness() { return Kmatr; }

    // Functions for interfacing to the state bookkeeping

    /// Add the internal forces (pasted at global nodes offsets) into
    /// a global vector R, multiplied by a scaling factor c, as
    ///   R += forces * c
    /// This default implementation is SLIGHTLY INEFFICIENT.
    virtual void EleIntLoadResidual_F(MotionVectorDynamic<>& R, const double c) override;

    /// Add the product of element mass M by a vector w (pasted at global nodes offsets) into
    /// a global vector R, multiplied by a scaling factor c, as
    ///   R += M * w * c
    /// This default implementation is VERY INEFFICIENT.
    virtual void EleIntLoadResidual_Mv(MotionVectorDynamic<>& R, const MotionVectorDynamic<>& w, const double c) override;

    /// Add the contribution of gravity loads, multiplied by a scaling factor c, as:
    ///   R += M * g * c
    /// This default implementation is VERY INEFFICIENT.
    /// This fallback implementation uses a temp MotionLoaderGravity that applies the load to elements
    /// only if they are inherited by MotionLoadableUVW so it can use GetDensity() and Gauss quadrature.
    virtual void EleIntLoadResidual_F_gravity(MotionVectorDynamic<>& R, const MotionVector<>& G_acc, const double c) override;

    // FEM functions

    /// Compute the gravitational forces.
    /// This default implementation (POTENTIALLY INEFFICIENT) uses a temporary MotionLoaderGravity that applies the load to
    /// elements only if they are inherited by MotionLoadableUVW so it can use GetDensity() and Gauss quadrature.
    virtual void ComputeGravityForces(MotionVectorDynamic<>& Fg, const MotionVector<>& G_acc) override;

    /// Calculate the mass matrix, expressed in global reference.
    /// This default implementation (POTENTIALLY VERY INEFFICIENT) should be overriden by derived classes a more
    /// efficient version.
    virtual void ComputeMmatrixGlobal(MotionMatrixRef M) override;

    // Functions for interfacing to the 求解器

    /// Tell to a system descriptor that there are item(s) of type
    /// MotionKblock in this object (for further passing it to a 求解器)
    virtual void InjectKRMmatrices(MotionSystemDescriptor& descriptor) override;

    /// Add the current stiffness K and damping R and mass M matrices in encapsulated MotionKblock item(s), if any.
    /// The K, R, M matrices are load with scaling values Kfactor, Rfactor, Mfactor.
    virtual void KRMmatricesLoad(double Kfactor, double Rfactor, double Mfactor) override;

    /// Add the internal forces, expressed as nodal forces, into the encapsulated MotionVariables.
    virtual void VariablesFbLoadInternalForces(double factor = 1.) override;

    /// Add M*q (internal masses multiplied current 'qb').
    virtual void VariablesFbIncrementMq() override;

  protected:
    MotionKblockGeneric Kmatr;
};

/// @} fea_elements

}  // end namespace fea
}  // end namespace motion

#endif
