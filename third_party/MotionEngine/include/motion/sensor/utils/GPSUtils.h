#ifndef MOTION_GPSUTILS_H
#define MOTION_GPSUTILS_H

#include "motion/core/Vector.h"
#include "motion/core/Mathematics.h"
#include "motion/sensor/ApiSensor.h"

namespace motion {
namespace sensor {

/// definition of Earth's radius to be used throughout the GPS sensor computations
#define EARTH_RADIUS 6371000.0

/// 工具函数 function for calculating Cartesian coordinates from GPS coordinates given the simulation's reference point
/// @param coords The Cartisian coordinates to be modified. This MotionVector is modified and used as output
/// @param ref The simulation's reference location
MOTION_SENSOR_API void Cartesian2GPS(MotionVector<double>& coords, MotionVector<double>& ref);

/// 工具函数 function for calculating GPS coordinates from Cartesian coordinates given the simulation's reference point
/// @param coords The GPS coordinates to be modified. This MotionVector is modified and used as output
/// @param ref The simulation's reference location
MOTION_SENSOR_API void GPS2Cartesian(MotionVector<double>& coords, MotionVector<double>& ref);

}  // namespace sensor
}  // namespace motion
#endif
