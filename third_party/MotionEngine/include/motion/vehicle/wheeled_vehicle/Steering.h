#ifndef MOTION_STEERING_H
#define MOTION_STEERING_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/Chassis.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_转向
/// @{

/// 基类 for a 转向 subsystem.
class MOTION_VEHICLE_API MotionSteering : public MotionPart {
  public:
    virtual ~MotionSteering();

    /// Get the frame of the steering subsystem relative to the associated 底盘 reference frame.
    const MotionFrame<>& GetRelTransform() const { return m_rel_xform; }

    /// 获取一个 handle to the main link of the 转向 subsystems.
    /// 返回一个 handle to the body to which the tierods of a steerable
    /// 悬架 subsystem are attached.
    std::shared_ptr<MotionBody> GetSteeringLink() const { return m_link; }

    /// Initialize this 转向 subsystem.
    /// The steering subsystem is initialized by attaching it to the specified 底盘 at the specified location (with
    /// respect to and expressed in the reference frame of the 底盘) and with specified orientation (with respect to
    /// the 底盘 reference frame).
    virtual void Initialize(std::shared_ptr<MotionChassis> 底盘,  ///< [in] associated 底盘 subsystem
                            const MotionVector<>& location,          ///< [in] location relative to the 底盘 frame
                            const MotionQuaternion<>& rotation       ///< [in] orientation relative to the 底盘 frame
                            ) = 0;

    /// Update the state of this 转向 subsystem at the current time.
    /// The 转向 subsystem is provided the current 转向 driver input (a value between -1 and +1).  Positive
    /// 转向 input indicates 转向 to the left. This function is called during the vehicle update.
    virtual void Synchronize(double time,                           ///< [in] current time
                             const DriverInputs& driver_inputs  ///< [in] current driver inputs
                             ) = 0;

    /// Log current constraint violations.
    virtual void LogConstraintViolations() {}

  protected:
    /// Construct a 转向 subsystem with given name.
    MotionSteering(const std::string& name);

    MotionFrame<> m_rel_xform;           ///< location and orientation relative to associated 底盘
    std::shared_ptr<MotionBody> m_link;  ///< handle to the main 转向 link
};

/// Vector of handles to 转向 subsystems
typedef std::vector<std::shared_ptr<MotionSteering> > MotionSteeringList;

/// @} vehicle_wheeled_转向

}  // end namespace vehicle
}  // end namespace motion

#endif
