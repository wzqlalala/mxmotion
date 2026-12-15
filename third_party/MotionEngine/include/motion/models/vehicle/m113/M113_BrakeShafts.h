#ifndef M113_BRAKE_SHAFTS_H
#define M113_BRAKE_SHAFTS_H

#include "motion/vehicle/tracked_vehicle/brake/TrackBrakeShaftsBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace m113 {

/// @addtogroup vehicle_模型s_m113
/// @{

/// Shafts-based M113 brake subsystem (uses a clutch between two shafts).
class MOTION_MODELS_API M113_BrakeShafts : public MotionTrackBrakeShafts {
  public:
    M113_BrakeShafts(const std::string& name) : MotionTrackBrakeShafts(name) {}
    ~M113_BrakeShafts() {}

    virtual double GetMaxBrakingTorque() override { return 10000.0; }
    virtual double GetShaftInertia() override { return 0.4; }
};

/// @} vehicle_模型s_m113

}  // end namespace m113
}  // end namespace vehicle
}  // end namespace motion

#endif
