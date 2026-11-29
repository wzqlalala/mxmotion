#ifndef MOTION_APIMATLAB_H
#define MOTION_APIMATLAB_H

#include "motion/Version.h"
#include "motion/core/Platform.h"

// When compiling this library, remember to define MOTION_API_COMPILE_MATLAB
// (so that the symbols with 'MotionApiPostProcess' in front of them will be
// marked as exported). Otherwise, just do not define it if you
// link the library to your code, and the symbols will be imported.

#if defined(MOTION_API_COMPILE_MATLAB)
#define MotionApiMatlab MotionApiEXPORT
#else
#define MotionApiMatlab MotionApiIMPORT
#endif

/**
    @defgroup matlab_module MATLAB module
    @brief Interoperation with Matlab(TM)

    Using this module, you can provide interoperation between
    Motion::Engine and the Matlab(TM) software.

    For additional information, see:
    - the [installation guide](@ref module_matlab_installation)
    - the [tutorials](@ref tutorial_root)
*/

#endif
