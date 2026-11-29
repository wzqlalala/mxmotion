#ifndef MOTION_SIMPLE_CVT_POWERTRAIN_H
#define MOTION_SIMPLE_CVT_POWERTRAIN_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/Powertrain.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_动力总成
/// @{

/// Template for simplified 动力总成 model.
/// This model uses a trivial speed-torque curve, has no torque converter, and no transmission box.
/// As such, in automatic mode, it always uses the 1st forward gear ratio.
class MOTION_VEHICLE_API MotionSimpleCVTPowertrain : public MotionPowertrain {
  public:
    MotionSimpleCVTPowertrain(const std::string& name);

    virtual ~MotionSimpleCVTPowertrain() {}

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "SimpleCVTPowertrain"; }

    /// 返回 current engine speed.
    virtual double GetMotorSpeed() const override { return m_motorSpeed; }

    /// 返回 current engine torque.
    virtual double GetMotorTorque() const override { return m_motorTorque; }

    /// 返回 value of slippage in the torque converter.
    /// This simplified model does not have a torque converter.
    virtual double GetTorqueConverterSlippage() const override { return 0; }

    /// 返回 input torque to the torque converter.
    /// This simplified model does not have a torque converter.
    virtual double GetTorqueConverterInputTorque() const override { return 0; }

    /// 返回 output torque from the torque converter.
    /// This simplified model does not have a torque converter.
    virtual double GetTorqueConverterOutputTorque() const override { return 0; }

    /// 返回 torque converter output shaft speed.
    /// This simplified model does not have a torque converter.
    virtual double GetTorqueConverterOutputSpeed() const override { return 0; }

    /// 返回 output torque from the 动力总成.
    /// This is the torque that is passed to a 车辆系统, thus providing the
    /// interface between the 动力总成 and vehicle co-simulation modules.
    virtual double GetOutputTorque() const override { return m_shaftTorque; }

  protected:
    /// 返回 maximum motor torque.
    virtual double GetMaxTorque() const = 0;

    /// 返回 maximum motor power.
    virtual double GetMaxPower() const = 0;

    /// 返回 maximum motor speed (above which torque is 0).
    virtual double GetMaxSpeed() const = 0;

  private:
    /// Initialize the 动力总成 system.
    virtual void Initialize(std::shared_ptr<MotionChassis> chassis) override;

    /// Update the state of this 动力总成 system at the current time.
    /// The 动力总成 system is provided the current driver throttle input, a value in the range [0,1].
    virtual void Synchronize(double time,                            ///< [in] current time
                             const DriverInputs& driver_inputs,  ///< [in] current driver inputs
                             double shaft_speed                      ///< [in] driveshaft speed
                             ) override;

    /// Advance the state of this 动力总成 system by the specified time step.
    /// This function does nothing for this simplified 动力总成 model.
    virtual void Advance(double step) override {}

    double m_motorSpeed;
    double m_motorTorque;
    double m_shaftTorque;
    double m_critical_speed;
};

/// @} vehicle_动力总成

}  // end namespace vehicle
}  // end namespace motion

#endif
