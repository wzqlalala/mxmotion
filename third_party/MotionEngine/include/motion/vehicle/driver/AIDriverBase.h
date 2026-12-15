#ifndef MOTION_AI_DRIVER_H
#define MOTION_AI_DRIVER_H

#include "motion/vehicle/Driver.h"
#include "motion/vehicle/utils/SpeedController.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_driver
/// @{

/// Driver
class MOTION_VEHICLE_API MotionAIDriver : public MotionDriver {
  public:
    MotionAIDriver(MotionVehicle& vehicle);
    virtual ~MotionAIDriver() {}

    /// Set speed controller PID gains.
    void SetSpeedControllerGains(double Kp, double Ki, double Kd);

    /// Specify the throttle value below which braking is enabled.
    /// If the vehicle is moving faster than the set speed, the controller attempts to
    /// reduce speed either by reducing the throttle input (if the current throttle input
    /// is above the threshold value) or by applying 制动器s (otherwise).
    void SetThresholdThrottle(double val) { m_throttle_threshold = val; }

    /// 获取 underlying speed controller object.
    MotionSpeedController& GetSpeedController() { return m_speedPID; }

    /// 返回 value of the vehicle 转向 input (in [-1,+1]) given the desired front and rear wheel angles.
    /// The underlying assumption is of Ackermann 转向 of a bicycle model.
    /// Note that the Motion::Vehicle ISO reference frame convention implies that a positive front angle corresponds
    /// to a turn to the left (i.e., positive value of vehicle 转向 input).
    virtual double CalculateSteering(double front_axle_angle, double rear_axle_angle) = 0;

    /// 设置 controls from the autonomy stack: longitudinal acceleration (m/s2) and the front & rear wheel angles (in
    /// radians).  The underlying assumption is of Ackermann 转向 of a bicycle model.
    void Synchronize(double time, double long_acc, double front_axle_angle, double rear_axle_angle);

    /// Advance the state of this driver system by the specified duration.
    virtual void Advance(double step) override;

  protected:
    MotionSpeedController m_speedPID;  ///< speed controller
    double m_throttle_threshold;   ///< throttle value below which 制动器s are applied

    double m_target_speed;  ///< current value of target speed
    double m_last_time;     ///< last time
    double m_last_speed;    ///< last target speed

  private:
    virtual void Synchronize(double time) override final;
};

/// @} vehicle_driver

}  // end namespace vehicle
}  // end namespace motion

#endif
