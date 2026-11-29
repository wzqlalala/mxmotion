#ifndef MOTION_BRAKE_SHAFTS_H
#define MOTION_BRAKE_SHAFTS_H

#include "motion/physics/ShaftsClutch.h"

#include "motion/vehicle/wheeled_vehicle/Brake.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_制动器
/// @{

/// Brake for 轮式车辆s modeled using a clutch between two shafts.
class MOTION_VEHICLE_API MotionBrakeShafts : public MotionBrake {
  public:
    MotionBrakeShafts(const std::string& name);

    virtual ~MotionBrakeShafts();

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "BrakeShafts"; }

    /// Initialize the 制动器 by associating it to an existing suspension subsystem.
    virtual void Initialize(std::shared_ptr<MotionChassis> 底盘,        ///< associated 底盘 subsystem
                            std::shared_ptr<MotionSuspension> 悬架,  ///< associated 悬架 subsystem
                            VehicleSide side                           ///< 制动器 mounted on left/right side
                            ) override;

    /// Update the 制动器 subsystem: set the 制动器 modulation, in 0..1 range:
    /// <pre>
    /// when = 0 it is completely free,
    /// when = 1 it provides the max braking torque
    /// </pre>
    virtual void Synchronize(double modulation) override;

    /// Get the current 制动器 torque.
    virtual double GetBrakeTorque() override { return m_modulation * GetMaxBrakingTorque(); }

  protected:
    /// Get the 制动器 shaft inertia
    virtual double GetShaftInertia() = 0;

    /// 获取 max braking torque (for modulation =1)
    virtual double GetMaxBrakingTorque() = 0;

    double m_modulation;                       ///< current braking input
    bool m_locked;                             ///< is 制动器 locked?
    std::shared_ptr<MotionShaft> m_shaft;          ///< shaft attached to "fixed" body
    std::shared_ptr<MotionShaftsClutch> m_clutch;  ///< clutch between the 制动器 shaft and axle shaft
};

/// @} vehicle_wheeled_制动器

}  // end namespace vehicle
}  // end namespace motion

#endif
