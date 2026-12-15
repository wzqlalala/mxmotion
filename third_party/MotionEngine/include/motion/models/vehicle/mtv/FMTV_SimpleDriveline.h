#ifndef FMTV_SIMPLEDRIVELINE_H
#define FMTV_SIMPLEDRIVELINE_H

#include "motion/vehicle/wheeled_vehicle/driveline/SimpleDrivelineBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace fmtv {

/// @addtogroup vehicle_模型s_fmtv
/// @{

/// Simple FMTV driveline subsystem (purely kinematic).
class MOTION_MODELS_API FMTV_SimpleDriveline : public MotionSimpleDriveline {
  public:
    FMTV_SimpleDriveline(const std::string& name);

    ~FMTV_SimpleDriveline() {}

    virtual double GetFrontTorqueFraction() const override { return m_front_torque_frac; }
    virtual double GetFrontDifferentialMaxBias() const override { return m_front_diff_bias; }
    virtual double GetRearDifferentialMaxBias() const override { return m_rear_diff_bias; }

  private:
    static const double m_front_torque_frac;
    static const double m_front_diff_bias;
    static const double m_rear_diff_bias;
};

/// @} vehicle_模型s_fmtv

}  // namespace fmtv
}  // end namespace vehicle
}  // end namespace motion

#endif
