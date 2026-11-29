#ifndef MOTION_STEERING_CONTROLLER_H
#define MOTION_STEERING_CONTROLLER_H

#include <string>

#include "motion/core/BezierCurve.h"
#include "motion/utils/UtilsInputOutput.h"
#include "motion/utils/Filters.h"

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/Vehicle.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_utils
/// @{

// --------------------------------------------------------------------------------------------------------------------

/// 基类 for all 转向 path-following PID controllers.
/// The base class implements the basic functionality to control the error between the location of a sentinel point (a
/// point at a look-ahead distance in front of the vehicle) and the current target point.
///
/// The parameters of a 转向 controller can also be specified through a JSON file; sample JSON input file:
/// <pre>
///      {
///          "Gains":
///          {
///              "Kp":   0.5,
///              "Ki" : 0.0,
///              "Kd" : 0.0
///          },
///
///          "Lookahead Distance": 20.0
///      }
/// </pre>
/// Data collection from the 转向 controller can be started (restarted) and suspended (stopped) as many times as
/// desired.  Data collected so far can be written to a file.  The tab-separated output ASCII file contains on each line
/// the time, location of the target point, and location of the sentinel point.
class MOTION_VEHICLE_API MotionSteeringController {
  public:
    /// Destructor.
    virtual ~MotionSteeringController();

    /// Specify the look-ahead distance.
    /// This defines the location of the "sentinel" point (in front of the vehicle, at the given distance from the
    /// 底盘 reference frame).
    void SetLookAheadDistance(double dist) { m_dist = dist; }

    /// 返回 current location of the sentinel point.
    /// The return vector is expressed in the global reference frame.
    const MotionVector<>& GetSentinelLocation() const { return m_sentinel; }

    /// 返回 current value of the target point.
    /// The return vector is expressed in the global reference frame.
    const MotionVector<>& GetTargetLocation() const { return m_target; }

    /// 返回一个 pointer to the Bezier curve
    std::shared_ptr<MotionBezierCurve> GetPath() const { return m_path; }

    /// Reset the PID controller.
    /// This function must be called at a configuration where a valid location for the sentinel point can be calculated.
    /// The default implementation in the base class simply calculates the new sentinel point location and sets all
    /// errors to 0.
    virtual void Reset(const MotionVehicle& vehicle);

    /// Advance the state of the PID controller.
    virtual double Advance(const MotionVehicle& vehicle, double step) = 0;

    /// Start/restart data collection.
    void StartDataCollection();

    /// Suspend/stop data collection.
    void StopDataCollection();

    /// Return true if data is being collected.
    bool IsDataCollectionEnabled() const { return m_collect; }

    /// Return true if data is available for output.
    bool IsDataAvailable() const { return m_csv != NULL; }

    /// Output data collected so far to the specified file.
    void WriteOutputFile(const std::string& filename);

  protected:
    /// Construct a 转向 controller with default parameters.
    MotionSteeringController(std::shared_ptr<MotionBezierCurve> path);

    /// Calculate the current target point location.
    /// All derived classes must implement this function to calculate the current location of the target point,
    /// expressed in the global frame. The location of the sentinel point at the current time is calculated and
    /// available in m_sentinel.
    virtual void CalcTargetLocation() = 0;

    std::shared_ptr<MotionBezierCurve> m_path;  ///< tracked path (piecewise cubic Bezier curve)

    double m_dist;          ///< look-ahead distance
    MotionVector<> m_sentinel;  ///< position of sentinel point in global frame
    MotionVector<> m_target;    ///< position of target point in global frame

    double m_err;   ///< current error (signed distance to target point)
    double m_errd;  ///< error derivative
    double m_erri;  ///< integral of error

    utils::CSV_writer* m_csv;  ///< CSV_writer object for data collection
    bool m_collect;            ///< flag indicating whether or not data is being collected
};

// --------------------------------------------------------------------------------------------------------------------

