#ifndef SEDAN_BRAKE_SHAFTS_H
#define SEDAN_BRAKE_SHAFTS_H

#include "motion/vehicle/wheeled_vehicle/brake/BrakeShaftsBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace sedan {

/// @addtogroup vehicle_模型s_sedan
/// @{

/// Shafts-based Sedan brake subsystem (uses a clutch between two shafts).
class MOTION_MODELS_API Sedan_BrakeShafts : public MotionBrakeShafts {
  public:
    Sedan_BrakeShafts(const std::string& name);
    ~Sedan_BrakeShafts() {}

    virtual double GetMaxBrakingTorque() override { return m_maxtorque; }
    virtual double GetShaftInertia() override { return m_shaft_inertia; }

  private:
    static const double m_maxtorque;
    static const double m_shaft_inertia;
};

/// @} vehicle_模型s_sedan

}  // end namespace sedan
}  // end namespace vehicle
}  // end namespace motion

#endif
