#ifndef MOTION_DEFINITIONS_FSI_H
#define MOTION_DEFINITIONS_FSI_H

namespace motion {
namespace fsi {

/// @addtogroup fsi_physics
/// @{

/// Approach to handle BCE particles
enum class BceVersion { ADAMI = 0, ORIGINAL = 1 };

/// PPE solution type
enum class PPESolutionType { MATRIX_FREE, FORM_SPARSE_MATRIX };

/// Rheology type
enum class Rheology { INERTIA_RHEOLOGY, NONLOCAL_FLUIDITY };

////enum fluidity_model { frictional_plasticity, Inertia_rheology, nonlocal_fluidity };

/// Friction law in ISPH
enum class FrictionLaw { CONSTANT, LINEAR, NONLINEAR };

/// Dynamics 求解器 type for fluid/granular
enum class FluidDynamics { IISPH, I2SPH, WCSPH };

/// Time 积分 method
enum class TimeIntegrator { EXPLICITSPH, IISPH, I2SPH };

/// Linear 求解器 type
enum class SolverType { JACOBI, BICGSTAB, GMRES, CR, CG, SAP };

/// @} fsi_physics

}  // namespace fsi
}  // namespace motion

#endif
