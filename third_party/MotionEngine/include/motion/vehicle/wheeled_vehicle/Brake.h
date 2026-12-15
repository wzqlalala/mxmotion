#ifndef MOTION_BRAKE_H
#define MOTION_BRAKE_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/Chassis.h"
#include "motion/vehicle/wheeled_vehicle/Suspension.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_制动器
/// @{

/// 基类 for a 制动器 subsystem.
class MOTION_VEHICLE_API MotionBrake : public MotionPart {
  public:
    virtual ~MotionBrake() {}

    /// Initialize the 制动器 by associating it to an existing suspension subsystem.
    virtual void Initialize(std::shared_ptr<MotionChassis> 底盘,        ///< associated 底盘 subsystem
                            std::shared_ptr<MotionSuspension> 悬架,  ///< associated 悬架 subsystem
                            VehicleSide side                           ///< 制动器 mounted on left/right side
                            ) = 0;

    /// Update the 制动器 subsystem: set the 制动器 modulation.
    /// The input value is in the range [0,1].<br>
    /// <pre>
    ///   modulation = 0 indicates no braking
    ///   modulation = 1 indicates that the subsystem should provide maximum braking torque
    /// </pre>
    virtual void Synchronize(double modulation) = 0;

    /// Enable/disable ability of locking (default: false).
    /// Note that a derived class may or may not support this option.
    void EnableLocking(bool val) { m_can_lock = val; }

    /// Get the current 制动器 torque.
    virtual double GetBrakeTorque() = 0;

  protected:
    MotionBrake(const std::string& name);

    virtual void InitializeInertiaProperties() override;
    virtual void UpdateInertiaProperties() override;

    bool m_can_lock;  ///< can the 制动器 lock?
};

/// Vector of handles to 制动器 subsystems.
typedef std::vector<std::shared_ptr<MotionBrake>> MotionBrakeList;

/// @} vehicle_wheeled_制动器

}  // end namespace vehicle
}  // end namespace motion

#endif
