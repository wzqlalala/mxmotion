#ifndef MOTION_TRACK_BRAKE_SIMPLE_H
#define MOTION_TRACK_BRAKE_SIMPLE_H

#include "motion/physics/System.h"
#include "motion/physics/LinkBrake.h"

#include "motion/vehicle/tracked_vehicle/TrackBrake.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked_制动器
/// @{

/// Simple 制动器 created with constant torque opposing sprocket rotation.
class MOTION_VEHICLE_API MotionTrackBrakeSimple : public MotionTrackBrake {
  public:
    MotionTrackBrakeSimple(const std::string& name  ///< [in] name of the subsystem
                       );

    virtual ~MotionTrackBrakeSimple();

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "TrackBrakeSimple"; }

    /// Initialize the 制动器 by providing the chassis and associated sprocket.
    virtual void Initialize(std::shared_ptr<MotionChassis> 底盘,   ///< associated 底盘 subsystem
                            std::shared_ptr<MotionSprocket> sprocket  ///< associated sprocket subsystem
                            ) override;

    /// Update the 制动器 subsystem for the given braking driver input.
    /// <pre>
    ///   braking = 0 : completely free,
    ///   braking = 1 : provide maximum braking torque
    /// </pre>
    virtual void Synchronize(double braking) override;

    /// Get the current 制动器 torque.
    virtual double GetBrakeTorque() override { return m_braking * GetMaxBrakingTorque(); }

    /// Get the current 制动器 angular speed (between disc and caliper) [rad/s].
    double GetBrakeSpeed() { return m_brake->GetRelWvel().Length(); }

  protected:
    /// 获取 max braking torque (for braking = 1)
    virtual double GetMaxBrakingTorque() = 0;

    double m_braking;
    std::shared_ptr<MotionLinkBrake> m_brake;
};

/// @} vehicle_tracked_制动器

}  // end namespace vehicle
}  // end namespace motion

#endif
