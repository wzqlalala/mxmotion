#ifndef SENSOR_H
#define SENSOR_H

#include "motion/sensor/sensors/SensorBase.h"

namespace motion {
namespace sensor {

/// @addtogroup sensor_sensors
/// @{

/// Sensor class for constructing sensors from a JSON specification file.
class MOTION_SENSOR_API Sensor : MotionSensor {
  public:
    /// Create sensor from specified JSON file
    /// @param filename Path and filename for the JSON file.
    /// @param parent The parent on which the sensor should be attached.
    /// @param offsetPose The position and rotation of the Sensor
    static std::shared_ptr<MotionSensor> CreateFromJSON(const std::string& filename,
                                                    std::shared_ptr<motion::MotionBody> parent,
                                                    motion::MotionFrame<double> offsetPose);
};  // class Sensor

/// @} sensor_sensors

}  // namespace sensor
}  // namespace motion

#endif
