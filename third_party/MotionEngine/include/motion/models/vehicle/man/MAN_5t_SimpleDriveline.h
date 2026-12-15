#ifndef MAN5T_SIMPLEDRIVELINE_H
#define MAN5T_SIMPLEDRIVELINE_H

#include "motion/vehicle/wheeled_vehicle/driveline/SimpleDrivelineBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace man {

/// @addtogroup vehicle_模型s_man
/// @{

/// Simple MAN 5t driveline subsystem (purely kinematic).
class MOTION_MODELS_API MAN_5t_SimpleDriveline : public MotionSimpleDriveline {
  public:
    MAN_5t_SimpleDriveline(const std::string& name);

    ~MAN_5t_SimpleDriveline() {}

    virtual double GetFrontTorqueFraction() const override { return m_front_torque_frac; }
    virtual double GetFrontDifferentialMaxBias() const override { return m_front_diff_bias; }
    virtual double GetRearDifferentialMaxBias() const override { return m_rear_diff_bias; }

  private:
    static const double m_front_torque_frac;
    static const double m_front_diff_bias;
    static const double m_rear_diff_bias;
};

/// @} vehicle_模型s_man

}  // namespace man
}  // end namespace vehicle
}  // end namespace motion

#endif