/// Path-following 转向 PID controller.
/// The path to be followed is specified as a MotionBezierCurve object and the target point is defined to be the point on
/// that path that is closest to the current location of the sentinel point.
class MOTION_VEHICLE_API MotionPathSteeringController : public MotionSteeringController {
  public:
    /// Construct a 转向 controller to track the specified path.
    /// This version uses default controller parameters (zero gains).
    /// The user is responsible for calling SetGains and SetLookAheadDistance.
    MotionPathSteeringController(std::shared_ptr<MotionBezierCurve> path);

    /// Construct a 转向 controller to track the specified path. This version reads controller gains and lookahead
    /// distance from the specified JSON file.
    MotionPathSteeringController(const std::string& filename, std::shared_ptr<MotionBezierCurve> path);

    ~MotionPathSteeringController() {}

    /// 设置 gains for the PID controller.
    void SetGains(double Kp, double Ki, double Kd);

    /// Reset the PID controller.
    /// This function resets the underlying path tracker using the current location
    /// of the sentinel point.
    virtual void Reset(const MotionVehicle& vehicle) override;

    /// Calculate the current target point location.
    /// The target point is the point on the associated path that is closest to
    /// the current location of the sentinel point.
    virtual void CalcTargetLocation() override;

    /// Advance the state of the PID controller.
    /// This function performs the required integration for the integral component of the PID controller and returns the
    /// calculated 转向 value.
    virtual double Advance(const MotionVehicle& vehicle, double step) override;

  private:
    std::unique_ptr<MotionBezierCurveTracker> m_tracker;  ///< path tracker

    double m_Kp;  ///< Proportional gain
    double m_Ki;  ///< Integral gain
    double m_Kd;  ///< Differential gain
};

// --------------------------------------------------------------------------------------------------------------------

/// Path-following 转向 3(2) channel PDT1/PT1 controller.
/// The path to be followed is specified as a MotionBezierCurve object and the target point is defined to be the point on
/// that path that is closest to the current location of the sentinel point. The sentinel point should never leave the
/// end or beginning of the path.
/// The controller is sensitive to tire relaxiation, when 转向 oscillations occure and do not calm down after a
/// short driving distance, Kp should be reduced carefully.
class MOTION_VEHICLE_API MotionPathSteeringControllerXT : public MotionSteeringController {
  public:
    /// Construct a 转向 controller to track the specified path.
    /// This version uses default controller parameters (zero gains).
    /// The user is responsible for calling SetGains and SetLookAheadDistance.
    MotionPathSteeringControllerXT(std::shared_ptr<MotionBezierCurve> path, double max_wheel_turn_angle = 0.0);

    /// Construct a 转向 controller to track the specified path.
    /// This version reads controller gains and lookahead distance from the specified JSON file.
    MotionPathSteeringControllerXT(const std::string& filename,
                               std::shared_ptr<MotionBezierCurve> path,
                               double max_wheel_turn_angle = 0.0);

    ~MotionPathSteeringControllerXT() {}

    /// Reset the PID controller.
    /// This function resets the underlying path tracker using the current location of the sentinel point.
    virtual void Reset(const MotionVehicle& vehicle) override;

    /// 设置 gains (weighting factors) for the eXTended controller.
    void SetGains(double Kp = 0.4, double W_y_err = 1.0, double W_heading_err = 1.0, double W_ackermann = 1.0);

    /// Calculate the current target point location.
    /// The target point is the point on the associated path that is closest to the current location of the sentinel
    /// point.
    virtual void CalcTargetLocation() override;

    /// Advance the state of the XT controller.
    virtual double Advance(const MotionVehicle& vehicle, double step) override;

  private:
    double CalcHeadingError(MotionVector<>& a, MotionVector<>& b);
    int CalcCurvatureCode(MotionVector<>& a, MotionVector<>& b);
    double CalcAckermannAngle();

    std::unique_ptr<MotionBezierCurveTracker> m_tracker;  ///< path tracker

    double m_R_threshold;           ///< allowed minimal curve radius to be treated as straight line
    double m_max_wheel_turn_angle;  ///< max. possible turn angle of the front wheel (bicycle model)

