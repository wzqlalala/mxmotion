#ifndef MOTION_DRIVELINE_H
#define MOTION_DRIVELINE_H

#include "motion/physics/Shaft.h"

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/Part.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle
/// @{

/// 基类 for a vehicle 传动系统 subsystem.
class MOTION_VEHICLE_API MotionDriveline : public MotionPart {
  public:
    virtual ~MotionDriveline();

    /// 获取一个 handle to the driveshaft.
    /// 返回一个 pointer to the shaft that connects this driveline to a 动力总成 system.
    std::shared_ptr<MotionShaft> GetDriveshaft() const { return m_driveshaft; }

    /// 获取 angular speed of the driveshaft.
    /// This represents the output from the driveline subsystem that is passed to the 动力总成 system.
    double GetDriveshaftSpeed() const { return -m_driveshaft->GetPos_dt(); }

  protected:
    MotionDriveline(const std::string& name);

    virtual void InitializeInertiaProperties() override;
    virtual void UpdateInertiaProperties() override;

    std::shared_ptr<MotionShaft> m_driveshaft;  ///< shaft connection to the 动力总成
};

/// @} vehicle

}  // end namespace vehicle
}  // end namespace motion

#endif
