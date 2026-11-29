#ifndef MROLE_BRAKE_SHAFTS_H
#define MROLE_BRAKE_SHAFTS_H

#include "motion/vehicle/wheeled_vehicle/brake/BrakeShaftsBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace mrole {

/// @addtogroup vehicle_模型s_mrole
/// @{

/// Shafts-based mrole brake subsystem (uses a clutch between two shafts).
class MOTION_MODELS_API mrole_BrakeShafts : public MotionBrakeShafts {
  public:
    mrole_BrakeShafts(const std::string& name);
    ~mrole_BrakeShafts() {}

    virtual double GetMaxBrakingTorque() override { return m_maxtorque; }
    virtual double GetShaftInertia() override { return m_shaft_inertia; }

  private:
    static const double m_maxtorque;
    static const double m_shaft_inertia;
};

/// @} vehicle_模型s_mrole

}  // namespace mrole
}  // end namespace vehicle
}  // end namespace motion

#endif
