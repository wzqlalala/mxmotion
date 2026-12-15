#ifndef MOTION_CONTINUUMPOISSON3D_H
#define MOTION_CONTINUUMPOISSON3D_H

#include "motion/fea/ContinuumMaterial.h"

namespace motion {
namespace fea {

/// @addtogroup motion_fea
/// @{

/// 类： the basic properties of scalar fields P in 3D FEM problems
/// that can be described by Laplace PDEs of type
///    rho dP/dt + div [C] grad P = 0
class MotionApi MotionContinuumPoisson3D : public MotionContinuumMaterial {
  protected:
    MotionMatrixDynamic<> ConstitutiveMatrix;  // constitutive matrix

  public:
    MotionContinuumPoisson3D() {
        ConstitutiveMatrix.setIdentity(3,3);
    }
    MotionContinuumPoisson3D(const MotionContinuumPoisson3D& other) : MotionContinuumMaterial(other) {
        ConstitutiveMatrix = other.ConstitutiveMatrix;
    }
    virtual ~MotionContinuumPoisson3D() {}

    /// Get the constitutive matrix [C] to 计算 bilinear form in the weak formulation
    MotionMatrixDynamic<>& Get_ConstitutiveMatrix() { return ConstitutiveMatrix; }

    /// 获取 rho multiplier for the 'rho dP/dt term', if any (default, none)
    virtual double Get_DtMultiplier() { return 0; }
};

/// @} motion_fea

}  // end namespace fea
}  // end namespace motion

#endif
