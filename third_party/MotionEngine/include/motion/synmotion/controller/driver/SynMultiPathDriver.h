#ifndef SYN_MULTI_PATH_DRIVER_H
#define SYN_MULTI_PATH_DRIVER_H

#include <string>
#include <tuple>

#include "motion/synmotion/SynApi.h"

#include "motion/vehicle/Driver.h"
#include "motion/vehicle/Vehicle.h"
#include "motion/vehicle/utils/SteeringController.h"
#include "motion/vehicle/utils/AdaptiveSpeedController.h"

namespace motion {
namespace synmotion {

/// Concrete path-following steering PID controller with multiple path support
class SYN_API MotionMultiplePathSteeringController : public vehicle::MotionSteeringController {
  public:
    /// Construct a steering controller to track the specified path.
    /// This version uses default controller parameters (zero gains).
    /// The user is responsible for calling SetGains and SetLookAheadDistance.
    MotionMultiplePathSteeringController(std::vector<std::shared_ptr<MotionBezierCurve>> paths,
                                     int lane = 0);

    /// 析构函数 for MotionPathSteeringController.
    ~MotionMultiplePathSteeringController() {}

    /// 设置 gains for the PID controller.
    void SetGains(double Kp, double Ki, double Kd);

    /// 返回一个 pointer to the Bezier curve.
    std::vector<std::shared_ptr<MotionBezierCurve>> GetPath() const { return m_path; }

    /// Change the path to the index of the desire path.
    void changePath(int target_lane) { m_lane = target_lane; }

    /// 添加nother path to the steering Controller, will return the path index in the array.
    unsigned addPath(std::shared_ptr<MotionBezierCurve> path);

    /// Reset the PID controller.
    /// This function resets the underlying path tracker using the current location of the sentinel point.
    virtual void Reset(const vehicle::MotionVehicle& vehicle) override;

    /// Calculate the current target point location.
    /// The target point is the point on the associated path that is closest to the current location of the sentinel point.
    virtual void CalcTargetLocation() override;

    /// Advance the state of the PID controller.
    /// This function performs the required integration for the integral component of the PID controller and returns the calculated steering value.
    virtual double Advance(const vehicle::MotionVehicle& vehicle, double step) override;

  private:
    int m_lane;

    double m_Kp;  ///< Proportional gain
    double m_Ki;  ///< Integral gain
    double m_Kd;  ///< Differential gain

    std::vector<std::shared_ptr<MotionBezierCurve>> m_path;            ///< tracked path (piecewise cubic Bezier curve)
    std::vector<std::shared_ptr<MotionBezierCurveTracker>> m_tracker;  ///< path tracker
};

/// A driver 模型 that is very similar with MotionPathFollowerACCDriver but it uses multiple path steering controllers.
/// This allows the driver to switch to other paths when needed.
///
/// @sa MotionMultiplePathSteeringController
/// @sa MotionAdaptiveSpeedController
class SYN_API MotionMultiPathFollowerACCDriver : public vehicle::MotionDriver {
  public:
    /// Construct using the specified Bezier curves.
    MotionMultiPathFollowerACCDriver(
        vehicle::MotionVehicle& vehicle,                        ///< associated vehicle
        std::vector<std::shared_ptr<MotionBezierCurve>> paths,  ///< an array of Bezier curve with target path
        const std::string& path_name,                       ///< name of the path curve
        double target_speed,                                ///< constant target speed
        double target_following_time,                       ///< seconds of following time
        double target_min_distance,                         ///< min following distance
        double current_distance                             ///< current distance to the vehicle in front
    );

    ~MotionMultiPathFollowerACCDriver() {}

    /// 设置 desired vehicle speed.
    void SetDesiredSpeed(double val) { m_target_speed = val; }

    /// 设置 desired number of seconds of following distance.
    void SetDesiredFollowingTime(double val) { m_target_following_time = val; }

    /// 设置 desired min distance to the vehicle in front.
    /// This comes into play especially at low to zero speeds.
    void SetDesiredFollowingMinDistance(double val) { m_target_min_distance = val; }

    /// 设置 distance to the vehicle in front that the control will track.
    /// Typically this will be called at each time step.
    void SetCurrentDistance(double val) { m_current_distance = val; }

    /// Specify the throttle value below which braking is enabled.
    /// If the vehicle is moving faster than the set speed, the controller attempts to
    /// reduce speed either by reducing the throttle input (if the current throttle input
    /// is above the threshold value) or by applying brakes (otherwise).
    void SetThreshholdThrottle(double val) { m_throttle_threshold = val; }

    /// 获取 underlying steering controller object.
    MotionMultiplePathSteeringController& GetSteeringController() { return m_steeringPID; }

    /// 获取 underlying speed controller object.
    vehicle::MotionAdaptiveSpeedController& GetSpeedController() { return m_speedPID; }

    /// Reset the underlying controllers.
    void Reset();

    /// Advance the state of this driver system by the specified duration.
    virtual void Advance(double step) override;

    /// Export the Bezier curve for POV-Ray postprocessing.
    void ExportPathPovray(const std::string& out_dir);

    /// Change to another path in the array.
    void changePath(int path) { m_steeringPID.changePath(path); }

    /// 添加nother path into the array.
    unsigned addPath(std::shared_ptr<MotionBezierCurve> path) {
        return m_steeringPID.addPath(path);
    }

  private:
    void Create();

    MotionMultiplePathSteeringController m_steeringPID;  ///< steering controller
    vehicle::MotionAdaptiveSpeedController m_speedPID;   ///< speed controller
    double m_target_speed;                           ///< desired vehicle speed
    double m_target_following_time;                  ///< desired min following time gap
    double m_target_min_distance;                    ///< desired min distance to the vehicle in front
    double m_current_distance;                       ///< current distance to the vehicle in front
    std::string m_pathName;                          ///< for path visualization
    double m_throttle_threshold;                     ///< throttle value below which brakes are applied
};

}  // namespace synmotion
}  // namespace motion

#endif  // SYN_MULTIPATHDRIVER_H