    MotionVector<> m_pnormal;    ///< local path normal
    MotionVector<> m_ptangent;   ///< local path tangent
    MotionVector<> m_pbinormal;  ///< local path binormal
    double m_pcurvature;     ///< local curvature

    bool m_filters_initialized;

    double m_T1_delay;  ///< human driver reaction time = 30 ms, neuromuscular system behavior

    double m_Kp;  // P factor of the PDT1 controller
    double m_Wy;  // weighting factor for y_err (lateral deviation)
    double m_Wh;  // weighting factor for h_err (Heading error)
    double m_Wa;  // weighting factor for a_err (Ackermann angle)

    utils::MotionFilterPT1 m_HeadErrDelay;         ///< H(s) = 1 / ( T1 * s + 1 )
    utils::MotionFilterPT1 m_AckermannAngleDelay;  ///< H(s) = 1 / ( T1 * s + 1 )
    utils::MotionFilterPDT1 m_PathErrCtl;          ///< H(s) = Kp*(0.3*s + 1) / (0.15*s + 1), from the book

    double m_res;      ///< last 转向 signal
    MotionVector<> m_vel;  ///< vehicle velocity vector
};
// --------------------------------------------------------------------------------------------------------------------

/// Path-following 转向 P-like controller with variable path prediction.
/// The algorithm is from:
///    M.C. Best, "A simple realistic driver model,"
///    AVEC `12: The 11th International Symposium on Advanced Vehicle Control, 9th-12th September 2012, Seoul, Korea.
/// The path to be followed is specified as a MotionBezierCurve object and the the original definition points are extracted
/// automatically. Open and closed course definitions can be handled. The MotionBezier is still used for visualization.
class MOTION_VEHICLE_API MotionPathSteeringControllerSR : public MotionSteeringController {
  public:
    /// Construct a 转向 controller to track the specified path.
    /// This version uses default controller parameters (zero gains).
    /// The user is responsible for calling SetGains and SetLookAheadDistance.
    MotionPathSteeringControllerSR(std::shared_ptr<MotionBezierCurve> path,
                               bool isClosedPath = false,
                               double max_wheel_turn_angle = 0.0,
                               double axle_space = 2.5);

    /// Construct a 转向 controller to track the specified path.
    /// This version reads controller gains and lookahead distance from the specified JSON file.
    MotionPathSteeringControllerSR(const std::string& filename,
                               std::shared_ptr<MotionBezierCurve> path,
                               bool isClosedPath = false,
                               double max_wheel_turn_angle = 0.0,
                               double axle_space = 2.5);

    ~MotionPathSteeringControllerSR() {}

    void SetGains(double Klat = 0.1, double Kug = 0.0);

    void SetPreviewTime(double Tp = 0.5);

    /// Advance the state of the SR controller.
    virtual double Advance(const MotionVehicle& vehicle, double step) override;

    /// Reset the PID controller.
    /// This function resets the underlying path tracker using the current location of the sentinel point.
    virtual void Reset(const MotionVehicle& vehicle) override;

    /// Calculate the current target point location.
    /// The target point is the point on the associated path that is closest to the current location of the sentinel
    /// point.
    virtual void CalcTargetLocation() override{};

  private:
    void CalcPathPoints();  ///< extracts path points and direction vectors, make adjustments as needed

    bool m_isClosedPath;  ///< needed for point extraction

    double m_Klat;       ///< lateral controller gain factor
    double m_Kug;        ///< under转向 gradient in °/g, can be set to 0 if unknown
    double m_Tp;         ///< prediction time
    double m_L;          ///< effective axlespace (bycicle model)
    double m_delta;      ///< average turn angle of the steered wheels (bycicle model of the vehicle)
    double m_delta_max;  ///< max. allowed average turn angle of the steered wheels (bycicle model of the vehicle)
    double m_umin;       ///< threshold where the controller gets active

