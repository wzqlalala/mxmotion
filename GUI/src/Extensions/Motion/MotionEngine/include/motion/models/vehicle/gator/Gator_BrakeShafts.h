#ifndef GATOR_BRAKE_SHAFTS_H
#define GATOR_BRAKE_SHAFTS_H

#include "motion/vehicle/wheeled_vehicle/brake/BrakeShaftsBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace gator {

/// @addtogroup vehicle_模型s_gator
/// @{

/// Shafts-based Gator brake subsystem (uses a clutch between two shafts).
class MOTION_MODELS_API Gator_BrakeShafts : public MotionBrakeShafts {
  public:
    Gator_BrakeShafts(const std::string& name);
    ~Gator_BrakeShafts() {}

    virtual double GetMaxBrakingTorque() override { return m_maxtorque; }
    virtual double GetShaftInertia() override { return m_shaft_inertia; }

  private:
    static const double m_maxtorque;
    static const double m_shaft_inertia;
};

/// @} vehicle_模型s_gator

}  // end namespace gator
}  // end namespace vehicle
}  // end namespace motion

#endif
