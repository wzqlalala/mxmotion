#ifndef MOTION_SENSOR_JSON_UTILS_H
#define MOTION_SENSOR_JSON_UTILS_H

#include "motion/assets/Color.h"
#include "motion/core/Quaternion.h"
#include "motion/core/Vector.h"
#include "motion/physics/Body.h"
//
#include "motion/sensor/sensors/SensorBase.h"
#include "motion/sensor/sensors/CameraSensor.h"
#include "motion/sensor/sensors/GPSSensor.h"
#include "motion/sensor/sensors/IMUSensor.h"
#include "motion/sensor/sensors/LidarSensor.h"
#include "motion/sensor/sensors/RadarSensor.h"
//
#include "motion/sensor/filters/Filter.h"
//
#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace sensor {

/// @addtogroup sensor_utils
/// @{

// -----------------------------------------------------------------------------

/// Load and return a RapidJSON document from the specified file.
/// A Null document is returned if the file cannot be opened.
/// @param filename The path to the file to be parsed
/// @param d The rapid JSON document corresponding to the file name
MOTION_SENSOR_API void ReadFileJSON(const std::string& filename, rapidjson::Document& d);

// -----------------------------------------------------------------------------

/// Load and return a MotionVector from the specified JSON array
/// @param a The value to be read
/// @return A MotionVector containing the values in MotionVector format
MOTION_SENSOR_API MotionVector<> ReadVectorJSON(const rapidjson::Value& a);

/// Load and return a MotionQuaternion from the specified JSON array
/// @param a The value to be read
/// @return A MotionQuatertion generated from the JSON value
MOTION_SENSOR_API MotionQuaternion<> ReadQuaternionJSON(const rapidjson::Value& a);

///  Load and return a MotionFrame from the specified JSON array
/// @param a The value to be read
/// @return A MotionFrame generated from the JSON value
MOTION_SENSOR_API MotionFrame<> ReadFrameJSON(const rapidjson::Value& a);

// -----------------------------------------------------------------------------

/// Load and return a sensor from the specified JSON file.
/// @param filename The name/path to the JSON file defining the sensor parameters
/// @param parent The MotionBody to which the sensor should be attached
/// @param offsetPose The position and rotation of the Sensor
/// @return A shared pointer to a MotionSensor constructed from the JSON file
MOTION_SENSOR_API std::shared_ptr<MotionSensor> ReadSensorJSON(const std::string& filename,
                                                       std::shared_ptr<motion::MotionBody> parent,
                                                       motion::MotionFrame<double> offsetPose);

/// Load and return a camera sensor from the specified JSON file.
/// @param filename The name/path to the JSON file defining the camera sensor parameters
/// @param parent The MotionBody to which the sensor should be attached
/// @param offsetPose The position and rotation of the Camera Sensor
/// @return A shared pointer to a MotionCameraSensor constructed from the JSON file
MOTION_SENSOR_API std::shared_ptr<MotionCameraSensor> ReadCameraSensorJSON(const std::string& filename,
                                                                   std::shared_ptr<motion::MotionBody> parent,
                                                                   motion::MotionFrame<double> offsetPose);

/// Load and return a gps sensor from the specified JSON file.
/// @param filename The name/path to the JSON file defining the GPS sensor parameters
/// @param parent The MotionBody to which the sensor should be attached
/// @param offsetPose The position and rotation of the GPS Sensor
/// @return A shared pointer to a MotionGPSSensor constructed from the JSON file
MOTION_SENSOR_API std::shared_ptr<MotionGPSSensor> ReadGPSSensorJSON(const std::string& filename,
                                                             std::shared_ptr<motion::MotionBody> parent,
                                                             motion::MotionFrame<double> offsetPose);

/// Load and return a accelerometer sensor from the specified JSON file.
/// @param filename The name/path to the JSON file defining the accelerometer sensor parameters
/// @param parent The MotionBody to which the sensor should be attached
/// @param offsetPose The position and rotation of the accelerometer Sensor
/// @return A shared pointer to a MotionAccelerometerSensor constructed from the JSON file
MOTION_SENSOR_API std::shared_ptr<MotionAccelerometerSensor> ReadAccelerometerSensorJSON(const std::string& filename,
                                                                                 std::shared_ptr<motion::MotionBody> parent,
                                                                                 motion::MotionFrame<double> offsetPose);

