#ifndef SIMPLE_TRACK_DRIVELINE_H
#define SIMPLE_TRACK_DRIVELINE_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/tracked_vehicle/driveline/SimpleTrackDrivelineBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked_传动系统
/// @{

/// Simple tracked vehicle 传动系统 model template using data from file (JSON format).
class MOTION_VEHICLE_API SimpleTrackDriveline : public MotionSimpleTrackDriveline {
  public:
    SimpleTrackDriveline(const std::string& filename);
    SimpleTrackDriveline(const rapidjson::Document& d);
    ~SimpleTrackDriveline() {}

    virtual double GetDifferentialMaxBias() const override { return m_diff_bias; }

  private:
    virtual void Create(const rapidjson::Document& d) override;

    double m_diff_bias;
};

/// @} vehicle_tracked_传动系统

}  // end namespace vehicle
}  // end namespace motion

#endif
