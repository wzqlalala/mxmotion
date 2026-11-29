#ifndef GENERIC_SIMPLEPOWERTRAIN_H
#define GENERIC_SIMPLEPOWERTRAIN_H

#include "motion/vehicle/powertrain/SimplePowertrainBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace generic {

/// @addtogroup vehicle_模型s_generic
/// @{

/// Simple powertrain 模型 for the generic vehicle (purely kinematic).
class MOTION_MODELS_API Generic_SimplePowertrain : public MotionSimplePowertrain {
  public:
    Generic_SimplePowertrain(const std::string& name);
    ~Generic_SimplePowertrain() {}

    virtual void SetGearRatios(std::vector<double>& fwd, double& rev) override;
    virtual double GetMaxTorque() const override { return m_max_torque; }
    virtual double GetMaxSpeed() const override { return m_max_speed; }

  private:
    static const double m_max_torque;
    static const double m_max_speed;
    static const double m_fwd_gear_ratio;
    static const double m_rev_gear_ratio;
};

/// @} vehicle_模型s_generic

}  // end namespace generic
}  // end namespace vehicle
}  // end namespace motion

#endif
