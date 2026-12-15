#ifndef SEDAN_BRAKESIMPLE_H
#define SEDAN_BRAKESIMPLE_H

#include "motion/vehicle/wheeled_vehicle/brake/BrakeSimpleBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace sedan {

/// @addtogroup vehicle_模型s_sedan
/// @{

/// Simple Sedan brake subsystem (torque applied directly to the spindle joint).
class MOTION_MODELS_API Sedan_BrakeSimple : public MotionBrakeSimple {
  public:
    Sedan_BrakeSimple(const std::string& name);
    virtual ~Sedan_BrakeSimple() {}

    virtual double GetMaxBrakingTorque() override { return m_maxtorque; }

  private:
    static const double m_maxtorque;
};

/// @} vehicle_模型s_sedan

}  // end namespace sedan
}  // end namespace vehicle
}  // end namespace motion

#endif
