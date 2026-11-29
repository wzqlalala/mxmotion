#ifndef MOTION_APIPOSTPROCESS_H
#define MOTION_APIPOSTPROCESS_H

#include "motion/Version.h"
#include "motion/core/Platform.h"

// When compiling this library, remember to define MOTION_API_COMPILE_POSTPROCESS
// (so that the symbols with 'MotionApiPostProcess' in front of them will be
// marked as exported). Otherwise, just do not define it if you
// link the library to your code, and the symbols will be imported.

#if defined(MOTION_API_COMPILE_POSTPROCESS)
#define MotionApiPostProcess MotionApiEXPORT
#else
#define MotionApiPostProcess MotionApiIMPORT
#endif

/**
    @defgroup postprocess_module POSTPROCESS module
    @brief Postprocessing tools (for POVray animations, GNUplot, etc.)

    Module provides postprocessing tools that can be used
    to output high quality renderings and other kind of post processed data.

    Currently supported postprocessing targets:
    - POVray
    - GNUplot

    For additional information, see:
    - the [installation guide](@ref module_postprocess_installation)
    - the [tutorials](@ref tutorial_root)
*/

namespace motion {

/// @addtogroup postprocess_module
/// @{

/// Namespace with classes for the POSTPROCESS module.
namespace postprocess {}

/// @}
}

#endif
