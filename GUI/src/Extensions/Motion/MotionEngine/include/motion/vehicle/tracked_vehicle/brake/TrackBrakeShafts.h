#ifndef TRACK_BRAKE_SHAFTS_H
#define TRACK_BRAKE_SHAFTS_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/tracked_vehicle/brake/TrackBrakeShaftsBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked_制动器
/// @{

/// Tracked vehicle shafts-based 制动器 model constructed with data from file (JSON format).
class MOTION_VEHICLE_API TrackBrakeShafts : public MotionTrackBrakeShafts {
  public:
    TrackBrakeShafts(const std::string& filename);
    TrackBrakeShafts(const rapidjson::Document& d);
    ~TrackBrakeShafts() {}

    virtual double GetShaftInertia() override { return m_shaft_inertia; }
    virtual double GetMaxBrakingTorque() override { return m_maxtorque; }

  private:
    virtual void Create(const rapidjson::Document& d) override;

    double m_shaft_inertia;
    double m_maxtorque;
};

/// @} vehicle_tracked_制动器

}  // end namespace vehicle
}  // end namespace motion

#endif
