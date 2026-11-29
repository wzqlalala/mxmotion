#ifndef MOTION_APICOSIMULATION_H
#define MOTION_APICOSIMULATION_H

#include "motion/Version.h"
#include "motion/core/Platform.h"

// When compiling this library, remember to define MOTION_API_COMPILE_COSIMULATION
// (so that the symbols with 'MotionApiCosimulation' in front of them will be
// marked as exported). Otherwise, just do not define it if you
// link the library to your code, and the symbols will be imported.

#if defined(MOTION_API_COMPILE_COSIMULATION)
#define MotionApiCosimulation MotionApiEXPORT
#else
#define MotionApiCosimulation MotionApiIMPORT
#endif

/**
    @defgroup cosimulation_module COSIMULATION module
    @brief Tools for cosimulation. 

    This module allows cosimulation between Motion::Engine and
    a third party software, using the TCP/IP socket system.

    For additional information, see:
    - the [installation guide](@ref module_cosimulation_installation)
    - the [tutorials](@ref tutorial_root)
*/



namespace motion {

/// @addtogroup 协同仿真_module
/// @{

/// Namespace with classes for the 协同仿真 module.
namespace cosimul {}

/// @}

}

#endif  // END of header
