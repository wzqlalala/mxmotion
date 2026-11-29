#ifndef MOTION_APISENSOR_H_
#define MOTION_APISENSOR_H_

#include "motion/Version.h"
#include "motion/core/Platform.h"

// When compiling this library, remember to define MOTION_API_COMPILE_SENSOR
// (so that the symbols with 'MOTION_SENSOR_API' in front of them will be
// marked as exported). Otherwise, just do not define it if you
// link the library to your code, and the symbols will be imported.

#if defined(MOTION_API_COMPILE_SENSOR)
    #define MOTION_SENSOR_API MotionApiEXPORT
#else
    #define MOTION_SENSOR_API MotionApiIMPORT
#endif

/**
    @defgroup sensor SENSOR module
    @brief Modeling and simulation of sensors

    This module provides support for modeling and simulating sensors for autonomous behavior.

    For additional information, see:
    - the [installation guide](@ref module_sensor_installation)
    - the [tutorials](@ref tutorial_table_of_content_motion/sensor)

    @{
        @defgroup sensor_sensors Sensors
        @defgroup sensor_buffers Sensor Data Buffers
        @defgroup sensor_filters Sensor Filters
        @defgroup sensor_cuda CUDA Wrapper Functions
        @defgroup sensor_optix OptiX-Based Code
        @defgroup sensor_tensorrt TensorRT-Based Code
        @defgroup sensor_scene Scene
        @defgroup sensor_utils Utilities
    @}
*/

namespace motion {

/// @addtogroup sensor
/// @{

/// Namespace for Motion::Sensor
namespace sensor {}

/// @} sensor

}  // namespace motion

#endif
