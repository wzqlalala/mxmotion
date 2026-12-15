#ifndef MOTION_BRAKESIMPLE_H
#define MOTION_BRAKESIMPLE_H

#include "motion/physics/LinkBrake.h"

#include "motion/vehicle/wheeled_vehicle/Brake.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_制动器
/// @{

/// Template for a simple 制动器 subsystem.
/// Simple 制动器 created with constant torque opposing wheel rotation.
/// It just uses a speed-dependent torque, so it fits in ODEs because it does not
/// use NSC set valued constraints (the drawback is that it cannot simulate
/// sticking 制动器s).
class MOTION_VEHICLE_API MotionBrakeSimple : public MotionBrake {
  public:
    MotionBrakeSimple(const std::string& name);

    virtual ~MotionBrakeSimple();

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "BrakeSimple"; }

    /// Initialize the 制动器 by associating it to an existing suspension subsystem.
    virtual void Initialize(std::shared_ptr<MotionChassis> 底盘,        ///< associated 底盘 subsystem
                            std::shared_ptr<MotionSuspension> 悬架,  ///< associated 悬架 subsystem
                            VehicleSide side                           ///< 制动器 mounted on left/right side
                            ) override;

    /// Update the 制动器 subsystem: set the 制动器 modulation, in 0..1 range:
    /// <pre>
    ///   modulation = 0 it is completely free,
    ///   modulation = 1 it provides the max braking torque
    /// </pre>
    virtual void Synchronize(double modulation) override;

    /// Get the current 制动器 torque.
    virtual double GetBrakeTorque() override { return m_modulation * GetMaxBrakingTorque(); }

    /// Get the current 制动器 angular speed, relative between disc and caliper [rad/s]
    double GetBrakeSpeed() { return m_brake->GetRelWvel().Length(); }

  protected:
    /// 获取 max braking torque (for modulation =1)
    virtual double GetMaxBrakingTorque() = 0;

    double m_modulation;                        ///< current braking input
    std::shared_ptr<MotionLinkBrake> m_制动器;       ///< underlying 制动器 component
    std::shared_ptr<MotionLinkLockRevolute> m_hub;  ///< associated spindle revolute joint
    bool m_locked;                              ///< is 制动器 locked?
};

/// @} vehicle_wheeled_制动器

}  // end namespace vehicle
}  // end namespace motion

#endif
