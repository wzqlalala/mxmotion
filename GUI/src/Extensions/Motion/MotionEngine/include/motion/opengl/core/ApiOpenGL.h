#ifndef MOTION_APIGL_H
#define MOTION_APIGL_H

#include "motion/Version.h"
#include "motion/core/Platform.h"

/**
    @defgroup opengl_module OpenGL module
    @brief Runtime visualization with OpenGL

    This module provides support for run-time Motion visualization using OpenGL.
    Differently from the IRRLICHT module, this system provides a lower-level
    access to the rendering system, when fewer features and faster rendering
    are needed.

    For additional information, see:
    - the [installation guide](@ref module_opengl_installation)
    - the [tutorials](@ref tutorial_root)
*/

// When compiling this library, remember to define MOTION_API_COMPILE_OPENGL so
// that the symbols with 'MOTION_OPENGL_API' in front of them will be marked as
// exported. When using this library, MOTION_API_COMPILE_OPENGL should be left
// undefined so that symbols are imported.

#if defined(MOTION_API_COMPILE_OPENGL)
#define MOTION_OPENGL_API MotionApiEXPORT
#else
#define MOTION_OPENGL_API MotionApiIMPORT
#endif

#endif
