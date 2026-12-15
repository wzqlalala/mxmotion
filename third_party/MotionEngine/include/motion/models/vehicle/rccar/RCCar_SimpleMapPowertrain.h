#ifndef RCCAR_SIMPLEMAP_POWERTRAIN_H
#define RCCAR_SIMPLEMAP_POWERTRAIN_H

#include "motion/vehicle/powertrain/SimpleMapPowertrainBase.h"

#include "motion/models/ApiModels.h"

using namespace motion::vehicle;
using namespace motion;

namespace motion {
namespace vehicle {
namespace rccar {

/// @addtogroup vehicle_模型s_rccar
/// @{

/// Simple RCCar powertrain subsystem (based on engine speed-torque maps).
class MOTION_MODELS_API RCCar_SimpleMapPowertrain : public motion::vehicle::MotionSimpleMapPowertrain {
  public:
    RCCar_SimpleMapPowertrain(const std::string& name);

    /// Specify maximum engine speed.
    virtual double GetMaxEngineSpeed() override;

    /// Set coefficients for motor resistance.
    virtual void SetMotorResistanceCoefficients(double& c0, double& c1) override;

    /// 设置 engine speed-torque maps.
    /// A concrete class must add the speed-torque points to the provided maps,
    /// using the MotionFunction_Recorder::AddPoint() function.
    virtual void SetEngineTorqueMaps(MotionFunction_Recorder& map0,  ///< [out] engine map at zero throttle
                                     MotionFunction_Recorder& mapF   ///< [out] engine map at full throttle
                                     ) override;

    /// 设置 transmission gear ratios (one or more forward gear ratios and a single reverse gear ratio).
    virtual void SetGearRatios(std::vector<double>& fwd, double& rev) override;

    /// 设置 ideal shift points for automatic gear shifting.
    /// For each forward gear, specify a pair (min, max) with the minimum and
    /// maximum engine speed for shifting (down and up, respectively).
    virtual void SetShiftPoints(
        std::vector<std::pair<double, double>>& shift_bands  ///< [out] down-shift/up-shift points
        ) override;

  private:
    double m_voltage_ratio;
    double m_Kv_rating;
    double m_supply_voltage;
    double m_stall_torque;
    double m_motor_resistance_c0;
    double m_motor_resistance_c1;

    friend class RCCar;
};

/// @} vehicle_模型s_rccar

}  // end namespace rccar
}  // namespace vehicle
}  // namespace motion

#endif
