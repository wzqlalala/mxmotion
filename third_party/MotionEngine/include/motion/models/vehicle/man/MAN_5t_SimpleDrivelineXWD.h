#ifndef MAN5T_SIMPLEDRIVELINE_XWD_H
#define MAN5T_SIMPLEDRIVELINE_XWD_H

#include "motion/vehicle/wheeled_vehicle/driveline/SimpleDrivelineXWDBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace man {

/// @addtogroup vehicle_模型s_man
/// @{

/// Simple MAN 5t driveline subsystem (purely kinematic).
class MOTION_MODELS_API MAN_5t_SimpleDrivelineXWD : public MotionSimpleDrivelineXWD {
  public:
    MAN_5t_SimpleDrivelineXWD(const std::string& name);

    ~MAN_5t_SimpleDrivelineXWD() {}

    virtual double GetDifferentialMaxBias() const override { return m_diff_bias; }

  private:
    static const double m_diff_bias;
};

/// @} vehicle_模型s_man

}  // namespace man
}  // end namespace vehicle
}  // end namespace motion

#endif
