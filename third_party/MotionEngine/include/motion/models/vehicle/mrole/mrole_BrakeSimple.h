#ifndef MROLE_BRAKESIMPLE_H
#define MROLE_BRAKESIMPLE_H

#include "motion/vehicle/wheeled_vehicle/brake/BrakeSimpleBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace mrole {

/// @addtogroup vehicle_模型s_mrole
/// @{

/// Simple mrole brake subsystem (torque applied directly to the spindle joint).
class MOTION_MODELS_API mrole_BrakeSimple : public MotionBrakeSimple {
  public:
    mrole_BrakeSimple(const std::string& name);
    virtual ~mrole_BrakeSimple() {}

    virtual double GetMaxBrakingTorque() override { return m_maxtorque; }

  private:
    static const double m_maxtorque;
};

/// @} vehicle_模型s_mrole

}  // namespace mrole
}  // end namespace vehicle
}  // end namespace motion

#endif
