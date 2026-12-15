#ifndef SHAFTS_DRIVELINE_2WD_H
#define SHAFTS_DRIVELINE_2WD_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/driveline/ShaftsDriveline2WDBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_传动系统
/// @{

/// 2WD 传动系统 model template based on MotionShaft objects using data from file (JSON format).
class MOTION_VEHICLE_API ShaftsDriveline2WD : public MotionShaftsDriveline2WD {
  public:
    ShaftsDriveline2WD(const std::string& filename);
    ShaftsDriveline2WD(const rapidjson::Document& d);
    ~ShaftsDriveline2WD() {}

    virtual double GetDriveshaftInertia() const override { return m_driveshaft_inertia; }
    virtual double GetDifferentialBoxInertia() const override { return m_differentialbox_inertia; }

    virtual double GetConicalGearRatio() const override { return m_conicalgear_ratio; }

    virtual double GetAxleDifferentialLockingLimit() const override { return m_axle_differential_locking_limit; }

  private:
    virtual void Create(const rapidjson::Document& d) override;

    // Shaft inertias
    double m_driveshaft_inertia;
    double m_differentialbox_inertia;

    // Gear ratio
    double m_conicalgear_ratio;

    // Differential locking torque limit.
    double m_axle_differential_locking_limit;
};

/// @} vehicle_wheeled_传动系统

}  // end namespace vehicle
}  // end namespace motion

#endif
