#ifndef GATOR_SIMPLEPOWERTRAIN_H
#define GATOR_SIMPLEPOWERTRAIN_H

#include "motion/vehicle/Vehicle.h"
#include "motion/vehicle/Powertrain.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace gator {

/// @addtogroup vehicle_模型s_gator
/// @{

/// Simple Gator powertrain subsystem (DC motor linear torque-speed characteristic).
class MOTION_MODELS_API Gator_SimplePowertrain : public MotionPowertrain {
  public:
    Gator_SimplePowertrain(const std::string& name);
    ~Gator_SimplePowertrain() {}

    virtual std::string GetTemplateName() const override { return "SimplePowertrain"; }
    virtual double GetMotorSpeed() const override { return m_motorSpeed; }
    virtual double GetMotorTorque() const override { return m_motorTorque; }
    virtual double GetTorqueConverterSlippage() const override { return 0; }
    virtual double GetTorqueConverterInputTorque() const override { return 0; }
    virtual double GetTorqueConverterOutputTorque() const override { return 0; }
    virtual double GetTorqueConverterOutputSpeed() const override { return 0; }
    virtual double GetOutputTorque() const override { return m_shaftTorque; }

  private:
    virtual void Synchronize(double time, const DriverInputs& driver_inputs, double shaft_speed) override;
    virtual void SetGearRatios(std::vector<double>& fwd, double& rev) override;

    double m_motorSpeed;
    double m_motorTorque;
    double m_shaftTorque;

    static const double m_fwd_gear_ratio;  // forward gear ratio (single gear transmission)
    static const double m_rev_gear_ratio;  // reverse gear ratio
    static const double m_max_torque;      // maximum motor torque
    static const double m_max_speed;       // maximum motor speed
};

/// @} vehicle_模型s_gator

}  // end namespace gator
}  // end namespace vehicle
}  // end namespace motion

#endif
