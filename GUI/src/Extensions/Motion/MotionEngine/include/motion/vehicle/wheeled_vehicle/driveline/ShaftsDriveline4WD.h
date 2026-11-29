#ifndef SHAFTS_DRIVELINE_4WD_H
#define SHAFTS_DRIVELINE_4WD_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/driveline/ShaftsDriveline4WDBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_传动系统
/// @{

/// 4WD 传动系统 model template based on MotionShaft objects using data from file (JSON format).
class MOTION_VEHICLE_API ShaftsDriveline4WD : public MotionShaftsDriveline4WD {
  public:
    ShaftsDriveline4WD(const std::string& filename);
    ShaftsDriveline4WD(const rapidjson::Document& d);
    ~ShaftsDriveline4WD() {}

    virtual double GetCentralDifferentialBoxInertia() const override { return m_central_differentialbox_inertia; }
    virtual double GetFrontDifferentialBoxInertia() const override { return m_front_differentialbox_inertia; }
    virtual double GetRearDifferentialBoxInertia() const override { return m_rear_differentialbox_inertia; }
    virtual double GetDriveshaftInertia() const override { return m_driveshaft_inertia; }
    virtual double GetToFrontDiffShaftInertia() const override { return m_frontshaft_inertia; }
    virtual double GetToRearDiffShaftInertia() const override { return m_rearshaft_inertia; }

    virtual double GetFrontConicalGearRatio() const override { return m_front_conicalgear_ratio; }
    virtual double GetRearConicalGearRatio() const override { return m_rear_conicalgear_ratio; }

    virtual double GetAxleDifferentialLockingLimit() const override { return m_axle_differential_locking_limit; }
    virtual double GetCentralDifferentialLockingLimit() const override { return m_central_differential_locking_limit; }

  private:
    virtual void Create(const rapidjson::Document& d) override;

    // Shaft inertias.
    double m_central_differentialbox_inertia;
    double m_front_differentialbox_inertia;
    double m_rear_differentialbox_inertia;
    double m_driveshaft_inertia;
    double m_frontshaft_inertia;
    double m_rearshaft_inertia;

    // Gear ratios.
    double m_front_conicalgear_ratio;
    double m_rear_conicalgear_ratio;

    // Differential locking torque limit.
    double m_axle_differential_locking_limit;
    double m_central_differential_locking_limit;
};

/// @} vehicle_wheeled_传动系统

}  // end namespace vehicle
}  // end namespace motion

#endif
