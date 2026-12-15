#ifndef MOTION_DRIVER_STR_H
#define MOTION_DRIVER_STR_H

#include <string>
#include <vector>

#include "motion/vehicle/ApiVehicle.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_test_rig
/// @{

/// 基类 for a 悬架 test rig driver system.
/// A driver system must be able to report the current values of the inputs (left posts, right posts, 转向).
/// A concrete driver class must set the member variables m_displacementLeft, m_displacementRight, m_转向,
/// and - if possible - the rates of change for the displacements (otherwise left at their default value of 0).
class MOTION_VEHICLE_API MotionDriverSTR {
  public:
    virtual ~MotionDriverSTR() {}

    /// Get the driver 转向 input (in the range [-1,+1]).
    double GetSteering() const { return m_steering; }

    /// 获取 left post vertical displacement inputs (each in the range [-1,+1]).
    const std::vector<double>& GetDisplacementLeft() const { return m_displLeft; }

    /// 获取 right post vertical displacement inputs (each in the range [-1,+1]).
    const std::vector<double>& GetDisplacementRight() const { return m_displRight; }

    /// 获取 left post displacement rates of change.
    const std::vector<double>& GetDisplacementSpeedLeft() const { return m_displSpeedLeft; }

    /// 获取 right post displacement rates of change.
    const std::vector<double>& GetDisplacementSpeedRight() const { return m_displSpeedRight; }

    /// Return false while driver inputs are ignored (while the rig is reaching the ride height configuration) and true
    /// otherwise. In general, outputs from the test rig should only be collected while Started returns true.
    bool Started() const;

    /// Return true when driver stopped producing inputs.
    virtual bool Ended() const { return false; }

    /// Initialize output file for recording driver inputs.
    bool LogInit(const std::string& filename);

    /// Record the current driver inputs to the log file.
    bool Log(double time);

  protected:
    MotionDriverSTR();

    /// Initialize this driver system.
    virtual void Initialize(int naxles);

    /// Update the state of this driver system at the current time.
    virtual void Synchronize(double time);

    /// Get string message.
    virtual std::string GetInfoMessage() const { return ""; }

    /// 设置 value for the driver left post displacement input.
    void SetDisplacementLeft(int axle, double val, double min_val = -1, double max_val = 1);

    /// 设置 value for the driver right post displacement input.
    void SetDisplacementRight(int axle, double val, double min_val = -1, double max_val = 1);

    /// Set the value for the driver 转向 input.
    void SetSteering(double val, double min_val = -1, double max_val = 1);

    int m_naxles;                           ///< number of actuated axles
    std::vector<double> m_displLeft;        ///< current value of left post displacements
    std::vector<double> m_displRight;       ///< current value of right post displacements
    std::vector<double> m_displSpeedLeft;   ///< current value of left post displacement rates of change
    std::vector<double> m_displSpeedRight;  ///< current value of right post displacement rates of change
    double m_转向;                      ///< current value of 转向 input

    double m_delay;  ///< time delay before generating inputs

  private:
    double m_time;               ///< time of last synchronization
    std::string m_log_filename;  ///< name of output file for recording driver inputs

    friend class MotionSuspensionTestRig;
};

/// @} vehicle_wheeled_test_rig

}  // end namespace vehicle
}  // end namespace motion

#endif
