#ifndef HMMWV_BRAKE_SHAFTS_H
#define HMMWV_BRAKE_SHAFTS_H

#include "motion/vehicle/wheeled_vehicle/brake/BrakeShaftsBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace hmmwv {

/// @addtogroup vehicle_模型s_hmmwv
/// @{

/// Shafts-based HMMWV brake subsystem (uses a clutch between two shafts).
class MOTION_MODELS_API HMMWV_BrakeShafts : public MotionBrakeShafts {
  public:
    HMMWV_BrakeShafts(const std::string& name);
    ~HMMWV_BrakeShafts() {}

    virtual double GetMaxBrakingTorque() override { return m_maxtorque; }
    virtual double GetShaftInertia() override { return m_shaft_inertia; }

  private:
    static const double m_maxtorque;
    static const double m_shaft_inertia;
};

/// @} vehicle_模型s_hmmwv

}  // end namespace hmmwv
}  // end namespace vehicle
}  // end namespace motion

#endif
