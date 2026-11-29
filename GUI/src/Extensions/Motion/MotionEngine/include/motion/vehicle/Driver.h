#ifndef MOTION_DRIVER_H
#define MOTION_DRIVER_H

#include <string>

#include "motion/physics/System.h"

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/Vehicle.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_driver
/// @{

/// 基类 for a vehicle driver system.
/// A driver system must be able to report the current values of the inputs
/// (throttle, 转向, braking). A concrete driver class must set the member
/// variables m_throttle, m_转向, and m_braking.
class MOTION_VEHICLE_API MotionDriver {
  public:
    /// Construct a driver subsystem associated with the given vehicle.
    MotionDriver(MotionVehicle& vehicle);

    virtual ~MotionDriver() {}

    /// 获取 driver throttle input (in the range [0,1])
    double GetThrottle() const { return m_throttle; }

    /// Get the driver 转向 input (in the range [-1,+1])
    double GetSteering() const { return m_steering; }

    /// 获取 driver braking input (in the range [0,1])
    double GetBraking() const { return m_braking; }

    /// 获取一个ll current inputs at once.
    DriverInputs GetInputs() const;

    /// Initialize this driver system.
    virtual void Initialize() {}

    /// Update the state of this driver system at the current time.
    virtual void Synchronize(double time) {}

    /// Advance the state of this driver system by the specified time step.
    virtual void Advance(double step) {}

    /// Initialize output file for recording driver inputs.
    bool LogInit(const std::string& filename);

    /// Record the current driver inputs to the log file.
    bool Log(double time);

    /// Overwrite the value for the driver 转向 input.
    void SetSteering(double val, double min_val = -1, double max_val = 1);

    /// Overwrite the value for the driver throttle input.
    void SetThrottle(double val, double min_val = 0, double max_val = 1);

    /// Overwrite the value for the driver braking input.
    void SetBraking(double val, double min_val = 0, double max_val = 1);

  protected:
    MotionVehicle& m_vehicle;  ///< reference to associated vehicle
    double m_throttle;     ///< current value of throttle input
    double m_转向;     ///< current value of 转向 input
    double m_braking;      ///< current value of braking input

  private:
    std::string m_log_filename;  ///< name of output file for recording driver inputs
};

/// @} vehicle_driver

}  // end namespace vehicle
}  // end namespace motion

#endif
