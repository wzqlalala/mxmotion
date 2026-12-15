#ifndef MOTION_TRACK_BRAKE_SHAFTS_H
#define MOTION_TRACK_BRAKE_SHAFTS_H

#include "motion/physics/ShaftsClutch.h"

#include "motion/vehicle/tracked_vehicle/TrackBrake.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked_制动器
/// @{

/// Brake for 履带式车辆s modeled using a clutch between two shafts.
class MOTION_VEHICLE_API MotionTrackBrakeShafts : public MotionTrackBrake {
  public:
    MotionTrackBrakeShafts(const std::string& name);

    virtual ~MotionTrackBrakeShafts();

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "TrackBrakeShafts"; }

    /// Initialize the 制动器 by providing the chassis and associated sprocket.
    virtual void Initialize(std::shared_ptr<MotionChassis> 底盘,  ///< associated 底盘 subsystem
                            std::shared_ptr<MotionSprocket> sprocket ///< associated sprocket subsystem
    ) override;

    /// Update the 制动器 subsystem for the given braking driver input.
    /// <pre>
    ///   braking = 0 : completely free,
    ///   braking = 1 : provide maximum braking torque
    /// </pre>
    virtual void Synchronize(double braking) override;

    /// Get the current 制动器 torque.
    virtual double GetBrakeTorque() override { return m_braking * GetMaxBrakingTorque(); }

  protected:
    /// Get the 制动器 shaft inertia
    virtual double GetShaftInertia() = 0;

    /// 获取 max braking torque (for braking = 1)
    virtual double GetMaxBrakingTorque() = 0;

    double m_braking;                          ///< current braking input
    std::shared_ptr<MotionShaft> m_shaft;          ///< shaft attached to "fixed" body
    std::shared_ptr<MotionShaftsClutch> m_clutch;  ///< clutch between the 制动器 shaft and axle shaft
};

/// @} vehicle_tracked_制动器

}  // end namespace vehicle
}  // end namespace motion

#endif
