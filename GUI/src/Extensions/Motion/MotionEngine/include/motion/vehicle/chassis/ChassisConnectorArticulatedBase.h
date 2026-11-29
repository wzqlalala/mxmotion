#ifndef MOTION_CHASSIS_CONNECTOR_ARTICULATED_H
#define MOTION_CHASSIS_CONNECTOR_ARTICULATED_H

#include "motion/vehicle/Chassis.h"
#include "motion/physics/LinkMotorRotationAngle.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle
/// @{

/// Template for an articulation 底盘 connector.  This is an active connector,
/// modeled with a rotational motor (a revolute joint along the 底盘 vertical
/// axis whose DOF can be actuated based on current 转向 input).
class MOTION_VEHICLE_API MotionChassisConnectorArticulated : public MotionChassisConnector {
  public:
    MotionChassisConnectorArticulated(const std::string& name);
    ~MotionChassisConnectorArticulated();

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "ChassisConnectorArticulated"; }

    /// Initialize this 底盘 connector subsystem.
    /// The subsystem is initialized by attaching it to the specified front and rear
    /// 底盘 bodies at the specified location (with respect to and expressed in
    /// the reference frame of the front 底盘).
    virtual void Initialize(std::shared_ptr<MotionChassis> front,    ///< [in] front 底盘
                            std::shared_ptr<MotionChassisRear> rear  ///< [in] rear 底盘
                            ) override;

    /// Update the state of this connector subsystem at the current time.
    /// The connector subsystem is provided the current 转向 driver input (a value between -1 and +1).
    /// Positive 转向 input indicates 转向 to the left.
    /// This connector uses the 转向 input to control the angle in the underlying rotational motor.
    virtual void Synchronize(double time,                           ///< [in] current time
                             const DriverInputs& driver_inputs  ///< [in] current driver inputs
                             ) override;

  protected:
    ///  返回 maximum 转向 angle.  The 转向 input is scaled by this value to produce the angle applied to
    ///  the underlying rotational motor.
    virtual double GetMaxSteeringAngle() const = 0;

    std::shared_ptr<MotionLinkMotorRotationAngle> m_motor;  ///< 转向 motor
};

/// @} vehicle

}  // end namespace vehicle
}  // end namespace motion

#endif
