#pragma once

#include "motion/Version.h"
#include "motion/core/Platform.h"

// When compiling this library, remember to define MOTION_API_COMPILE_MULTICORE
// (so that the symbols with 'MOTION_MULTICORE_API' in front of them will be
// marked as exported). Otherwise, just do not define it if you
// link the library to your code, and the symbols will be imported.

#if defined(MOTION_API_COMPILE_MULTICORE)
#define MOTION_MULTICORE_API MotionApiEXPORT
#else
#define MOTION_MULTICORE_API MotionApiIMPORT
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
    @defgroup multicore_module MULTICORE module
    @brief Module for multicore parallel simulation

    This module implements multicore parallel computing algorithms that can be
    used as a faster alternative to the default simulation algorithms in Motion::Engine.
    This is achieved using OpenMP, CUDA, Thrust, etc.

    For additional information, see:
    - the [installation guide](@ref module_multicore_installation)
    - the [tutorials](@ref tutorial_table_of_content_motion/multicore)

    @{
        @defgroup multicore_physics Physics objects
        @defgroup multicore_constraint Unilateral constraints
        @defgroup multicore_collision Collision objects
        @defgroup multicore_solver Solvers
        @defgroup multicore_math Math utilities
    @}
*/
