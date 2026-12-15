#ifndef MOTION_APICE_H
#define MOTION_APICE_H

#include <cstddef>

#include "motion/Version.h"
#include "motion/core/Platform.h"

// When compiling this library, remember to define MOTION_API_COMPILE
// (so that the symbols with 'MotionApi' in front of them will be
// marked as exported). Otherwise, just do not define it if you
// link the library to your code, and the symbols will be imported.

#if defined(MOTION_API_COMPILE)
#define MotionApi MotionApiEXPORT
#else
#define MotionApi MotionApiIMPORT
#endif

#endif
