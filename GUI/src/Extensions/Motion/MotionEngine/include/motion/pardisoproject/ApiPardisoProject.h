#ifndef MOTION_APIPARDISOPROJECT_H
#define MOTION_APIPARDISOPROJECT_H

#include "motion/Version.h"
#include "motion/core/Platform.h"

// When compiling this library, remember to define MOTION_API_COMPILE_PARDISOPROJECT
// (so that the symbols with 'MotionApiPardisoProject' in front of them will be
// marked as exported). Otherwise, just do not define it if you
// link the library to your code, and the symbols will be imported.

#if defined(MOTION_API_COMPILE_PARDISOPROJECT)
#define MotionApiPardisoProject MotionApiEXPORT
#else
#define MotionApiPardisoProject MotionApiIMPORT
#endif

/**
    @defgroup pardisoproject_module PardisoProject module
    @brief Module for the PardisoProject library direct solver

    Module provides access to the PardisoProject library. This library is
    currently used in Motion for its parallel direct solver (Pardiso).

    For additional information, see:
    - the [installation guide](@ref module_pardisoproject_installation)
*/

#endif
