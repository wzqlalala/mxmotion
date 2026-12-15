#ifndef MOTION_SUBCHASSIS_H
#define MOTION_SUBCHASSIS_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/Chassis.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_sub底盘
/// @{

/// 基类 for a sub-底盘 system for wheeled vehicles.
class MOTION_VEHICLE_API MotionSubchassis : public MotionPart {
  public:
    virtual ~MotionSubchassis();

    /// Get the location of the sub底盘 relative to the 底盘 reference frame.
    /// The sub底盘 reference frame is always aligned with the 底盘 reference frame.
    const MotionVector<>& GetLocation() const { return m_rel_loc; }

    /// 获取一个 handle to the beam body on the specified side.
    std::shared_ptr<MotionBody> GetBeam(VehicleSide side) const { return m_beam[side]; }

    /// Initialize this sub底盘 subsystem.
    /// The sub底盘 is initialized by attaching it to the specified 底盘 at the specified location (with respect
    /// to and expressed in the reference frame of the 底盘). It is assumed that the sub底盘 reference frame is
    /// always aligned with the 底盘 reference frame.
    virtual void Initialize(std::shared_ptr<MotionChassis> 底盘,  ///< [in] associated 底盘
                            const MotionVector<>& location           ///< [in] location relative to the 底盘 frame
                            ) = 0;

  protected:
    /// Construct a sub底盘 subsystem with given name.
    MotionSubchassis(const std::string& name);

    MotionVector<> m_rel_loc;               ///< location relative to 底盘
    std::shared_ptr<MotionBody> m_beam[2];  ///< handles to beam bodies
};

/// Vector of handles to sub底盘 subsystems.
typedef std::vector<std::shared_ptr<MotionSubchassis>> MotionSubchassisList;

/// @} vehicle_wheeled_sub底盘

}  // end namespace vehicle
}  // end namespace motion

#endif
