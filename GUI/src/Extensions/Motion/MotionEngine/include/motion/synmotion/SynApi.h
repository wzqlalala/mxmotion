#ifndef SYN_API_H
#define SYN_API_H

#include "motion/Version.h"
#include "motion/core/Platform.h"

// When compiling the Synchrono library, remember to define SYN_API_COMPILE
// (so that the symbols with 'SYN_API' in front of them will be marked as
// exported). Otherwise, just do not define it if you link the library to your
// code, and the symbols will be imported.
// Note: For header-only classes, do NOT put SYN_API in front of the class definition

#if defined(SYN_API_COMPILE)
#define SYN_API MotionApiEXPORT
#else
#define SYN_API MotionApiIMPORT
#endif

/**
    @defgroup synmotion SYNMOTION module
    @brief Distributed agent-level simulation

    This module provides support for modelling sensor for simulating autonomous behavior

    For additional information, see:
    - the [overview](@ref module_synmotion_overview)
    - the [installation guide](@ref module_synmotion_installation)

    @{
        @defgroup synmotion_core Core SynMotion
        @defgroup synmotion_agent Agents
        @defgroup synmotion_controller Controllers and Drivers
        @defgroup synmotion_communication Communication
        @{
            @defgroup synmotion_communication_mpi MPI
            @defgroup synmotion_communication_dds DDS
        @}
        @defgroup synmotion_flatbuffer Flatbuffer Messages
        @defgroup synmotion_utils Utilities
    @}
*/

namespace motion {

/// @addtogroup synmotion
/// @{

/// Namespace for SynMotion
namespace synmotion {}

/// @}
}  // namespace motion

#endif
