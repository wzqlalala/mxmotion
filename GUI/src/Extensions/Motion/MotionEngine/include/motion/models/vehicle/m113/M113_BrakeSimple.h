#ifndef M113_BRAKE_SIMPLE_H
#define M113_BRAKE_SIMPLE_H

#include "motion/vehicle/tracked_vehicle/brake/TrackBrakeSimpleBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace m113 {

/// @addtogroup vehicle_模型s_m113
/// @{

/// Simple M113 brake subsystem (torque applied directly to the spindle joint).
class MOTION_MODELS_API M113_BrakeSimple : public MotionTrackBrakeSimple {
  public:
    M113_BrakeSimple(const std::string& name) : MotionTrackBrakeSimple(name) {}
    ~M113_BrakeSimple() {}

    virtual double GetMaxBrakingTorque() override { return 10000.0; }
};

/// @} vehicle_模型s_m113

}  // end namespace m113
}  // end namespace vehicle
}  // end namespace motion

#endif
