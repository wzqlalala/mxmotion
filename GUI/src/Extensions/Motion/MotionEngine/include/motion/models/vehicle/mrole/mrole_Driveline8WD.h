#ifndef MROLE_DRIVELINE_8WD_H
#define MROLE_DRIVELINE_8WD_H

#include "motion/vehicle/wheeled_vehicle/driveline/ShaftsDriveline8WD.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace mrole {

/// @addtogroup vehicle_模型s_mrole
/// @{

/// Shafts-based 8-WD driveline for the mrole vehicle.
class MOTION_MODELS_API mrole_Driveline8WD : public MotionShaftsDriveline8WD {
  public:
    mrole_Driveline8WD(const std::string& name);
    ~mrole_Driveline8WD() {}

    virtual double GetDriveshaftInertia() const override { return m_driveshaft_inertia; }
    virtual double GetGroupDiffInputShaftInertia() const override { return m_group_inshaft_inertia; }
    virtual double GetAxleDiffInputShaftInertia() const override { return m_axle_inshaft_inertia; }
    virtual double GetAxleDiffBoxInertia() const override { return m_axle_diffbox_inertia; }

    virtual double GetAxleDiffConicalGearRatio() const override { return m_axle_conicalgear_ratio; }

    virtual double GetCentralDifferentialLockingLimit() const override { return m_central_differential_locking_limit; }
    virtual double GetGroupDifferentialLockingLimit() const override { return m_group_differential_locking_limit; }
    virtual double GetAxleDifferentialLockingLimit() const override { return m_axle_differential_locking_limit; }

  private:
    // Shaft inertias.
    static const double m_driveshaft_inertia;
    static const double m_group_inshaft_inertia;
    static const double m_axle_inshaft_inertia;
    static const double m_axle_diffbox_inertia;

    // Gear ratios.
    static const double m_axle_conicalgear_ratio;

    // Differential locking torque limits.
    static const double m_central_differential_locking_limit;
    static const double m_group_differential_locking_limit;
    static const double m_axle_differential_locking_limit;
};

/// @} vehicle_模型s_mrole

}  // namespace mrole
}  // end namespace vehicle
}  // end namespace motion

#endif
