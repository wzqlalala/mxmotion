#ifndef MROLE_VEHICLE_REDUCED_H
#define MROLE_VEHICLE_REDUCED_H

#include "motion/vehicle/wheeled_vehicle/WheeledVehicle.h"

#include "motion/models/ApiModels.h"
#include "motion/models/vehicle/VehicleModelDefs.h"
#include "motion/models/vehicle/mrole/mrole_Vehicle.h"

namespace motion {
namespace vehicle {
namespace mrole {

/// @addtogroup vehicle_模型s_mrole
/// @{

/// mrole vehicle system using reduced double wishbone suspension (control arms 模型ed using distance constraints)
/// and rack-pinion steering mechanism.
class MOTION_MODELS_API mrole_VehicleReduced : public mrole_Vehicle {
  public:
    mrole_VehicleReduced(const bool fixed,
                         DrivelineTypeWV drive_type,
                         BrakeType brake_type,
                         MotionContactMethod contact_method,
                         CollisionType chassis_collision_type);

    mrole_VehicleReduced(MotionSystem* system,
                         const bool fixed,
                         DrivelineTypeWV drive_type,
                         BrakeType brake_type,
                         CollisionType chassis_collision_type);

    ~mrole_VehicleReduced();

    virtual void Initialize(const MotionCoordsys<>& chassisPos, double chassisFwdVel = 0) override;

  private:
    void Create(bool fixed, BrakeType brake_type, CollisionType chassis_collision_type);
};

/// @} vehicle_模型s_mrole

}  // namespace mrole
}  // end namespace vehicle
}  // end namespace motion

#endif
