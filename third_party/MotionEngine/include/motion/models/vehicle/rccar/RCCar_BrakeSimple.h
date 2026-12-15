#ifndef RCCAR_BRAKESIMPLE_H
#define RCCAR_BRAKESIMPLE_H

#include "motion/vehicle/wheeled_vehicle/brake/BrakeSimpleBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace rccar {

/// @addtogroup vehicle_模型s_rccar
/// @{

/// Simple RCCar brake subsystem (torque applied directly to the spindle joint).
class MOTION_MODELS_API RCCar_BrakeSimple : public motion::vehicle::MotionBrakeSimple {
  public:
    RCCar_BrakeSimple(const std::string& name);
    virtual ~RCCar_BrakeSimple() {}

    virtual double GetMaxBrakingTorque() override { return m_maxtorque; }

  private:
    static const double m_maxtorque;
};

/// @} vehicle_模型s_rccar

}  // namespace rccar
}  // namespace vehicle
}  // namespace motion

#endif
