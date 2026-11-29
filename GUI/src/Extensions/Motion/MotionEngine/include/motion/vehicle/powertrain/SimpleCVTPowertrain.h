#ifndef SIMPLE_CVT_POWERTRAIN_H
#define SIMPLE_CVT_POWERTRAIN_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/powertrain/SimpleCVTPowertrainBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_动力总成
/// @{

/// Simple CVT-like 动力总成 subsystem (specified through JSON file).
class MOTION_VEHICLE_API SimpleCVTPowertrain : public MotionSimpleCVTPowertrain {
  public:
    SimpleCVTPowertrain(const std::string& filename);
    SimpleCVTPowertrain(const rapidjson::Document& d);
    ~SimpleCVTPowertrain() {}

    virtual void SetGearRatios(std::vector<double>& fwd, double& rev) override;

    virtual double GetMaxTorque() const override { return m_max_torque; }
    virtual double GetMaxPower() const override { return m_max_power; }
    virtual double GetMaxSpeed() const override { return m_max_speed; }

  private:
    virtual void Create(const rapidjson::Document& d) override;

    double m_fwd_gear_ratio;  // forward gear ratio (single gear transmission)
    double m_rev_gear_ratio;  // reverse gear ratio
    double m_max_torque;      // maximum motor torque
    double m_max_power;       // maximum motor power
    double m_max_speed;       // maximum engine speed
};

/// @} vehicle_动力总成

}  // end namespace vehicle
}  // end namespace motion

#endif
