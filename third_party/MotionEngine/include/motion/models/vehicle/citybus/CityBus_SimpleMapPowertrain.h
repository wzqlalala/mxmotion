#ifndef CITYBUS_SIMPLEMAP_POWERTRAIN_H
#define CITYBUS_SIMPLEMAP_POWERTRAIN_H

#include "motion/vehicle/powertrain/SimpleMapPowertrainBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace citybus {

/// @addtogroup vehicle_模型s_citybus
/// @{

/// Simple CityBus powertrain subsystem (based on engine speed-torque maps).
class MOTION_MODELS_API CityBus_SimpleMapPowertrain : public MotionSimpleMapPowertrain {
  public:
    CityBus_SimpleMapPowertrain(const std::string& name);

    /// Specify maximum engine speed.
    virtual double GetMaxEngineSpeed() override;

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
};

/// @} vehicle_模型s_citybus

}  // end namespace citybus
}  // end namespace vehicle
}  // end namespace motion

#endif
