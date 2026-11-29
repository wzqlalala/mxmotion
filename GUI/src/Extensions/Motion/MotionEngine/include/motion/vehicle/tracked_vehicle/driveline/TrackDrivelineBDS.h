#ifndef TRACK_DRIVELINE_BDS_H
#define TRACK_DRIVELINE_BDS_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/tracked_vehicle/driveline/TrackDrivelineBDSBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked_传动系统
/// @{

/// BDS tracked vehicle 传动系统 model template using data from file (JSON format).
class MOTION_VEHICLE_API TrackDrivelineBDS : public MotionTrackDrivelineBDS {
  public:
    TrackDrivelineBDS(const std::string& filename);
    TrackDrivelineBDS(const rapidjson::Document& d);
    ~TrackDrivelineBDS() {}

    virtual double GetDriveshaftInertia() const override { return m_driveshaft_inertia; }
    virtual double GetDifferentialBoxInertia() const override { return m_differentialbox_inertia; }

    virtual double GetConicalGearRatio() const override { return m_conicalgear_ratio; }

  private:
    virtual void Create(const rapidjson::Document& d) override;

    // Shaft inertias
    double m_driveshaft_inertia;
    double m_differentialbox_inertia;

    // Gear ratio
    double m_conicalgear_ratio;
};

/// @} vehicle_tracked_传动系统

}  // end namespace vehicle
}  // end namespace motion

#endif
