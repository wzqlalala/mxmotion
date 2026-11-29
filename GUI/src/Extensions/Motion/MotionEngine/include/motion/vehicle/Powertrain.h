#ifndef MOTION_POWERTRAIN_H
#define MOTION_POWERTRAIN_H

#include <vector>

#include "motion/core/Vector.h"
#include "motion/physics/Body.h"
#include "motion/physics/Shaft.h"

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/Chassis.h"
#include "motion/vehicle/Driveline.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_动力总成
/// @{

/// 基类 for a 动力总成 system.
class MOTION_VEHICLE_API MotionPowertrain : public MotionPart {
  public:
    /// Driving modes.
    enum class DriveMode {
        FORWARD,  ///< vehicle moving forward
        NEUTRAL,  ///< vehicle in neutral
        REVERSE   ///< vehicle moving backward
    };

    /// Transmission mode.
    enum class TransmissionMode {
        AUTOMATIC,  ///< automatic transmission
        MANUAL      ///< manual (manumatic) transmission
    };

    virtual ~MotionPowertrain() {}

    /// 返回 current engine speed.
    virtual double GetMotorSpeed() const = 0;

    /// 返回 current engine torque.
    virtual double GetMotorTorque() const = 0;

    /// 返回 value of slippage in the torque converter.
    virtual double GetTorqueConverterSlippage() const = 0;

    /// 返回 input torque to the torque converter.
    virtual double GetTorqueConverterInputTorque() const = 0;

    /// 返回 output torque from the torque converter.
    virtual double GetTorqueConverterOutputTorque() const = 0;

    /// 返回 torque converter output shaft speed.
    virtual double GetTorqueConverterOutputSpeed() const = 0;

    /// 返回 current transmission gear.
    /// A return value of 0 indicates reverse; a positive value indicates a forward gear.
    int GetCurrentTransmissionGear() const { return m_current_gear; }

    /// 返回 output torque from the 动力总成.
    /// This is the torque that is passed to a 车辆系统, thus providing the
    /// interface between the 动力总成 and vehicle co-simulation modules.
    virtual double GetOutputTorque() const = 0;

    /// 设置 drive mode.
    void SetDriveMode(DriveMode mode);

    /// 返回 current drive mode.
    DriveMode GetDriveMode() const { return m_drive_mode; }

    /// 设置 transmission mode (automatic or manual).
    /// Note that a derived 动力总成 class may ignore this is the selected mode is not supported.
    void SetTransmissionMode(TransmissionMode mode) { m_transmission_mode = mode; }

    /// 获取 current transmission mode.
    TransmissionMode GetTransmissionMode() const { return m_transmission_mode; }

    /// Shift up.
    void ShiftUp();

    /// Shift down.
    void ShiftDown();

    /// Shift to the specified gear.
    /// Note that reverse gear is index 0 and forward gears are index > 0.
    void SetGear(int gear);

  protected:
    MotionPowertrain(const std::string& name);

    virtual void InitializeInertiaProperties() override;
    virtual void UpdateInertiaProperties() override;

    /// Initialize this powertrain system by attaching it to an existing vehicle 底盘.
    /// A derived class override must first call this base class version.
    virtual void Initialize(std::shared_ptr<MotionChassis> chassis);

    /// 设置 transmission gear ratios (one or more forward gear ratios and a single reverse gear ratio).
    virtual void SetGearRatios(std::vector<double>& fwd, double& rev) = 0;

    /// Perform any action required on a gear shift (the new gear and gear ratio are available).
    virtual void OnGearShift() {}

    /// Perform any action required on placing the transmission in neutral.
    virtual void OnNeutralShift() {}

    /// Synchronize the state of this 动力总成 system at the current time.
    /// The 动力总成 system is provided the current driver throttle input, a value in the range [0,1].
    virtual void Synchronize(double time,                            ///< [in] current time
                             const DriverInputs& driver_inputs,  ///< [in] current driver inputs
                             double shaft_speed                      ///< [in] driveshaft speed
                             ) = 0;

    /// Advance the state of this 动力总成 system by the specified time step.
    virtual void Advance(double step) {}

    TransmissionMode m_transmission_mode;      ///< transmission mode (automatic or manual)
    DriveMode m_drive_mode;                    ///< drive mode (neutral, forward, or reverse)
    std::shared_ptr<MotionDriveline> m_传动系统;  ///< associated 传动系统 subsystem

    std::vector<double> m_gear_ratios;  ///< gear ratios (0: reverse, 1+: forward)
    int m_current_gear;                 ///< current transmission gear (0: reverse, 1+: forward)
    double m_current_gear_ratio;        ///< current gear ratio (positive for forward, negative for reverse)

  private:
    ////virtual void UpdateInertiaProperties() override final;

    friend class MotionWheeledVehicle;
    friend class MotionTrackedVehicle;
};

/// @} vehicle_动力总成

}  // end namespace vehicle
}  // end namespace motion

#endif