/// Load and return a gyroscope sensor from the specified JSON file.
/// @param filename The name/path to the JSON file defining the gyroscope sensor parameters
/// @param parent The MotionBody to which the sensor should be attached
/// @param offsetPose The position and rotation of the gyroscope Sensor
/// @return A shared pointer to a MotionGyroscopeSensor constructed from the JSON file
MOTION_SENSOR_API std::shared_ptr<MotionGyroscopeSensor> ReadGyroscopeSensorJSON(const std::string& filename,
                                                                         std::shared_ptr<motion::MotionBody> parent,
                                                                         motion::MotionFrame<double> offsetPose);

/// Load and return a magnetometer sensor from the specified JSON file.
/// @param filename The name/path to the JSON file defining the magnetometer sensor parameters
/// @param parent The MotionBody to which the sensor should be attached
/// @param offsetPose The position and rotation of the magnetometer Sensor
/// @return A shared pointer to a MotionMagnetometerSensor constructed from the JSON file
MOTION_SENSOR_API std::shared_ptr<MotionMagnetometerSensor> ReadMagnetometerSensorJSON(const std::string& filename,
                                                                               std::shared_ptr<motion::MotionBody> parent,
                                                                               motion::MotionFrame<double> offsetPose);

/// Load and return a lidar sensor from the specified JSON file.
/// @param filename The name/path to the JSON file defining the lidar sensor parameters
/// @param parent The MotionBody to which the sensor should be attached
/// @param offsetPose The position and rotation of the Lidar Sensr
/// @return A shared pointer to a MotionLidarSensor constructed from the JSON file
MOTION_SENSOR_API std::shared_ptr<MotionLidarSensor> ReadLidarSensorJSON(const std::string& filename,
                                                                 std::shared_ptr<motion::MotionBody> parent,
                                                                 motion::MotionFrame<double> offsetPose);

/// Load and return a radar sensor from the specified JSON file.
/// @param filename The name/path to the JSON file defining the radar sensor parameters
/// @param parent The MotionBody to which the sensor should be attached
/// @param offsetPose The position and rotation of the radar Sensr
/// @return A shared pointer to a MotionRadarSensor constructed from the JSON file
MOTION_SENSOR_API std::shared_ptr<MotionRadarSensor> ReadRadarSensorJSON(const std::string& filename,
                                                                 std::shared_ptr<motion::MotionBody> parent,
                                                                 motion::MotionFrame<double> offsetPose);

/// Load and return a sensor filter list from the specified JSON file.
/// @param filename The name/path to the JSON file defining the filters for a sensor
/// @param sensor The sensor to which the filters will be added
MOTION_SENSOR_API void ReadFilterListJSON(const std::string& filename, std::shared_ptr<MotionSensor> sensor);

// -----------------------------------------------------------------------------

/// Load and return a sensor filter from the specified JSON value
/// @param value The JSON value to be parsed
/// @return A MotionFilter parsed from the JSON value
MOTION_SENSOR_API std::shared_ptr<MotionFilter> CreateFilterJSON(const rapidjson::Value& value);

/// Load and return a noise model from the specified JSON value
/// @param value The JSON value to be parsed
/// @return A MotionNoiseModel parsed from the JSON value
MOTION_SENSOR_API std::shared_ptr<MotionNoiseModel> CreateNoiseJSON(const rapidjson::Value& value);

/// Load and return a std::string from the specified JSON value
/// Will check if member exists and returns if it does, def if not
/// @param value The JSON value to be parsed
/// @param member A member from the file to be read
/// @param def A default value to use if not definted in JSON file
/// @return A string parsed from the JSON value or default if none exists
MOTION_SENSOR_API std::string GetStringMemberWithDefault(const rapidjson::Value& value,
                                                     const char* member,
                                                     const char* def = "");

/// @}

}  // namespace sensor
}  // namespace motion

#endif
