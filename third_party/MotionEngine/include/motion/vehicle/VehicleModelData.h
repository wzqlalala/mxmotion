#ifndef MOTION_VEHICLE_MODELDATA_H
#define MOTION_VEHICLE_MODELDATA_H

#include <string>

#include "motion/vehicle/ApiVehicle.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle
/// @{

/// 设置 path to the Motion::Vehicle data directory (ATTENTION: not thread safe).
MOTION_VEHICLE_API void SetDataPath(const std::string& path);

/// 获取 current path to the Motion::Vehicle data directory (thread safe).
MOTION_VEHICLE_API const std::string& GetDataPath();

/// 获取 complete path to the specified filename (thread safe).
/// The filename is assumed to be given relative to the Motion::Vehicle model
/// data directory.
MOTION_VEHICLE_API std::string GetDataFile(const std::string& filename);

/// @} vehicle

}  // end namespace vehicle
}  // end namespace motion

#endif
