#ifndef KRAZ_TRAILER_BRAKE_H
#define KRAZ_TRAILER_BRAKE_H

#include "motion/vehicle/wheeled_vehicle/brake/BrakeSimpleBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace kraz {

/// @addtogroup vehicle_模型s_kraz
/// @{

/// Simple Kraz trailer brake subsystem (torque applied directly to the spindle joint).
class MOTION_MODELS_API Kraz_trailer_Brake : public MotionBrakeSimple {
  public:
    Kraz_trailer_Brake(const std::string& name);
    ~Kraz_trailer_Brake() {}

    virtual double GetMaxBrakingTorque() override { return m_maxtorque; }

  private:
    static const double m_maxtorque;
};

/// @} vehicle_模型s_kraz

}  // end namespace kraz
}  // end namespace vehicle
}  // end namespace motion

#endif