    size_t m_idx_curr;              ///< current interval index
    std::vector<MotionVector<> > S_l;   ///< course definition points
    std::vector<MotionVector<> > R_l;   ///< direction vector: S_l[i+1] = S_l[i] + R_l[i]
    std::vector<MotionVector<> > R_lu;  ///< R_l with unit length, precalculated to avoid redundant calculations
};

// --------------------------------------------------------------------------------------------------------------------

/// "Stanley" path-following ontroller named after an autonomous vehicle called Stanley.
/// It minimizes lateral error and heading error. Time delay of the driver's reaction is considered.
/// This driver can be parametrized by a PID json file. It can consider a dead zone left and right to the
/// path, where no path information is recognized. This can be useful when the path information contains
/// lateral disturbances, that could cause bad disturbances of the controller.
/// dead_zone = 0.05 means:
///     0 <= lat_err <= 0.05        no driver reaction
///     0.05 < lat_err <= 2*0.05    smooth transition interval to complete controller engagement
/// The Stanley driver should find 'always' back to the path, despite of great heading or lateral error.
/// If an integral term is used, its state is getting reset every 30 secs to avoid controller wind-up.
///
/// The algorithm comes from from :
///   Gabriel M. Hoffmann, Claire J. Tomlin, Michael Montemerlo, Sebastian Thrun:
///   "Autonomous Automobile Trajectory Tracking for Off-Road Driving", 2005, Stanford University, USA
class MOTION_VEHICLE_API MotionPathSteeringControllerStanley : public MotionSteeringController {
  public:
    /// Construct a 转向 controller to track the specified path.
    /// This version uses default controller parameters (zero gains).
    /// The user is responsible for calling SetGains and SetLookAheadDistance.
    MotionPathSteeringControllerStanley(std::shared_ptr<MotionBezierCurve> path, double max_wheel_turn_angle = 0.0);

    /// Construct a 转向 controller to track the specified path.
    /// This version reads controller gains and lookahead distance from the specified JSON file.
    MotionPathSteeringControllerStanley(const std::string& filename,
                                    std::shared_ptr<MotionBezierCurve> path,
                                    double max_wheel_turn_angle = 0.0);

    ~MotionPathSteeringControllerStanley() {}

    /// 设置 gains for the PID controller.
    void SetGains(double Kp, double Ki, double Kd);

    void SetDeadZone(double dead_zone = 0.0) { m_deadZone = std::abs(dead_zone); }

    /// Advance the state of the Stanley controller.
    virtual double Advance(const MotionVehicle& vehicle, double step) override;

    /// Reset the PID controller.
    /// This function resets the underlying path tracker using the current location of the sentinel point.
    virtual void Reset(const MotionVehicle& vehicle) override;

    /// Calculate the current target point location.
    /// The target point is the point on the associated path that is closest to the current location of the sentinel
    /// point.
    virtual void CalcTargetLocation() override;

    double CalcHeadingError(MotionVector<>& a, MotionVector<>& b);

  private:
    std::shared_ptr<utils::MotionFilterPT1> m_delayFilter;
    std::unique_ptr<MotionBezierCurveTracker> m_tracker;  ///< path tracker

    double m_pcurvature;    ///< local curvature
    MotionVector<> m_ptangent;  ///< local path tangent

    double m_Kp;  ///< Proportional gain
    double m_Ki;  ///< Integral gain
    double m_Kd;  ///< Differential gain

    double m_delta;      ///< average turn angle of the steered wheels (bycicle model of the vehicle)
    double m_delta_max;  ///< max. allowed average turn angle of the steered wheels (bycicle model of the vehicle)
    double m_umin;       ///< threshold where the controller gets active
    double m_Treset;     ///< the integral error gets reset after this time automatically, no wind-up should happen
    double m_deadZone;  ///< lateral zone where no lateral error is recognized, reduces sensitivity to path disturbances
    double m_Tdelay;    ///< delay time to consider driver reaction (around 0.4 sec)
};

/// @} vehicle_utils

}  // end namespace vehicle
}  // end namespace motion

#endif
