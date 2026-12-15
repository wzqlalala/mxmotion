#ifndef MOTION_ADAPTIVE_SPEED_CONTROLLER_H
#define MOTION_ADAPTIVE_SPEED_CONTROLLER_H

#include <string>

#include "motion/utils/UtilsInputOutput.h"

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/Vehicle.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_utils
/// @{

/// Data collection from the speed controller can be started (restarted) and
/// suspended (stopped) as many times as desired.  Data collected so far can be
/// written to a file.  The tab-separated output ASCII file contains on each line
/// the time, current desired speed, and current actual speed.
class MOTION_VEHICLE_API MotionAdaptiveSpeedController {
  public:
    /// Construct a speed controller with default parameters.
    /// Default values are all gains set to zero (no controller).
    /// The user is responsible for calling SetGains.
    MotionAdaptiveSpeedController();

    /// Construct a 转向 controller with parameters read from a JSON file.
    MotionAdaptiveSpeedController(const std::string& filename);

    /// Destructor.
    virtual ~MotionAdaptiveSpeedController();

    /// 设置 gains for the PID controller.
    void SetGains(double Kp, double Ki, double Kd) {
        m_Kp = Kp;
        m_Ki = Ki;
        m_Kd = Kd;
    }

    /// 返回 current speed.
    double GetCurrentSpeed() const { return m_speed; }

    /// Reset the PID controller.
    virtual void Reset(const MotionVehicle& vehicle);

    /// Advance the state of the PID controller.
    /// This function performs the required integration for the integral
    /// component of the PID controller and returns the calculated controller value.
    double Advance(const MotionVehicle& vehicle, 
                   double target_speed, 
                   double target_following_time,
                   double target_min_distance,
                   double current_distance,
                   double step
                   );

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
    double m_speed;  ///< current vehicle speed

    double m_Kp;  ///<
    double m_Ki;  ///< PID controller gains
    double m_Kd;  ///<

    double m_err;   ///< current error (signed distance to target point)
    double m_errd;  ///< error derivative
    double m_erri;  ///< integral of error

    utils::CSV_writer* m_csv;  ///< CSV_writer object for data collection
    bool m_collect;            ///< flag indicating whether or not data is being collected
};

/// @} vehicle_utils

}  // end namespace vehicle
}  // end namespace motion

#endif
