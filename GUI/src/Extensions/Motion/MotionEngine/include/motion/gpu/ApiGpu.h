#pragma once

#include "motion/Version.h"
#include "motion/core/Platform.h"

// When compiling this library, remember to define MOTION_API_COMPILE_GPU
// (so that the symbols with 'MOTION_GPU_API' in front of them will be
// marked as exported). Otherwise, just do not define it if you
// link the library to your code, and the symbols will be imported.

#if defined(MOTION_API_COMPILE_GPU)
#define MOTION_GPU_API MotionApiEXPORT
#else
#define MOTION_GPU_API MotionApiIMPORT
#endif

// Macros for specifying type alignment
#if (defined __GNUC__) || (defined __INTEL_COMPILER)
#define MOTION_ALIGN_16 __attribute__((aligned(16)))
#elif defined _MSC_VER
#define MOTION_ALIGN_16 __declspec(align(16))
#else
#define MOTION_ALIGN_16
#endif

#if defined _MSC_VER
#define fmax fmax
#define fmin fmin
#endif

#if defined(WIN32) || defined(WIN64)
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#define ELPP_WINSOCK2
#endif

/**
    @defgroup gpu_module GPU module
    @brief Module for GPU parallel simulation

    This module provides support for granular dynamics on the GPU through CUDA.
    Currently, systems of monodisperse spheres can interact via full-history frictional contact with both
    analytical boundary conditions and triangle meshes.

    For additional information, see:
    - the [installation guide](@ref module_gpu_installation)
    - the [tutorials](@ref tutorial_table_of_content_motion/gpu)

    @{
        @defgroup gpu_physics Physics objects
        @defgroup gpu_cuda CUDA functions
        @defgroup gpu_utils Utilities
    @}
*/

namespace motion {

/// @addtogroup gpu_module
/// @{

/// Namespace with classes for the Gpu module.
namespace gpu {}

/// @} gpu_module

}  // namespace motion
