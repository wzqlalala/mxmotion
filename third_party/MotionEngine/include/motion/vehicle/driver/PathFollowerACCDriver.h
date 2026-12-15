#ifndef MOTION_PATHFOLLOWER_ACC_DRIVER_H
#define MOTION_PATHFOLLOWER_ACC_DRIVER_H

#include <string>

#include "motion/vehicle/Driver.h"
#include "motion/vehicle/Vehicle.h"
#include "motion/vehicle/utils/AdaptiveSpeedController.h"
#include "motion/vehicle/utils/SteeringController.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_driver
/// @{

/// Closed-loop path-follower driver model.
/// A driver model that uses a path 转向 controller and a speed controller.
/// The 转向 controller adjusts the 转向 input to follow the prescribed
/// path.  The output from the speed controller is used to adjust throttle and
/// braking inputs in order to maintain the prescribed constant vehicle speed.
///
/// @sa MotionPathSteeringController
/// @sa MotionAdaptiveSpeedController
class MOTION_VEHICLE_API MotionPathFollowerACCDriver : public MotionDriver {
  public:
    /// Construct using the specified Bezier curve.
    MotionPathFollowerACCDriver(MotionVehicle& vehicle,                   ///< associated vehicle
                            std::shared_ptr<MotionBezierCurve> path,  ///< Bezier curve with target path
                            const std::string& path_name,         ///< name of the path curve
                            double target_speed,                  ///< constant target speed
                            double target_following_time,         ///< seconds of following time
                            double target_min_distance,           ///< min following distance
                            double current_distance               ///< current distance to the vehicle in front
    );

    /// Construct using JSON specification files.
    /// The two files must contain specification for the path-follower 转向 controller
    /// and the constant-speed controller, respectively.
    MotionPathFollowerACCDriver(MotionVehicle& vehicle,                    ///< associated vehicle
                            const std::string& 转向_filename,  ///< JSON file with 转向 controller specification
                            const std::string& speed_filename,     ///< JSON file with speed controller specification
                            std::shared_ptr<MotionBezierCurve> path,   ///< Bezier curve with target path
                            const std::string& path_name,          ///< name of the path curve
                            double target_speed,                   ///< constant target speed
                            double target_following_time,          ///< seconds of following time
                            double target_min_distance,            ///< min following distance
                            double current_distance                ///< current distance to the vehicle in front
    );

    ~MotionPathFollowerACCDriver() {}

    /// 设置 desired vehicle speed.
    void SetDesiredSpeed(double val) { m_target_speed = val; }

    /// 设置 desired number of seconds of following distance
    void SetDesiredFollowingTime(double val) { m_target_following_time = val; }

    /// 设置 desired min distance to the vehicle in front
    /// This comes into play especially at low to zero speeds
    void SetDesiredFollowingMinDistance(double val) { m_target_min_distance = val; }

    /// 设置 distance to the vehicle in front that the control will track
    /// Typically this will be called at each time step
    void SetCurrentDistance(double val) { m_current_distance = val; }

    /// Specify the throttle value below which braking is enabled.
    /// If the vehicle is moving faster than the set speed, the controller attempts to
    /// reduce speed either by reducing the throttle input (if the current throttle input
    /// is above the threshold value) or by applying 制动器s (otherwise).
    void SetThresholdThrottle(double val) { m_throttle_threshold = val; }

    /// Get the underlying 转向 controller object.
    MotionPathSteeringController& GetSteeringController() { return m_steeringPID; }

    /// 获取 underlying speed controller object.
    MotionAdaptiveSpeedController& GetSpeedController() { return m_speedPID; }

    /// Reset the underlying controllers.
    void Reset();

    /// Advance the state of this driver system by the specified duration.
    virtual void Advance(double step) override;

    /// Export the Bezier curve for POV-Ray postprocessing.
    void ExportPathPovray(const std::string& out_dir);

  private:
    void Create();

    MotionPathSteeringController m_转向PID;  ///< 转向 controller
    MotionAdaptiveSpeedController m_speedPID;    ///< speed controller
    double m_target_speed;                   ///< desired vehicle speed
    double m_target_following_time;          ///< desired min following time gap
    double m_target_min_distance;            ///< desired min distance to the vehicle in front
    double m_current_distance;               ///< current distance to the vehicle in front
    std::string m_pathName;                  ///< for path visualization
    double m_throttle_threshold;             ///< throttle value below which 制动器s are applied
};

/// @} vehicle_driver

}  // end namespace vehicle
}  // end namespace motion

#endif
