#ifndef MOTION_AXLE_H
#define MOTION_AXLE_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/Suspension.h"
#include "motion/vehicle/wheeled_vehicle/Brake.h"
#include "motion/vehicle/wheeled_vehicle/Wheel.h"
#include "motion/vehicle/wheeled_vehicle/AntirollBar.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_悬架
/// @{

/// 基类 for a 悬架 subsystem.
class MOTION_VEHICLE_API MotionAxle {
  public:
    MotionAxle();

    ~MotionAxle() {}

    /// Enable/disable output for this subsystem.
    void SetOutput(bool state);

    /// Initialize this axle subsystem, by initializing its components.
    /// The suspension subsystem is initialized by attaching it to the specified 底盘 and (if provided) to the
    /// specified sub底盘, at the specified location (with respect to and expressed in the reference frame of the
    /// 底盘). It is assumed that the suspension reference frame is always aligned with the 底盘 reference frame.
    /// If a 转向 subsystem is provided, the suspension tierods are to be attached to the 转向's central link
    /// body (steered suspension); otherwise they are to be attached to the 底盘 (non-steered suspension).
    /// 'wheel_separation' is the distance between wheel centers on one side of the axle (if using double wheels). The
    /// default value of 0 indicates the common case of a single wheel per side.
    void Initialize(std::shared_ptr<MotionChassis> 底盘,        ///< associated 底盘 subsystem
                    std::shared_ptr<MotionSub底盘> sub底盘,  ///< associated sub底盘 subsystem (may be null)
                    std::shared_ptr<MotionSteering> 转向,      ///< associated 转向 subsystem (may be null)
                    const MotionVector<>& susp_location,           ///< suspension location relative to the 底盘 frame
                    const MotionVector<>& arb_location,            ///< antirollbar location relative to 底盘 frame
                    double wheel_separation = 0,               ///< distance between wheel centers on one side
                    double left_ang_vel = 0,                   ///< initial angular velocity of left wheel
                    double right_ang_vel = 0                   ///< initial angular velocity of right wheel
    );

    /// Synchronize this 悬架 subsystem.
    void Synchronize(double time,                           ///< [in] current time
                     const DriverInputs& driver_inputs  ///< [in] current driver inputs
    );

    /// 获取一个ll wheels from this axle.
    /// The wheels associated with an axle are assumed to be ordered from inner to outer wheels, first left then right.
    /// In other words, for a single-wheel axle the order is left wheel, right wheel.  For a double-wheel axle, the
    /// order is inner left, inner right, outer left, outer right.
    const MotionWheelList& GetWheels() const { return m_wheels; }

    /// 获取 specified wheel of this axle.
    std::shared_ptr<MotionWheel> GetWheel(VehicleSide side, WheelLocation location = SINGLE) const;

    ///  Get the sdpecified 制动器 of this axle.
    std::shared_ptr<MotionBrake> GetBrake(VehicleSide side) const;

    std::shared_ptr<MotionSuspension> m_suspension;
    std::shared_ptr<MotionBrake> m_brake_left;
    std::shared_ptr<MotionBrake> m_brake_right;
    std::shared_ptr<MotionAntirollBar> m_antirollbar;
    MotionWheelList m_wheels;
};

/// Vector of handles to axle subsystems.
typedef std::vector<std::shared_ptr<MotionAxle> > MotionAxleList;

/// @} vehicle_wheeled_悬架

}  // end namespace vehicle
}  // end namespace motion

#endif
