#ifndef GENERIC_DRIVELINE_2WD_H
#define GENERIC_DRIVELINE_2WD_H

#include "motion/vehicle/wheeled_vehicle/driveline/ShaftsDriveline2WDBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace generic {

/// @addtogroup vehicle_模型s_generic
/// @{

/// Shafts-based 2-WD driveline 模型 for a generic vehicle.
class MOTION_MODELS_API Generic_Driveline2WD : public MotionShaftsDriveline2WD {
  public:
    Generic_Driveline2WD(const std::string& name);
    ~Generic_Driveline2WD() {}

    virtual double GetDriveshaftInertia() const override { return m_driveshaft_inertia; }
    virtual double GetDifferentialBoxInertia() const override { return m_differentialbox_inertia; }

    virtual double GetConicalGearRatio() const override { return m_conicalgear_ratio; }

    virtual double GetAxleDifferentialLockingLimit() const override { return m_axle_differential_locking_limit; }

  private:
    static const double m_driveshaft_inertia;
    static const double m_differentialbox_inertia;
    static const double m_conicalgear_ratio;
    static const double m_axle_differential_locking_limit;
};

/// @} vehicle_模型s_generic

}  // end namespace generic
}  // end namespace vehicle
}  // end namespace motion

#endif
