#ifndef MOTION_APIMODAL_H
#define MOTION_APIMODAL_H

#include "motion/Version.h"
#include "motion/core/Platform.h"

// When compiling this library, remember to define MOTION_API_COMPILE_MODAL
// (so that the symbols with 'MotionApiPostProcess' in front of them will be
// marked as exported). Otherwise, just do not define it if you
// link the library to your code, and the symbols will be imported.

#if defined(MOTION_API_COMPILE_MODAL)
#define MotionApiModal MotionApiEXPORT
#else
#define MotionApiModal MotionApiIMPORT
#endif

/**
    @defgroup modal_module MODAL module
    @brief Modal analysis and substructuring

    Using this module, you can perform modal analysis directly in 
	Motion. This can be useful for computing natural frequencies, for
	computing stability (complex eigenvalue analysis, with damping matrices),
	for substructuring (where subassemblies are replaced by modal bodies).

    For additional information, see:
    - the [installation guide](@ref module_modal_installation)
    - the [tutorials](@ref tutorial_root)
*/

namespace motion {

/// @addtogroup modal_module
/// @{

/// Namespace with classes for the modal module.
namespace modal {}

/// @}

}

#endif
