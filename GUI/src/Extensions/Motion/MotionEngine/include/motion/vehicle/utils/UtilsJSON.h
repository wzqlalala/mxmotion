#ifndef MOTION_JSON_UTILS_H
#define MOTION_JSON_UTILS_H

#include "motion/assets/Color.h"
#include "motion/core/Quaternion.h"
#include "motion/core/Vector.h"

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/Chassis.h"
#include "motion/vehicle/Powertrain.h"

#include "motion/vehicle/wheeled_vehicle/AntirollBar.h"
#include "motion/vehicle/wheeled_vehicle/Brake.h"
#include "motion/vehicle/wheeled_vehicle/DrivelineWV.h"
#include "motion/vehicle/wheeled_vehicle/Steering.h"
#include "motion/vehicle/wheeled_vehicle/Suspension.h"
#include "motion/vehicle/wheeled_vehicle/Subchassis.h"
#include "motion/vehicle/wheeled_vehicle/Tire.h"
#include "motion/vehicle/wheeled_vehicle/Wheel.h"

#include "motion/vehicle/tracked_vehicle/TrackAssembly.h"
#include "motion/vehicle/tracked_vehicle/DrivelineTV.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

// -----------------------------------------------------------------------------

/// Load and return a RapidJSON document from the specified file.
/// A Null document is returned if the file cannot be opened.
MOTION_VEHICLE_API void ReadFileJSON(const std::string& filename, rapidjson::Document& d);

// -----------------------------------------------------------------------------

/// Load and return a MotionVector from the specified JSON array
MOTION_VEHICLE_API MotionVector<> ReadVectorJSON(const rapidjson::Value& a);

///  Load and return a MotionQuaternion from the specified JSON array
MOTION_VEHICLE_API MotionQuaternion<> ReadQuaternionJSON(const rapidjson::Value& a);

///  Load and return a MotionColor from the specified JSON array
MOTION_VEHICLE_API MotionColor ReadColorJSON(const rapidjson::Value& a);

// -----------------------------------------------------------------------------

MOTION_VEHICLE_API MotionContactMaterialData ReadMaterialInfoJSON(const rapidjson::Value& mat);

MOTION_VEHICLE_API std::shared_ptr<MotionVehicleBushingData> ReadBushingDataJSON(const rapidjson::Value& bd);

// -----------------------------------------------------------------------------

/// Load and return a 底盘 subsystem from the specified JSON file.
MOTION_VEHICLE_API std::shared_ptr<MotionChassis> ReadChassisJSON(const std::string& filename);

/// Load and return a rear 底盘 subsystem from the specified JSON file.
MOTION_VEHICLE_API std::shared_ptr<MotionChassisRear> ReadChassisRearJSON(const std::string& filename);

/// Load and return a 底盘 connector subsystem from the specified JSON file.
MOTION_VEHICLE_API std::shared_ptr<MotionChassisConnector> ReadChassisConnectorJSON(const std::string& filename);

/// Load and return a 动力总成 subsystem from the specified JSON file.
MOTION_VEHICLE_API std::shared_ptr<MotionPowertrain> ReadPowertrainJSON(const std::string& filename);

// -----------------------------------------------------------------------------

///  Load and return a 悬架 subsystem from the specified JSON file.
MOTION_VEHICLE_API std::shared_ptr<MotionSuspension> ReadSuspensionJSON(const std::string& filename);

///  Load and return a 转向 subsystem from the specified JSON file.
MOTION_VEHICLE_API std::shared_ptr<MotionSteering> ReadSteeringJSON(const std::string& filename);

///  Load and return a 传动系统 subsystem from the specified JSON file.
MOTION_VEHICLE_API std::shared_ptr<MotionDrivelineWV> ReadDrivelineWVJSON(const std::string& filename);

///  Load and return a 转向 subsystem from the specified JSON file.
MOTION_VEHICLE_API std::shared_ptr<MotionAntirollBar> ReadAntirollbarJSON(const std::string& filename);

///  Load and return a 转向 subsystem from the specified JSON file.
MOTION_VEHICLE_API std::shared_ptr<MotionWheel> ReadWheelJSON(const std::string& filename);

/// Load and return a sub底盘 subsystem from the specified JSON file.
MOTION_VEHICLE_API std::shared_ptr<MotionSubchassis> ReadSubchassisJSON(const std::string& filename);

///  Load and return a 转向 subsystem from the specified JSON file.
MOTION_VEHICLE_API std::shared_ptr<MotionBrake> ReadBrakeJSON(const std::string& filename);

/// Load and return a tire from the specified JSON file.
MOTION_VEHICLE_API std::shared_ptr<MotionTire> ReadTireJSON(const std::string& filename);

// -----------------------------------------------------------------------------

/// Load and return a track assembly from the specified JSON file.
MOTION_VEHICLE_API std::shared_ptr<MotionTrackAssembly> ReadTrackAssemblyJSON(const std::string& filename);

/// Load and return a track 传动系统 from the specified JSON file.
MOTION_VEHICLE_API std::shared_ptr<MotionDrivelineTV> ReadDrivelineTVJSON(const std::string& filename);

/// Load and return a track 制动器 from the specified JSON file.
MOTION_VEHICLE_API std::shared_ptr<MotionTrackBrake> ReadTrackBrakeJSON(const std::string& filename);

/// Load and return an idler from the specified JSON file.
MOTION_VEHICLE_API std::shared_ptr<MotionIdler> ReadIdlerJSON(const std::string& filename);

/// Load and return a track 悬架 from the specified JSON file.
MOTION_VEHICLE_API std::shared_ptr<MotionTrackSuspension> ReadTrackSuspensionJSON(const std::string& filename,
                                                                          bool has_shock,
                                                                          bool lock_arm);

/// Load and return a road-wheel from the specified JSON file.
MOTION_VEHICLE_API std::shared_ptr<MotionTrackWheel> ReadTrackWheelJSON(const std::string& filename);

}  // end namespace vehicle
}  // end namespace motion

#endif
