#ifndef UAZBUS_BRAKE_SHAFTS_H
#define UAZBUS_BRAKE_SHAFTS_H

#include "motion/vehicle/wheeled_vehicle/brake/BrakeShaftsBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace uaz {

/// @addtogroup vehicle_模型s_uaz
/// @{

/// Shafts-based UAZ front brake subsystem (uses a clutch between two shafts).
class MOTION_MODELS_API UAZBUS_BrakeShaftsFront : public MotionBrakeShafts {
  public:
    UAZBUS_BrakeShaftsFront(const std::string& name);
    ~UAZBUS_BrakeShaftsFront() {}

    virtual double GetMaxBrakingTorque() override { return m_maxtorque; }
    virtual double GetShaftInertia() override { return m_shaft_inertia; }

  private:
    static const double m_maxtorque;
    static const double m_shaft_inertia;
};

/// Shafts-based UAZ rear brake subsystem (uses a clutch between two shafts).
class MOTION_MODELS_API UAZBUS_BrakeShaftsRear : public MotionBrakeShafts {
  public:
    UAZBUS_BrakeShaftsRear(const std::string& name);
    ~UAZBUS_BrakeShaftsRear() {}

    virtual double GetMaxBrakingTorque() override { return m_maxtorque; }
    virtual double GetShaftInertia() override { return m_shaft_inertia; }

  private:
    static const double m_maxtorque;
    static const double m_shaft_inertia;
};

/// @} vehicle_模型s_uaz

}  // end namespace uaz
}  // end namespace vehicle
}  // end namespace motion

#endif
