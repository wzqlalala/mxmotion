#ifndef GENERIC_SIMPLEMAPPOWERTRAIN_H
#define GENERIC_SIMPLEMAPPOWERTRAIN_H

#include "motion/vehicle/Vehicle.h"
#include "motion/vehicle/Powertrain.h"
#include "motion/core/CubicSpline.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace generic {

/// @addtogroup vehicle_模型s_generic
/// @{

/// Custom powertrain 模型 for a generic vehicle.
/// Note that this does not use one of the Motion::vehicle templates, but rather inherits directly
/// from MotionPowertrain.
class MOTION_MODELS_API Generic_SimpleMapPowertrain : public MotionPowertrain {
  public:
    Generic_SimpleMapPowertrain(const std::string& name);

    ~Generic_SimpleMapPowertrain() {}

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "Generic_SimpleMapPowertrain"; }

    /// 返回 current engine speed.
    virtual double GetMotorSpeed() const override { return m_motorSpeed; }

    /// 返回 current engine torque.
    virtual double GetMotorTorque() const override { return m_motorTorque; }

    /// 返回 value of slippage in the torque converter.
    /// This simplified 模型 does not have a torque converter.
    virtual double GetTorqueConverterSlippage() const override { return 0; }

    /// 返回 input torque to the torque converter.
    /// This simplified 模型 does not have a torque converter.
    virtual double GetTorqueConverterInputTorque() const override { return 0; }

    /// 返回 output torque from the torque converter.
    /// This simplified 模型 does not have a torque converter.
    virtual double GetTorqueConverterOutputTorque() const override { return 0; }

    /// 返回 torque converter output shaft speed.
    /// This simplified 模型 does not have a torque converter.
    virtual double GetTorqueConverterOutputSpeed() const override { return 0; }

    /// 返回 output torque from the powertrain.
    /// This is the torque that is passed to a vehicle system, thus providing the
    /// interface between the powertrain and vehicle co-simulation modules.
    /// Since a ShaftsPowertrain is directly connected to the vehicle's driveline,
    /// this function returns 0.
    virtual double GetOutputTorque() const override { return m_shaftTorque; }

  private:
    /// Update the state of this powertrain system at the current time.
    /// The powertrain system is provided the current driver throttle input, a value in the range [0,1].
    virtual void Synchronize(double time,                        ///< [in] current time
                             const DriverInputs& driver_inputs,  ///< [in] current driver inputs
                             double shaft_speed                  ///< [in] driveshaft speed
                             ) override;

    /// Advance the state of this powertrain system by the specified time step.
    /// This function does nothing for this simplified powertrain 模型.
    virtual void Advance(double step) override {}

    /// 设置 transmission gear ratios (one or more forward gear ratios and a single reverse gear ratio).
    virtual void SetGearRatios(std::vector<double>& fwd, double& rev) override;

    double m_motorSpeed;
    double m_motorTorque;
    double m_shaftTorque;

    MotionCubicSpline m_zeroThrottleMap;
    MotionCubicSpline m_fullThrottleMap;
};

/// @} vehicle_模型s_generic

}  // end namespace generic
}  // end namespace vehicle
}  // end namespace motion

#endif
