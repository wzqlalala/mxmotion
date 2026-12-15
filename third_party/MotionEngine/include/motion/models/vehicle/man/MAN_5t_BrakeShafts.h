#ifndef MAN5T_BRAKE_SHAFTS_H
#define MAN5T_BRAKE_SHAFTS_H

#include "motion/vehicle/wheeled_vehicle/brake/BrakeShaftsBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace man {

/// @addtogroup vehicle_模型s_man
/// @{

/// Shafts-based MAN brake subsystem (uses a clutch between two shafts).
class MOTION_MODELS_API MAN_5t_BrakeShafts : public MotionBrakeShafts {
  public:
    MAN_5t_BrakeShafts(const std::string& name);
    ~MAN_5t_BrakeShafts() {}

    virtual double GetMaxBrakingTorque() override { return m_maxtorque; }
    virtual double GetShaftInertia() override { return m_shaft_inertia; }

  private:
    static const double m_maxtorque;
    static const double m_shaft_inertia;
};

/// @} vehicle_模型s_man

}  // end namespace man
}  // end namespace vehicle
}  // end namespace motion

#endif
