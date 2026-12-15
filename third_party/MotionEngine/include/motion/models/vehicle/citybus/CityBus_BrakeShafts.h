#ifndef CITYBUS_BRAKE_SHAFTS_H
#define CITYBUS_BRAKE_SHAFTS_H

#include "motion/vehicle/wheeled_vehicle/brake/BrakeShaftsBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace citybus {

/// @addtogroup vehicle_模型s_citybus
/// @{

/// Shafts-based CityBus brake subsystem (uses a clutch between two shafts).
class MOTION_MODELS_API CityBus_BrakeShafts : public MotionBrakeShafts {
  public:
    CityBus_BrakeShafts(const std::string& name);
    ~CityBus_BrakeShafts() {}

    virtual double GetMaxBrakingTorque() override { return m_maxtorque; }
    virtual double GetShaftInertia() override { return m_shaft_inertia; }

  private:
    static const double m_maxtorque;
    static const double m_shaft_inertia;
};

/// @} vehicle_模型s_citybus

}  // end namespace citybus
}  // end namespace vehicle
}  // end namespace motion

#endif
