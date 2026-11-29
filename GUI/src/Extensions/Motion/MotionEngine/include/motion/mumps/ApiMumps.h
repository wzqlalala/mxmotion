#ifndef MOTION_APIMUMPS_H
#define MOTION_APIMUMPS_H

#include "motion/core/Platform.h"

// Motion::Mumps version
// This is an integer, as 0xaabbccdd where
// for example version 1.2.0 is 0x00010200

#define MOTION_VERSION_MUMPS_MODULE 0x00000100

// When compiling this library, remember to define MOTION_API_COMPILE_MUMPS
// (so that the symbols with 'MotionApiMumps' in front of them will be
// marked as exported). Otherwise, just do not define it if you
// link the library to your code, and the symbols will be imported.

#if defined(MOTION_API_COMPILE_MUMPS)
#define MotionApiMumps MotionApiEXPORT
#else
#define MotionApiMumps MotionApiIMPORT
#endif

/**
    @defgroup mumps_module MUMPS module
    @brief Module for the MUMPS direct solver

    Module provides access to the MUMPS library.

    For additional information, see:
    - the [installation guide](@ref module_mumps_installation)
*/

#endif  // END of header
