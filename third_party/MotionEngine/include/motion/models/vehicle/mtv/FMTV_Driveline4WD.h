#ifndef FMTV_DRIVELINE_4WD_H
#define FMTV_DRIVELINE_4WD_H

#include "motion/vehicle/wheeled_vehicle/driveline/ShaftsDriveline4WDBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace fmtv {

/// @addtogroup vehicle_模型s_fmtv
/// @{

/// Shafts-based 4-WD driveline for the FMTV vehicles.
class MOTION_MODELS_API FMTV_Driveline4WD : public MotionShaftsDriveline4WD {
  public:
    FMTV_Driveline4WD(const std::string& name);
    ~FMTV_Driveline4WD() {}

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
    // Shaft inertias.
    static const double m_central_differentialbox_inertia;
    static const double m_front_differentialbox_inertia;
    static const double m_rear_differentialbox_inertia;
    static const double m_driveshaft_inertia;
    static const double m_frontshaft_inertia;
    static const double m_rearshaft_inertia;

    // Gear ratios.
    static const double m_front_conicalgear_ratio;
    static const double m_rear_conicalgear_ratio;

    // Differential locking torque limits.
    static const double m_axle_differential_locking_limit;
    static const double m_central_differential_locking_limit;
};

/// @} vehicle_模型s_fmtv

}  // namespace fmtv
}  // end namespace vehicle
}  // end namespace motion

#endif
