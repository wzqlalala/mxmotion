#ifndef MOTION_WHEELED_VEHICLE_VISUAL_SYSTEM_IRRLICHT_H
#define MOTION_WHEELED_VEHICLE_VISUAL_SYSTEM_IRRLICHT_H

#include "motion/vehicle/utils/VehicleVisualSystemIrrlicht.h"
#include "motion/vehicle/wheeled_vehicle/WheeledVehicle.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_utils
/// @{

/// Customized Motion Irrlicht visualization system for 轮式车辆 simulation.
class MOTION_VEHICLE_API MotionWheeledVehicleVisualSystemIrrlicht : public MotionVehicleVisualSystemIrrlicht {
  public:
    /// Construct a 轮式车辆 Irrlicht visualization.
    MotionWheeledVehicleVisualSystemIrrlicht();

    ~MotionWheeledVehicleVisualSystemIrrlicht() {}

    /// Attach a vehicle to this Irrlicht 轮式车辆 visualization system.
    virtual void AttachVehicle(vehicle::MotionVehicle* vehicle) override;

  private:
    virtual void renderOtherStats(int left, int top) override;

    MotionWheeledVehicle* m_wvehicle;
};

/// @} vehicle_wheeled_utils

}  // end namespace vehicle
}  // end namespace motion

#endif
