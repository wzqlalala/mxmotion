#ifndef HMMWV_SIMPLEDRIVELINE_H
#define HMMWV_SIMPLEDRIVELINE_H

#include "motion/vehicle/wheeled_vehicle/driveline/SimpleDrivelineBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace hmmwv {

/// @addtogroup vehicle_模型s_hmmwv
/// @{

/// Simple HMMWV driveline subsystem (purely kinematic).
class MOTION_MODELS_API HMMWV_SimpleDriveline : public MotionSimpleDriveline {
  public:
    HMMWV_SimpleDriveline(const std::string& name);

    ~HMMWV_SimpleDriveline() {}

    virtual double GetFrontTorqueFraction() const override { return m_front_torque_frac; }
    virtual double GetFrontDifferentialMaxBias() const override { return m_front_diff_bias; }
    virtual double GetRearDifferentialMaxBias() const override { return m_rear_diff_bias; }

  private:
    static const double m_front_torque_frac;
    static const double m_front_diff_bias;
    static const double m_rear_diff_bias;
};

/// @} vehicle_模型s_hmmwv

}  // end namespace hmmwv
}  // end namespace vehicle
}  // end namespace motion

#endif
