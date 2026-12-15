#ifndef MOTION_PATHFOLLOWER_DRIVER_H
#define MOTION_PATHFOLLOWER_DRIVER_H

#include <string>

#include "motion/assets/Color.h"
#include "motion/vehicle/Driver.h"
#include "motion/vehicle/Vehicle.h"
#include "motion/vehicle/utils/SpeedController.h"
#include "motion/vehicle/utils/SteeringController.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_driver
/// @{

// --------------------------------------------------------------------------------------------------------------------

/// 基类 for closed-loop path-follower driver modesl.
/// This driver model uses a path 转向 controller and a speed controller.
/// The 转向 controller adjusts the 转向 input to follow the prescribed path.  The output from the speed
/// controller is used to adjust throttle and braking inputs in order to maintain the prescribed constant vehicle speed.
///
/// 派生类es differ in the type of laterla 转向 controller.
///
/// @sa MotionSteeringController
/// @sa MotionSpeedController
class MOTION_VEHICLE_API MotionClosedLoopDriver : public MotionDriver {
  public:
    /// Construct using the specified Bezier curve.
    MotionClosedLoopDriver(MotionVehicle& vehicle,            ///< associated vehicle
                       const std::string& path_name,  ///< name of the path curve
                       double target_speed            ///< constant target speed
    );

    /// Construct using JSON specification files.
    /// The two files must contain specification for the path-follower 转向 controller
    /// and the constant-speed controller, respectively.
    MotionClosedLoopDriver(MotionVehicle& vehicle,                 ///< associated vehicle
                       const std::string& speed_filename,  ///< JSON file with speed controller specification
                       const std::string& path_name,       ///< name of the path curve
                       double target_speed                 ///< constant target speed
    );

    virtual ~MotionClosedLoopDriver() {}

    /// 设置 desired vehicle speed.
    void SetDesiredSpeed(double val) { m_target_speed = val; }

    /// Specify the throttle value below which braking is enabled.
    /// If the vehicle is moving faster than the set speed, the controller attempts to
    /// reduce speed either by reducing the throttle input (if the current throttle input
    /// is above the threshold value) or by applying 制动器s (otherwise).
    void SetThresholdThrottle(double val) { m_throttle_threshold = val; }

    /// 获取 underlying speed controller object.
    MotionSpeedController& GetSpeedController() const { return *m_speedPID; }

    /// Reset the underlying controllers.
    void Reset();

    /// Initialize this driver system.
    virtual void Initialize() override;

    /// Advance the state of this driver system by the specified duration.
    virtual void Advance(double step) override;

    /// Set color of path visualization.
    void SetColor(const MotionColor& color) { m_color = color; }

    /// Export the Bezier curve for POV-Ray postprocessing.
    void ExportPathPovray(const std::string& out_dir);

  protected:
    std::unique_ptr<MotionSteeringController> m_转向PID;  ///< 转向 controller
    std::unique_ptr<MotionSpeedController> m_speedPID;        ///< speed controller
    double m_target_speed;                                ///< desired vehicle speed
    std::string m_pathName;                               ///< for path visualization
    MotionColor m_color;                                      ///< for path visualization
    double m_throttle_threshold;                          ///< throttle value below which 制动器s are applied
};

// --------------------------------------------------------------------------------------------------------------------

/// Path-following driver system using a default PID lateral 转向 controller.
///
/// @sa MotionPathSteeringController
/// @sa MotionSpeedController
class MOTION_VEHICLE_API MotionPathFollowerDriver : public MotionClosedLoopDriver {
  public:
    /// Construct using the specified Bezier curve.
    MotionPathFollowerDriver(MotionVehicle& vehicle,                   ///< associated vehicle
                         std::shared_ptr<MotionBezierCurve> path,  ///< Bezier curve with target path
                         const std::string& path_name,         ///< name of the path curve
                         double target_speed                   ///< constant target speed
    );

    /// Construct using JSON specification files.
    /// The two files must contain specification for the path-follower 转向 controller
    /// and the constant-speed controller, respectively.
    MotionPathFollowerDriver(MotionVehicle& vehicle,                    ///< associated vehicle
                         const std::string& 转向_filename,  ///< JSON file with 转向 controller specification
                         const std::string& speed_filename,     ///< JSON file with speed controller specification
                         std::shared_ptr<MotionBezierCurve> path,   ///< Bezier curve with target path
                         const std::string& path_name,          ///< name of the path curve
                         double target_speed                    ///< constant target speed
    );

    ~MotionPathFollowerDriver() {}

    /// Access the underlying 转向 controller object.
    MotionPathSteeringController& GetSteeringController() const;
};

// --------------------------------------------------------------------------------------------------------------------

