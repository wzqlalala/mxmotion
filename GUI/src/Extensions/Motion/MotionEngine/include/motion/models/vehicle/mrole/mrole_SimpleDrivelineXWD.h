#ifndef MROLE_SIMPLEDRIVELINE_XWD_H
#define MROLE_SIMPLEDRIVELINE_XWD_H

#include "motion/vehicle/wheeled_vehicle/driveline/SimpleDrivelineXWDBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace mrole {

/// @addtogroup vehicle_模型s_mrole
/// @{

/// Simple MAN 5t driveline subsystem (purely kinematic).
class MOTION_MODELS_API mrole_SimpleDrivelineXWD : public MotionSimpleDrivelineXWD {
  public:
    mrole_SimpleDrivelineXWD(const std::string& name);

    ~mrole_SimpleDrivelineXWD() {}

    virtual double GetDifferentialMaxBias() const override { return m_diff_bias; }

  private:
    static const double m_diff_bias;
};

/// @} vehicle_模型s_mrole

}  // namespace mrole
}  // end namespace vehicle
}  // end namespace motion

#endif
