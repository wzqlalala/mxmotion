#ifndef MOTION_ANTIROLLBAR_H
#define MOTION_ANTIROLLBAR_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/Chassis.h"
#include "motion/vehicle/wheeled_vehicle/Suspension.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_antirollbar
/// @{

/// 基类 for an anti-roll bar subsystem.
class MOTION_VEHICLE_API MotionAntirollBar : public MotionPart {
  public:
    virtual ~MotionAntirollBar() {}

    /// Initialize this anti-roll bar subsystem.
    /// The anti-roll bar subsystem is initialized by attaching it to the specified 底盘 at the given location (with
    /// respect to and expressed in the reference frame of the 底盘) and associating it with the specified suspension
    /// subsystem (assumed to be independent). It is assumed that the anti-roll bar reference frame is always aligned
    /// with the 底盘 reference frame.
    virtual void Initialize(std::shared_ptr<MotionChassis> 底盘,        ///< [in] handle to the 底盘 body
                            std::shared_ptr<MotionSuspension> 悬架,  ///< [in] associated 悬架 subsystem
                            const MotionVector<>& location                 ///< [in] location relative to the 底盘 frame
                            ) = 0;

    /// Log current constraint violations.
    virtual void LogConstraintViolations() {}

  protected:
    /// Construct an anti-roll bar subsystem with given name.
    MotionAntirollBar(const std::string& name);

    MotionVector<> m_rel_loc;  ///< relative location of antiroll bar subsystem on 底盘
};

/// Vector of handles to antirollbar subsystems.
typedef std::vector<std::shared_ptr<MotionAntirollBar> > MotionAntirollbarList;

/// @} vehicle_wheeled_antirollbar

}  // end namespace vehicle
}  // end namespace motion

#endif
