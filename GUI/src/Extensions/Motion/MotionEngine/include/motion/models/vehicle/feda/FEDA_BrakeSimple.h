#ifndef FEDA_BRAKESIMPLE_H
#define FEDA_BRAKESIMPLE_H

#include "motion/vehicle/wheeled_vehicle/brake/BrakeSimpleBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace feda {

/// @addtogroup vehicle_模型s_feda
/// @{

/// Simple FEDA brake subsystem (torque applied directly to the spindle joint).
class MOTION_MODELS_API FEDA_BrakeSimple : public MotionBrakeSimple {
  public:
    FEDA_BrakeSimple(const std::string& name);
    virtual ~FEDA_BrakeSimple() {}

    virtual double GetMaxBrakingTorque() override { return m_maxtorque; }

  private:
    static const double m_maxtorque;
};

/// @} vehicle_模型s_feda

}  // namespace feda
}  // end namespace vehicle
}  // end namespace motion

#endif
