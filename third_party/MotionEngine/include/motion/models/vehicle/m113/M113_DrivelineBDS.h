#ifndef M113_DRIVELINE_BDS_H
#define M113_DRIVELINE_BDS_H

#include "motion/vehicle/tracked_vehicle/driveline/TrackDrivelineBDSBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace m113 {

/// @addtogroup vehicle_模型s_m113
/// @{

/// Shafts-based driveline 模型 for the M113 vehicle.
class MOTION_MODELS_API M113_DrivelineBDS : public MotionTrackDrivelineBDS {
  public:
    M113_DrivelineBDS();

    ~M113_DrivelineBDS() {}

    virtual double GetDriveshaftInertia() const override { return m_driveshaft_inertia; }
    virtual double GetDifferentialBoxInertia() const override { return m_differentialbox_inertia; }

    virtual double GetConicalGearRatio() const override { return m_conicalgear_ratio; }

  private:
    // Shaft inertias
    static const double m_driveshaft_inertia;
    static const double m_differentialbox_inertia;

    // Gear ratio
    static const double m_conicalgear_ratio;
};

/// @} vehicle_模型s_m113

}  // end namespace m113
}  // end namespace vehicle
}  // end namespace motion

#endif
