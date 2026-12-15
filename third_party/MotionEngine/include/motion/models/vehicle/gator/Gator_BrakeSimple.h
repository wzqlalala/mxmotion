#ifndef GATOR_BRAKESIMPLE_H
#define GATOR_BRAKESIMPLE_H

#include "motion/vehicle/wheeled_vehicle/brake/BrakeSimpleBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace gator {

/// @addtogroup vehicle_模型s_gator
/// @{

/// Simple Gator brake subsystem (torque applied directly to the spindle joint).
class MOTION_MODELS_API Gator_BrakeSimple : public MotionBrakeSimple {
  public:
    Gator_BrakeSimple(const std::string& name);
    virtual ~Gator_BrakeSimple() {}

    virtual double GetMaxBrakingTorque() override { return m_maxtorque; }

  private:
    static const double m_maxtorque;
};

/// @} vehicle_模型s_gator

}  // end namespace gator
}  // end namespace vehicle
}  // end namespace motion

#endif
