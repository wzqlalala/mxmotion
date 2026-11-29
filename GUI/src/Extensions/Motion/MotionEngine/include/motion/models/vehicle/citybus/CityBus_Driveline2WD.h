#ifndef CITYBUS_DRIVELINE_2WD_H
#define CITYBUS_DRIVELINE_2WD_H

#include "motion/models/ApiModels.h"

#include "motion/vehicle/wheeled_vehicle/driveline/ShaftsDriveline2WDBase.h"

namespace motion {
namespace vehicle {
namespace citybus {

/// @addtogroup vehicle_模型s_citybus
/// @{

/// Shafts-based 2-WD driveline for the CityBus vehicle.
class MOTION_MODELS_API CityBus_Driveline2WD : public MotionShaftsDriveline2WD {
  public:
    CityBus_Driveline2WD(const std::string& name);

    ~CityBus_Driveline2WD() {}

    virtual double GetDriveshaftInertia() const override { return m_driveshaft_inertia; }
    virtual double GetDifferentialBoxInertia() const override { return m_differentialbox_inertia; }

    virtual double GetConicalGearRatio() const override { return m_conicalgear_ratio; }

    virtual double GetAxleDifferentialLockingLimit() const override { return m_axle_differential_locking_limit; }

  private:
    // Shaft inertias
    static const double m_driveshaft_inertia;
    static const double m_differentialbox_inertia;

    // Gear ratio
    static const double m_conicalgear_ratio;

    // Differential locking torque limit.
    static const double m_axle_differential_locking_limit;
};

/// @} vehicle_模型s_citybus

}  // end namespace citybus
}  // end namespace vehicle
}  // end namespace motion

#endif
