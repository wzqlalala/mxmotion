#ifndef TRACKED_VEHICLE_H
#define TRACKED_VEHICLE_H

#include "motion/vehicle/tracked_vehicle/TrackedVehicle.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked
/// @{

/// Tracked vehicle model constructed from a JSON specification file.
class MOTION_VEHICLE_API TrackedVehicle : public MotionTrackedVehicle {
  public:
    TrackedVehicle(const std::string& filename, MotionContactMethod contact_method = MotionContactMethod::NSC);

    TrackedVehicle(MotionSystem* system, const std::string& filename);

    ~TrackedVehicle() {}

    virtual void Initialize(const MotionCoordsys<>& chassisPos, double chassisFwdVel = 0) override;

  private:
    void Create(const std::string& filename);

  private:
    double m_track_offset[2];  ///< offsets for the left and right track assemblies
};

/// @} vehicle_tracked

}  // end namespace vehicle
}  // end namespace motion

#endif
