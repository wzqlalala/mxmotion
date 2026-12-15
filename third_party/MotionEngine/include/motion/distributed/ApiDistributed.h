#ifndef MOTION_API_DISTRIBUTED_H
#define MOTION_API_DISTRIBUTED_H

#include "motion/core/Platform.h"

// When compiling this library, remember to define MOTION_API_COMPILE_DISTRIBUTED
// (so that the symbols with 'MOTION_DISTR_API' in front of them will be
// marked as exported). Otherwise, just do not define it if you
// link the library to your code, and the symbols will be imported.

#if defined(MOTION_API_COMPILE_DISTRIBUTED)
#define MOTION_DISTR_API MotionApiEXPORT
#else
#define MOTION_DISTR_API MotionApiIMPORT
#endif

/**
    @defgroup distributed_module DISTRIBUTED module
    @brief Module for distributed parallel simulation

    This module provides support for granular dynamics on distributed parallel computing
    architectures through MPI. This module depends on the Motion::Multicore module.

    For additional information, see:
    - the [installation guide](@ref module_distributed_installation)
    - the [tutorials](@ref tutorial_table_of_content_motion/distributed)

    @{
        @defgroup distributed_collision Collision objects
        @defgroup distributed_comm Communication objects
        @defgroup distributed_physics Physics objects
    @}

*/

#endif
