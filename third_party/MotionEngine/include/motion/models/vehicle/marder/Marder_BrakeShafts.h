#ifndef MARDER_BRAKE_SHAFTS_H
#define MARDER_BRAKE_SHAFTS_H

#include "motion/vehicle/tracked_vehicle/brake/TrackBrakeShaftsBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace marder {

/// @addtogroup vehicle_模型s_marder
/// @{

/// Shafts-based Marder brake subsystem (uses a clutch between two shafts).
class MOTION_MODELS_API Marder_BrakeShafts : public MotionTrackBrakeShafts {
  public:
    Marder_BrakeShafts(const std::string& name) : MotionTrackBrakeShafts(name) {}
    ~Marder_BrakeShafts() {}

    virtual double GetMaxBrakingTorque() override { return 30000.0; }
    virtual double GetShaftInertia() override { return 0.4; }
};

/// @} vehicle_模型s_marder

}  // namespace marder
}  // end namespace vehicle
}  // end namespace motion

#endif
