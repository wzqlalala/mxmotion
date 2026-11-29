#ifndef MOTION_API_PARDISOMKL_H
#define MOTION_API_PARDISOMKL_H

#include "motion/Version.h"
#include "motion/core/Platform.h"

// When compiling this library, remember to define MOTION_API_COMPILE_PARDISOMKL
// (so that the symbols with 'MotionApiPardisoMKL' in front of them will be
// marked as exported). Otherwise, just do not define it if you
// link the library to your code, and the symbols will be imported.

#if defined(MOTION_API_COMPILE_PARDISOMKL)
#define MotionApiPardisoMKL MotionApiEXPORT
#else
#define MotionApiPardisoMKL MotionApiIMPORT
#endif

/**
    @defgroup pardisomkl_module Pardiso MKL module
    @brief Module for the Intel MKL library Pardiso direct solver

    This module provides an interface to the Pardiso parallel direct solver in the Intel MKL library.

    For additional information, see:
    - the [installation guide](@ref module_mkl_installation)
*/

#endif
