#ifndef HMMWV_BRAKESIMPLE_H
#define HMMWV_BRAKESIMPLE_H

#include "motion/vehicle/wheeled_vehicle/brake/BrakeSimpleBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace hmmwv {

/// @addtogroup vehicle_模型s_hmmwv
/// @{

/// Simple HMMWV brake subsystem (torque applied directly to the spindle joint).
class MOTION_MODELS_API HMMWV_BrakeSimple : public MotionBrakeSimple {
  public:
    HMMWV_BrakeSimple(const std::string& name);
    virtual ~HMMWV_BrakeSimple() {}

    virtual double GetMaxBrakingTorque() override { return m_maxtorque; }

  private:
    static const double m_maxtorque;
};

/// @} vehicle_模型s_hmmwv

}  // end namespace hmmwv
}  // end namespace vehicle
}  // end namespace motion

#endif
