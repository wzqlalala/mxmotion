#ifndef M113_SIMPLE_DRIVELINE_H
#define M113_SIMPLE_DRIVELINE_H

#include "motion/vehicle/tracked_vehicle/driveline/SimpleTrackDrivelineBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace m113 {

/// @addtogroup vehicle_模型s_m113
/// @{

/// Simple driveline 模型 for the M113 vehicle (purely kinematic).
class MOTION_MODELS_API M113_SimpleDriveline : public MotionSimpleTrackDriveline {
  public:
    M113_SimpleDriveline();
    ~M113_SimpleDriveline() {}

    /// 返回 torque bias ratio for the differential.
    /// This is a simple 模型 of a Torsen limited-slip differential.
    virtual double GetDifferentialMaxBias() const override { return m_diff_maxBias; }

  private:
    static const double m_diff_maxBias;
};

/// @} vehicle_模型s_m113

}  // end namespace m113
}  // end namespace vehicle
}  // end namespace motion

#endif
