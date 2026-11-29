#ifndef MARDER_SIMPLE_DRIVELINE_H
#define MARDER_SIMPLE_DRIVELINE_H

#include "motion/vehicle/tracked_vehicle/driveline/SimpleTrackDrivelineBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace marder {

/// @addtogroup vehicle_模型s_marder
/// @{

/// Simple driveline 模型 for the Marder vehicle (purely kinematic).
class MOTION_MODELS_API Marder_SimpleDriveline : public MotionSimpleTrackDriveline {
  public:
    Marder_SimpleDriveline();
    ~Marder_SimpleDriveline() {}

    /// 返回 torque bias ratio for the differential.
    /// This is a simple 模型 of a Torsen limited-slip differential.
    virtual double GetDifferentialMaxBias() const override { return m_diff_maxBias; }

  private:
    static const double m_diff_maxBias;
};

/// @} vehicle_模型s_marder

}  // namespace marder
}  // end namespace vehicle
}  // end namespace motion

#endif
