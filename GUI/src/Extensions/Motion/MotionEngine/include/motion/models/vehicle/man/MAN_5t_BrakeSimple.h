#ifndef MAN5T_BRAKESIMPLE_H
#define MAN5T_BRAKESIMPLE_H

#include "motion/vehicle/wheeled_vehicle/brake/BrakeSimpleBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace man {

/// @addtogroup vehicle_模型s_man
/// @{

/// Simple MAN brake subsystem (torque applied directly to the spindle joint).
class MOTION_MODELS_API MAN_5t_BrakeSimple : public MotionBrakeSimple {
  public:
    MAN_5t_BrakeSimple(const std::string& name);
    virtual ~MAN_5t_BrakeSimple() {}

    virtual double GetMaxBrakingTorque() override { return m_maxtorque; }

  private:
    static const double m_maxtorque;
};

/// @} vehicle_模型s_man

}  // namespace man
}  // end namespace vehicle
}  // end namespace motion

#endif
