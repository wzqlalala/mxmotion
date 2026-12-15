#ifndef TRACK_BRAKE_SIMPLE_H
#define TRACK_BRAKE_SIMPLE_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/tracked_vehicle/brake/TrackBrakeSimpleBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked_制动器
/// @{

/// Tracked vehicle simple 制动器 model constructed with data from file (JSON format).
class MOTION_VEHICLE_API TrackBrakeSimple : public MotionTrackBrakeSimple {
  public:
    TrackBrakeSimple(const std::string& filename);
    TrackBrakeSimple(const rapidjson::Document& d);
    ~TrackBrakeSimple() {}

    virtual double GetMaxBrakingTorque() override { return m_maxtorque; }

  private:
    virtual void Create(const rapidjson::Document& d) override;

    double m_maxtorque;
};

/// @} vehicle_tracked_制动器

}  // end namespace vehicle
}  // end namespace motion

#endif
