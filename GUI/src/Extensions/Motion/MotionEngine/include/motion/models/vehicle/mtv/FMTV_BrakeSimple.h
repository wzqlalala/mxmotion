#ifndef FMTV_BRAKESIMPLE_H
#define FMTV_BRAKESIMPLE_H

#include "motion/vehicle/wheeled_vehicle/brake/BrakeSimpleBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace fmtv {

/// @addtogroup vehicle_模型s_fmtv
/// @{

/// FMTV simple brake subsystem (torque applied directly to the spindle joint).
class MOTION_MODELS_API FMTV_BrakeSimple : public MotionBrakeSimple {
  public:
    FMTV_BrakeSimple(const std::string& name);
    ~FMTV_BrakeSimple() {}

    virtual double GetMaxBrakingTorque() override { return m_maxtorque; }

  private:
    static const double m_maxtorque;
};

/// @} vehicle_模型s_fmtv

}  // namespace fmtv
}  // end namespace vehicle
}  // end namespace motion

#endif
