#ifndef MOTION_APIIRRLICHT_H
#define MOTION_APIIRRLICHT_H

#include "motion/Version.h"
#include "motion/core/Platform.h"

// When compiling this library, remember to define MOTION_API_COMPILE_IRRLICHT
// (so that the symbols with 'MotionApiIrr' in front of them will be
// marked as exported). Otherwise, just do not define it if you
// link the library to your code, and the symbols will be imported.

#if defined(MOTION_API_COMPILE_IRRLICHT)
#define MotionApiIrr MotionApiEXPORT
#else
#define MotionApiIrr MotionApiIMPORT
#endif

/**
    @defgroup irrlicht_module IRRLICHT module
    @brief Runtime visualization with Irrlicht

    This module can be used to provide 3D realtime rendering
    in Motion::Engine.

    For additional information, see:
    - the [installation guide](@ref module_irrlicht_installation)
    - the [tutorials](@ref tutorial_root)
*/

namespace motion {

/// @addtogroup irrlicht_module
/// @{

/// Namespace with classes for the Irrlicht module.
namespace irrlicht {}

namespace irrlicht {
/// Utilities for interfacing Motion and Irrlicht
namespace tools {}
}

/// @}

}

#endif
