#ifndef MARDER_BRAKE_SIMPLE_H
#define MARDER_BRAKE_SIMPLE_H

#include "motion/vehicle/tracked_vehicle/brake/TrackBrakeSimpleBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace marder {

/// @addtogroup vehicle_模型s_marder
/// @{

/// Simple M113 brake subsystem (torque applied directly to the spindle joint).
class MOTION_MODELS_API Marder_BrakeSimple : public MotionTrackBrakeSimple {
  public:
    Marder_BrakeSimple(const std::string& name) : MotionTrackBrakeSimple(name) {}
    ~Marder_BrakeSimple() {}

    virtual double GetMaxBrakingTorque() override { return 30000.0; }
};

/// @} vehicle_模型s_marder

}  // namespace marder
}  // end namespace vehicle
}  // end namespace motion

#endif