/// Path-following driver system using an extended PID lateral 转向 controller.
///
/// Implemented from an algorithm found in:
/// "Automotive Control Systems - For Engine, Driveline and Vehicle",
/// Kiencke, U.; Nielson, L:
/// ISBN 3-540-23139-0 Springer Berlin Heidelberg New York
///
/// @sa MotionPathSteeringControllerXT
/// @sa MotionSpeedController
class MOTION_VEHICLE_API MotionPathFollowerDriverXT : public MotionClosedLoopDriver {
  public:
    /// Construct using the specified Bezier curve.
    MotionPathFollowerDriverXT(
        MotionVehicle& vehicle,                   ///< associated vehicle
        std::shared_ptr<MotionBezierCurve> path,  ///< Bezier curve with target path
        const std::string& path_name,         ///< name of the path curve
        double target_speed,                  ///< constant target speed
        double maxWheelTurnAngle = 0.0        ///< needed for wheeled vehicles, use default for 履带式车辆s
    );

    /// Construct using JSON specification files.
    /// The two files must contain specification for the path-follower 转向 controller
    /// and the constant-speed controller, respectively.
    MotionPathFollowerDriverXT(
        MotionVehicle& vehicle,                    ///< associated vehicle
        const std::string& 转向_filename,  ///< JSON file with 转向 controller specification
        const std::string& speed_filename,     ///< JSON file with speed controller specification
        std::shared_ptr<MotionBezierCurve> path,   ///< Bezier curve with target path
        const std::string& path_name,          ///< name of the path curve
        double target_speed,                   ///< constant target speed
        double maxWheelTurnAngle = 0.0         ///< needed for wheeled vehicles, use default for 履带式车辆s
    );

    ~MotionPathFollowerDriverXT() {}

    /// Get the underlying 转向 controller object.
    MotionPathSteeringControllerXT& GetSteeringController() const;
};

// --------------------------------------------------------------------------------------------------------------------

/// Path-following driver system using a P-like lateral 转向 controller with variable path prediction.
///
/// @sa MotionPathSteeringControllerSR
/// @sa MotionSpeedController
class MOTION_VEHICLE_API MotionPathFollowerDriverSR : public MotionClosedLoopDriver {
  public:
    /// Construct using the specified Bezier curve.
    MotionPathFollowerDriverSR(
        MotionVehicle& vehicle,                   ///< associated vehicle
        std::shared_ptr<MotionBezierCurve> path,  ///< Bezier curve with target path
        const std::string& path_name,         ///< name of the path curve
        double target_speed,                  ///< constant target speed
        double maxWheelTurnAngle = 0.0,       ///< needed for wheeled vehicles, use default for 履带式车辆s
        double axle_space = 2.5               ///< needed for course prediction
    );

    /// Construct using JSON specification files.
    /// The two files must contain specification for the path-follower 转向 controller
    /// and the constant-speed controller, respectively.
    MotionPathFollowerDriverSR(
        MotionVehicle& vehicle,                    ///< associated vehicle
        const std::string& 转向_filename,  ///< JSON file with 转向 controller specification
        const std::string& speed_filename,     ///< JSON file with speed controller specification
        std::shared_ptr<MotionBezierCurve> path,   ///< Bezier curve with target path
        const std::string& path_name,          ///< name of the path curve
        double target_speed,                   ///< constant target speed
        double maxWheelTurnAngle = 0.0,        ///< needed for wheeled vehicles, use default for 履带式车辆s
        double axle_space = 2.5                ///< needed for course prediction
    );

    ~MotionPathFollowerDriverSR() {}

    /// Get the underlying 转向 controller object.
    MotionPathSteeringControllerSR& GetSteeringController() const;
};

/// Path-following driver system using a lateral 转向 controller as used on the Stanley AV.
///
/// @sa MotionPathSteeringControllerStanley
/// @sa MotionSpeedController
class MOTION_VEHICLE_API MotionPathFollowerDriverStanley : public MotionClosedLoopDriver {
  public:
    /// Construct using the specified Bezier curve.
    MotionPathFollowerDriverStanley(
        MotionVehicle& vehicle,                   ///< associated vehicle
        std::shared_ptr<MotionBezierCurve> path,  ///< Bezier curve with target path
        const std::string& path_name,         ///< name of the path curve
        double target_speed,                  ///< constant target speed
        double maxWheelTurnAngle = 0.0        ///< needed for wheeled vehicles, use default for 履带式车辆s
    );

    /// Construct using JSON specification files.
    /// The two files must contain specification for the path-follower 转向 controller
    /// and the constant-speed controller, respectively.
    MotionPathFollowerDriverStanley(
        MotionVehicle& vehicle,                    ///< associated vehicle
        const std::string& 转向_filename,  ///< JSON file with 转向 controller specification
        const std::string& speed_filename,     ///< JSON file with speed controller specification
        std::shared_ptr<MotionBezierCurve> path,   ///< Bezier curve with target path
        const std::string& path_name,          ///< name of the path curve
        double target_speed,                   ///< constant target speed
        double maxWheelTurnAngle = 0.0         ///< needed for wheeled vehicles, use default for 履带式车辆s
    );

    ~MotionPathFollowerDriverStanley() {}

    /// Get the underlying 转向 controller object.
    MotionPathSteeringControllerStanley& GetSteeringController() const;
};

/// @} vehicle_driver

}  // end namespace vehicle
}  // end namespace motion

#endif
