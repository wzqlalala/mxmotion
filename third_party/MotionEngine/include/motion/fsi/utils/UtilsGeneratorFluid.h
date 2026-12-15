#ifndef MOTION_FSI_UTILS_GENERATORFLUID_H
#define MOTION_FSI_UTILS_GENERATORFLUID_H

#include "motion/fsi/physics/MotionSystemFsi_impl.cuh"
#include "motion/fsi/math/custom_math.h"

namespace motion {
namespace fsi {
namespace utils {

/// @addtogroup fsi_utils
/// @{

/// Kernel function
Real W3h_Spline(Real d, Real h);

/// Particle mass calculator based on the initial spacing and density
Real massCalculator(Real Kernel_h, Real InitialSpacing, Real rho0);

/// Particle number calculator based on the initial spacing and kernel length
Real IniNeiNum(Real Kernel_h, Real InitialSpacing);

/// Create fluid/granular SPH particles for the simulation.
int2 CreateFluidMarkers(std::shared_ptr<SphMarkerDataH> sphMarkersH,
                        std::shared_ptr<FsiGeneralData> fsiGeneralData,
                        std::shared_ptr<SimParams> paramsH);

/// @} fsi_utils

}  // end namespace utils
}  // end namespace fsi
}  // end namespace motion

#endif
