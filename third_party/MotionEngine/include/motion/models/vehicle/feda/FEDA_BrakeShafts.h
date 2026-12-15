#ifndef FEDA_BRAKE_SHAFTS_H
#define FEDA_BRAKE_SHAFTS_H

#include "motion/vehicle/wheeled_vehicle/brake/BrakeShaftsBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace feda {

/// @addtogroup vehicle_模型s_feda
/// @{

/// Shafts-based FED-alpha brake subsystem (uses a clutch between two shafts).
class MOTION_MODELS_API FEDA_BrakeShafts : public MotionBrakeShafts {
  public:
    FEDA_BrakeShafts(const std::string& name);
    ~FEDA_BrakeShafts() {}

    virtual double GetMaxBrakingTorque() override { return m_maxtorque; }
    virtual double GetShaftInertia() override { return m_shaft_inertia; }

  private:
    static const double m_maxtorque;
    static const double m_shaft_inertia;
};

/// @} vehicle_模型s_feda

}  // end namespace feda
}  // end namespace vehicle
}  // end namespace motion

#endif
