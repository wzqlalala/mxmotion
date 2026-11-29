#ifndef GENERIC_BRAKESIMPLE_H
#define GENERIC_BRAKESIMPLE_H

#include "motion/vehicle/wheeled_vehicle/brake/BrakeSimpleBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace generic {

/// @addtogroup vehicle_模型s_generic
/// @{

/// Simple brake subsystem for the generic vehicle (torque applied directly to the spindle joint).
class MOTION_MODELS_API Generic_BrakeSimple : public MotionBrakeSimple {
  public:
    Generic_BrakeSimple(const std::string& name);
    ~Generic_BrakeSimple() {}

    virtual double GetMaxBrakingTorque() override { return m_maxtorque; }

  private:
    static const double m_maxtorque;
};

/// @} vehicle_模型s_generic

}  // end namespace generic
}  // end namespace vehicle
}  // end namespace motion

#endif
