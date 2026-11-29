#ifndef MOTION_API_FSI_H
#define MOTION_API_FSI_H

#include "motion/Version.h"
#include "motion/core/Platform.h"

#if defined(MOTION_API_COMPILE_FSI)
#define MOTION_FSI_API MotionApiEXPORT
#else
#define MOTION_FSI_API MotionApiIMPORT
#endif

/**
    @defgroup fsi FSI module
    @brief Fluid-Solid Interation modeling and simulation

    This module provides support for modeling multi-phase systems for
    fluid-soild interaction problems and granular-solid interaction problems.
    When compiling this library, remember to define MOTION_API_COMPILE_FSI
    (so that the symbols with 'MOTION_FSI_API' in front of them will be
    marked as exported). Otherwise, just do not define it if you
    link the library to your code, and the symbols will be imported.

    For additional information, see:
    - the [Installation guide](@ref module_fsi_installation)
    - the [Tutorials](@ref tutorial_table_of_content_motion/fsi)

    @{
        @defgroup fsi_physics Physics objects
        @brief Physics objects for the Motion::FSI module. Including the 
        fluid dynamics system, force system, interface with Motion core 
        module, simulation parameters, and data structures.

        @defgroup fsi_collision Collision objects
        @brief Collision objects handles the neighbor particle searching
        in Motion::FSI module.

        @defgroup fsi_solver Linear solvers
        @brief Class for solving a linear linear system via iterative methods.
        Only works when I2SPH or IISPH is set to solve the fluid dynamics.

        @defgroup fsi_utils Model construction, and I/O utilities
        @brief Handles utilities including creating BCE particles, setting 
        parameters via a JSON file, and output data into files with specified format

        @defgroup fsi_math Math utilities
        @brief Math utilities for the Motion::FSI module. These functions 
        can be invoked either on the CPU (host) or on the GPU (device)
    @}
*/

namespace motion {

/// @addtogroup fsi
/// @{

/// Namespace with classes for the FSI module.
namespace fsi {}

/// @}
}  // namespace motion

#endif
