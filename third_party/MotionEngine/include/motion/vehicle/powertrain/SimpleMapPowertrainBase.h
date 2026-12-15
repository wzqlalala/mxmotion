#ifndef MOTION_SIMPLEMAP_POWERTRAIN_H
#define MOTION_SIMPLEMAP_POWERTRAIN_H

#include <utility>

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/Powertrain.h"

#include "motion/functions/Function_Recorder.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_动力总成
/// @{

/// Template for simple 动力总成 model based on speed-torque engine maps.
/// This model has no torque converter and can have either a manual or an automatic transmission.
/// It accepts a single reverse gear and any number of forward gears.
/// In automatic mode, gear shifting is done based on specified ideal shift points.
class MOTION_VEHICLE_API MotionSimpleMapPowertrain : public MotionPowertrain {
  public:
    // Construct the 动力总成 model, by default with an automatic transmission.
    MotionSimpleMapPowertrain(const std::string& name);

    virtual ~MotionSimpleMapPowertrain() {}

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "SimpleMapPowertrain"; }

    /// 返回 current engine speed.
    virtual double GetMotorSpeed() const override { return m_motor_speed; }

    /// 返回 current total engine torque.
    virtual double GetMotorTorque() const override { return m_motor_torque; }

    /// 返回 current engine resistance torque.
    double GetMotorResistance() const;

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
    virtual double GetOutputTorque() const override { return m_shaft_torque; }

  protected:
    /// Specify maximum engine speed.
    virtual double GetMaxEngineSpeed() = 0;

    /// 设置 engine speed-torque maps.
    /// A concrete class must add the speed-torque points to the provided maps, using the
    /// MotionFunction_Recorder::AddPoint() function.
    virtual void SetEngineTorqueMaps(MotionFunction_Recorder& map0,  ///< [out] engine map at zero throttle
                                     MotionFunction_Recorder& mapF   ///< [out] engine map at full throttle
                                     ) = 0;

    /// 设置 ideal shift points for automatic gear shifting.
    /// For each forward gear, specify a pair (min, max) with the minimum and maximum engine speed for shifting (down
    /// and up, respectively).
    virtual void SetShiftPoints(
        std::vector<std::pair<double, double>>& shift_bands  ///< [out] down-shift/up-shift points
        ) = 0;

    /// Set coefficients for motor resistance.
    /// The motor resistance is calculated as: resistance_torque = c0 + c1 * m_motor_speed.
    /// This default implementation sets both coefficients to zero (no motor resistance).
    virtual void SetMotorResistanceCoefficients(double& c0, double& c1) {}

  private:
    /// Initialize the 动力总成 system.
    virtual void Initialize(std::shared_ptr<MotionChassis> chassis) override;

    /// Update the state of this 动力总成 system at the current time.
    /// The 动力总成 system is provided the current driver throttle input, a value in the range [0,1].
    virtual void Synchronize(double time,                        ///< [in] current time
                             const DriverInputs& driver_inputs,  ///< [in] current driver inputs
                             double shaft_speed                  ///< [in] driveshaft speed
                             ) override;

    /// Advance the state of this 动力总成 system by the specified time step.
    /// This function does nothing for this simplified 动力总成 model.
    virtual void Advance(double step) override {}

    double m_motor_speed;   ///< current engine speed
    double m_motor_torque;  ///< current engine torque
    double m_shaft_torque;  ///< current driveshaft torque

    std::vector<std::pair<double, double>> m_shift_points;  ///< ideal shift points

    MotionFunction_Recorder m_zero_throttle_map;  ///< engine map at zero throttle
    MotionFunction_Recorder m_full_throttle_map;  ///< engine map at full throttle

    double m_motor_resistance_c0;  ///< coefficient for motor resistance
    double m_motor_resistance_c1;  ///< coefficient for motor resistance
};

/// @} vehicle_动力总成

}  // end namespace vehicle
}  // end namespace motion

#endif
