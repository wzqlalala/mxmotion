#pragma once

#include "motion/core/ApiCE.h"
#include "motion/Config.h"

#include "motion/math/CudaDefines.h"

#ifndef __CUDACC__

    // Include appropriate SSE header, depending on supported level
    #ifdef MOTION_HAS_SSE
        #ifdef MOTION_SSE_1_0
            #include <xmmintrin.h>
        #elif defined MOTION_SSE_2_0
            #include <emmintrin.h>
        #elif defined MOTION_SSE_3_0
            #include <pmmintrin.h>
        #elif defined MOTION_SSE_4_1
            #include <smmintrin.h>
        #elif defined MOTION_SSE_4_2
            #include <nmmintrin.h>
        #endif
    #endif

    // Include AVX header
    #ifdef MOTION_HAS_AVX
        #include <immintrin.h>
    #endif

    // Decide whether to use AVX, SSE, or neither
    #if defined(MOTION_HAS_AVX) && defined(MOTION_SIMD_ENABLED) && defined(USE_COLLISION_DOUBLE)
        #define USE_AVX
        #undef USE_SSE
    #elif defined(MOTION_HAS_SSE) && defined(MOTION_SIMD_ENABLED) && !defined(USE_COLLISION_DOUBLE)
        #undef USE_AVX
        #define USE_SSE
    #else
        #undef USE_AVX
        #undef USE_SSE
    #endif

#endif
