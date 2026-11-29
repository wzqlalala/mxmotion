#ifndef HMMWV_VEHICLE_REDUCED_H
#define HMMWV_VEHICLE_REDUCED_H

#include "motion/vehicle/wheeled_vehicle/WheeledVehicle.h"

#include "motion/models/ApiModels.h"
#include "motion/models/vehicle/VehicleModelDefs.h"
#include "motion/models/vehicle/hmmwv/HMMWV_Vehicle.h"

namespace motion {
namespace vehicle {
namespace hmmwv {

/// @addtogroup vehicle_模型s_hmmwv
/// @{

/// HMMWV vehicle system using reduced double wishbone suspension (control arms 模型ed using distance constraints)
/// and rack-pinion steering mechanism.
class MOTION_MODELS_API HMMWV_VehicleReduced : public HMMWV_Vehicle {
  public:
    HMMWV_VehicleReduced(const bool fixed,
                         DrivelineTypeWV drive_type,
                         BrakeType brake_type,
                         SteeringTypeWV steering_type,
                         MotionContactMethod contact_method,
                         CollisionType chassis_collision_type);

    HMMWV_VehicleReduced(MotionSystem* system,
                         const bool fixed,
                         DrivelineTypeWV drive_type,
                         BrakeType brake_type,
                         SteeringTypeWV steering_type,
                         CollisionType chassis_collision_type);

    ~HMMWV_VehicleReduced();

    virtual void Initialize(const MotionCoordsys<>& chassisPos, double chassisFwdVel = 0) override;

  private:
    void Create(bool fixed, BrakeType brake_type, SteeringTypeWV steering_type, CollisionType chassis_collision_type);
};

/// @} vehicle_模型s_hmmwv

}  // end namespace hmmwv
}  // end namespace vehicle
}  // end namespace motion

#endif
