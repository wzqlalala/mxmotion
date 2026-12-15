#ifndef MOTION_CHASSIS_CONNECTOR_HITCH_H
#define MOTION_CHASSIS_CONNECTOR_HITCH_H

#include "motion/vehicle/Chassis.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle
/// @{

/// Template for a hitch 底盘 connector.  This is a passive connector, modeled with a spherical joint.
class MOTION_VEHICLE_API MotionChassisConnectorHitch : public MotionChassisConnector {
  public:
    MotionChassisConnectorHitch(const std::string& name);
    ~MotionChassisConnectorHitch();

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "ChassisConnectorHitch"; }

    /// Initialize this 底盘 connector subsystem.
    /// The subsystem is initialized by attaching it to the specified front and rear
    /// 底盘 bodies at the specified location (with respect to and expressed in
    /// the reference frame of the front 底盘).
    virtual void Initialize(std::shared_ptr<MotionChassis> front,    ///< [in] front 底盘
                            std::shared_ptr<MotionChassisRear> rear  ///< [in] rear 底盘
                            ) override;

  protected:
    std::shared_ptr<MotionLinkLockSpherical> m_joint;  ///< spherical joint of the connector
};

/// @} vehicle

}  // end namespace vehicle
}  // end namespace motion

#endif
