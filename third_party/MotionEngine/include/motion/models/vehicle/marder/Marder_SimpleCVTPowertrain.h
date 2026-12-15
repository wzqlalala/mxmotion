#ifndef MARDER_SIMPLECVTPOWERTRAIN_H
#define MARDER_SIMPLECVTPOWERTRAIN_H

#include "motion/vehicle/Vehicle.h"
#include "motion/vehicle/powertrain/SimpleCVTPowertrainBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace marder {

/// @addtogroup vehicle_模型s_marder
/// @{

/// Simple CVT powertrain 模型 for the M113 vehicle (purely kinematic).
class MOTION_MODELS_API Marder_SimpleCVTPowertrain : public MotionSimpleCVTPowertrain {
  public:
    Marder_SimpleCVTPowertrain(const std::string& name);

    ~Marder_SimpleCVTPowertrain() {}

    virtual void SetGearRatios(std::vector<double>& fwd, double& rev) override;
    virtual double GetMaxTorque() const override { return m_max_torque; }
    virtual double GetMaxPower() const override { return m_max_power; }
    virtual double GetMaxSpeed() const override { return m_max_speed; }

  private:
    static const double m_fwd_gear_ratio;  // forward gear ratio (single gear transmission)
    static const double m_rev_gear_ratio;  // reverse gear ratio
    static const double m_max_torque;      // maximum motor torque
    static const double m_max_power;       // maximum motor power
    static const double m_max_speed;       // maximum engine speed
};

/// @} vehicle_模型s_marder

}  // end namespace marder
}  // end namespace vehicle
}  // end namespace motion

#endif
