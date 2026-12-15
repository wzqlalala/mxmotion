#ifndef MARDER_VEHICLE_H
#define MARDER_VEHICLE_H

#include "motion/vehicle/tracked_vehicle/TrackedVehicle.h"

#include "motion/models/ApiModels.h"
#include "motion/models/vehicle/VehicleModelDefs.h"

namespace motion {
namespace vehicle {
namespace marder {

/// @addtogroup vehicle_模型s_marder
/// @{

/// Definition of an Marder tracked vehicle with segmented tracks.
/// Both single-pin and double-pin track assemblies can be used with this vehicle 模型.
class MOTION_MODELS_API Marder_Vehicle : public MotionTrackedVehicle {
  public:
    /// Construct the M113 vehicle within an automatically created Motion system.
    Marder_Vehicle(bool fixed,
                   TrackShoeType shoe_type,
                   DrivelineTypeTV driveline_type,
                   BrakeType brake_type,
                   MotionContactMethod contact_method = MotionContactMethod::NSC,
                   CollisionType chassis_collision_type = CollisionType::NONE);

    /// Construct the M113 vehicle within the specified Motion system.
    Marder_Vehicle(bool fixed,
                   TrackShoeType shoe_type,
                   DrivelineTypeTV driveline_type,
                   BrakeType brake_type,
                   MotionSystem* system,
                   CollisionType chassis_collision_type = CollisionType::NONE);

    ~Marder_Vehicle() {}

    /// Create the track shoes (default: true).
    void CreateTrack(bool val) { m_create_track = val; }

    /// Initialize the M113 vehicle at the specified location and orientation.
    virtual void Initialize(const MotionCoordsys<>& chassisPos, double chassisFwdVel = 0) override;

  private:
    void Create(bool fixed,
                TrackShoeType shoe_type,
                DrivelineTypeTV driveline_type,
                BrakeType brake_type,
                CollisionType chassis_collision_type);

    bool m_create_track;
};

/// @} vehicle_模型s_marder

}  // namespace marder
}  // end namespace vehicle
}  // end namespace motion

#endif
