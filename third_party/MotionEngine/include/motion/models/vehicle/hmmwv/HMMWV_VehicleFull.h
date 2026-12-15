#ifndef HMMWV_VEHICLE_FULL_H
#define HMMWV_VEHICLE_FULL_H

#include "motion/vehicle/wheeled_vehicle/WheeledVehicle.h"

#include "motion/models/ApiModels.h"
#include "motion/models/vehicle/VehicleModelDefs.h"
#include "motion/models/vehicle/hmmwv/HMMWV_Vehicle.h"

namespace motion {
namespace vehicle {
namespace hmmwv {

/// @addtogroup vehicle_模型s_hmmwv
/// @{

/// HMMWV vehicle system using full double wishbone suspension (control arms 模型ed using rigid bodies)
/// and Pitman arm steering mechanism.
class MOTION_MODELS_API HMMWV_VehicleFull : public HMMWV_Vehicle {
  public:
    HMMWV_VehicleFull(const bool fixed,
                      DrivelineTypeWV drive_type,
                      BrakeType brake_type,
                      SteeringTypeWV steering_type,
                      bool use_tierod_bodies,
                      bool rigid_steering_column,
                      MotionContactMethod contact_method,
                      CollisionType chassis_collision_type);

    HMMWV_VehicleFull(MotionSystem* system,
                      const bool fixed,
                      DrivelineTypeWV drive_type,
                      BrakeType brake_type,
                      SteeringTypeWV steering_type,
                      bool use_tierod_bodies,
                      bool rigid_steering_column,
                      CollisionType chassis_collision_type);

    ~HMMWV_VehicleFull();

    double GetSpringForce(int axle, VehicleSide side) const;
    double GetSpringLength(int axle, VehicleSide side) const;
    double GetSpringDeformation(int axle, VehicleSide side) const;

    double GetShockForce(int axle, VehicleSide side) const;
    double GetShockLength(int axle, VehicleSide side) const;
    double GetShockVelocity(int axle, VehicleSide side) const;

    virtual void Initialize(const MotionCoordsys<>& chassisPos, double chassisFwdVel = 0) override;

    // Log debugging information
    void LogHardpointLocations();  /// suspension hardpoints at design
    void DebugLog(int what);       /// shock forces and lengths, constraints, etc.

  private:
    void Create(bool fixed,
                BrakeType brake_type,
                SteeringTypeWV steering_type,
                bool use_tierod_bodies,
                bool rigid_steering_column,
                CollisionType chassis_collision_type);
};

/// @} vehicle_模型s_hmmwv

}  // end namespace hmmwv
}  // end namespace vehicle
}  // end namespace motion

#endif
