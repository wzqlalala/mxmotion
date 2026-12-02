// =============================================================================
// PROJECT MOTION - Multibody Dynamics Platform
//
// Copyright (c) 2024 Motion
// All rights reserved.
//
// =============================================================================
// Authors: Radu Serban
// =============================================================================
//
// Motion configuration header file
//
// Automatically created during CMake configuration.
//
// =============================================================================

#ifndef MOTION_CONFIG_H
#define MOTION_CONFIG_H

// -----------------------------------------------------------------------------
// Macros specifying enabled Motion modules
// -----------------------------------------------------------------------------

// If module CASCADE was enabled, define MOTION_CASCADE
#undef MOTION_CASCADE

// If module COSIMULATION was enabled, define MOTION_COSIMULATION
#undef MOTION_COSIMULATION

// If module IRRLICHT was enabled, define MOTION_IRRLICHT
#undef MOTION_IRRLICHT

// If module MATLAB was enabled, define MOTION_MATLAB
#undef MOTION_MATLAB

// If module PARDISO_MKL was enabled, define MOTION_PARDISO_MKL
#undef MOTION_PARDISO_MKL

// If module MUMPS was enabled, define MOTION_MUMPS
#undef MOTION_MUMPS

// If module OPENGL was enabled, define MOTION_OPENGL
#undef MOTION_OPENGL

// If module MULTICORE was enabled, define MOTION_MULTICORE
#undef MOTION_MULTICORE

// If module POSTPROCESS was enabled, define MOTION_POSTPROCESS
#undef MOTION_POSTPROCESS

// If module PYTHON was enabled, define MOTION_PYTHON
#undef MOTION_PYTHON

// If module VEHICLE was enabled, define MOTION_VEHICLE
#undef MOTION_VEHICLE

// If module FSI was enabled, define MOTION_FSI
#undef MOTION_FSI

// If module GPU was enabled, define MOTION_GPU
#undef MOTION_GPU

// If module SYNMOTION was enabled, define MOTION_SYNMOTION
#undef MOTION_SYNMOTION

// If module SENSOR was enabled, define MOTION_SENSOR
#undef MOTION_SENSOR

// If module PARDISOPROJECT was enabled, define MOTION_PARDISOPROJECT
#undef MOTION_PARDISOPROJECT

// If module MODAL was enabled, define MOTION_MODAL


// -----------------------------------------------------------------------------
// OpenMP settings
// -----------------------------------------------------------------------------

// If OpenMP is found the following define is set
//   #define MOTION_OMP_FOUND
// Set the highest OpenMP version supported, one of:
//   #define MOTION_OMP_VERSION "2.0"
//   #define MOTION_OMP_VERSION "3.0"
//   #define MOTION_OMP_VERSION "4.0"
// and define one or more of the following, as appropriate
//   #define MOTION_OMP_20
//   #define MOTION_OMP_30
//   #define MOTION_OMP_40
#define MOTION_OMP_FOUND
#define MOTION_OMP_VERSION "4.0"
#define MOTION_OMP_20
#define MOTION_OMP_30
#define MOTION_OMP_40

// If OpenMP support was enabled in the main MotionEngine library, define MOTION_OPENMP_ENABLED
#define MOTION_OPENMP_ENABLED

// If TBB support was enabled in the main MotionEngine library, define MOTION_TBB_ENABLED
#undef MOTION_TBB_ENABLED

// -----------------------------------------------------------------------------

// If SSE support was found, then
//   #define MOTION_HAS_SSE
// and set the SSE level support, one of the following
//   #define MOTION_SSE_LEVEL "1.0"
//   #define MOTION_SSE_LEVEL "2.0"
//   #define MOTION_SSE_LEVEL "3.0"
//   #define MOTION_SSE_LEVEL "4.1"
//   #define MOTION_SSE_LEVEL "4.2"
// and define one or more of the following, as appropriate
//   #define MOTION_SSE_1.0
//   #define MOTION_SSE_2.0
//   #define MOTION_SSE_3.0
//   #define MOTION_SSE_4.1
//   #define MOTION_SSE_4.2









// -----------------------------------------------------------------------------

// If AVX support was found, then
//   #define MOTION_HAS_AVX
// and set the SSE level support, one of the following
//   #define MOTION_AVX_LEVEL "1.0"
//   #define MOTION_AVX_LEVEL "2.0"
// and define one or more of the following, as appropriate
//   #define MOTION_AVX_1.0
//   #define MOTION_AVX_2.0






// -----------------------------------------------------------------------------

// If NEON support was found, then
//   #define MOTION_HAS_NEON



// -----------------------------------------------------------------------------

// If FMA support was found, then
//   #define MOTION_HAS_FMA



// -----------------------------------------------------------------------------

// Use SIMD if available

#undef MOTION_SIMD_ENABLED

// -----------------------------------------------------------------------------

// If HDF5 was found, then
//   #define MOTION_HAS_HDF5



// -----------------------------------------------------------------------------

// If CUDA is available, then
//   #define MOTION_HAS_CUDA
//   #MOTION_CUDA_VERSION

#undef MOTION_HAS_CUDA
#undef MOTION_CUDA_VERSION

// If THRUST is available, then
//   #define MOTION_HAS_THRUST
//   #MOTION_THRUST_VERSION

#undef MOTION_HAS_THRUST
#undef MOTION_THRUST_VERSION

// If CUDA is not available, force Thrust to always use the OMP backend
#ifndef MOTION_HAS_CUDA
  #define THRUST_DEVICE_SYSTEM THRUST_DEVICE_SYSTEM_OMP
#endif

// -----------------------------------------------------------------------------

// If Google Test and Benchmark are enabled and available, then
//   #define MOTION_HAS_GTEST
//   #define MOTION_HAS_GBENCHMARK

#define MOTION_HAS_GTEST


// -----------------------------------------------------------------------------

// If the Motion multicore collision detection is available, define MOTION_COLLISION
#undef MOTION_COLLISION

// Always use double in custom multicore collision detection
#define USE_COLLISION_DOUBLE

#endif
