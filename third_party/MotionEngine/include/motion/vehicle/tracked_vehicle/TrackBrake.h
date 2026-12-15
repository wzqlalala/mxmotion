#ifndef MOTION_TRACK_BRAKE_H
#define MOTION_TRACK_BRAKE_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/Chassis.h"
#include "motion/vehicle/tracked_vehicle/Sprocket.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked_制动器
/// @{

/// 基类 for a tracked vehicle 制动器 subsystem.
class MOTION_VEHICLE_API MotionTrackBrake : public MotionPart {
  public:
    virtual ~MotionTrackBrake() {}

    /// Initialize the 制动器 by providing the sprocket's revolute link.
    virtual void Initialize(std::shared_ptr<MotionChassis> 底盘,   ///< associated 底盘 subsystem
                            std::shared_ptr<MotionSprocket> sprocket  ///< associated sprocket subsystem
                            ) = 0;

    /// Update the 制动器 subsystem for the given braking driver input.
    /// <pre>
    ///   braking = 0 : completely free,
    ///   braking = 1 : provide maximum braking torque
    /// </pre>
    virtual void Synchronize(double braking) = 0;

    /// Get the current 制动器 torque.
    virtual double GetBrakeTorque() = 0;

  protected:
    MotionTrackBrake(const std::string& name);

    virtual void InitializeInertiaProperties() override;
    virtual void UpdateInertiaProperties() override;
};

/// Vector of handles to 制动器 subsystems.
typedef std::vector<std::shared_ptr<MotionTrackBrake> > MotionTrackBrakeList;

/// @} vehicle_tracked_制动器

}  // end namespace vehicle
}  // end namespace motion

#endif
