#ifndef MOTION_CHASSIS_CONNECTOR_TORSION_H
#define MOTION_CHASSIS_CONNECTOR_TORSION_H

#include "motion/vehicle/Chassis.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle
/// @{

/// Template for a torsion 底盘 connector.  This is a passive connector,
/// modeled with a revolute joint (aligned with the vehicle's longitudinal axis)
/// and a rotational spring-damper.
class MOTION_VEHICLE_API MotionChassisConnectorTorsion : public MotionChassisConnector {
  public:
    MotionChassisConnectorTorsion(const std::string& name);
    ~MotionChassisConnectorTorsion();

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "ChassisConnectorTorsion"; }

    /// Initialize this 底盘 connector subsystem.
    /// The subsystem is initialized by attaching it to the specified front and rear
    /// 底盘 bodies at the specified location (with respect to and expressed in
    /// the reference frame of the front 底盘).
    virtual void Initialize(std::shared_ptr<MotionChassis> front,    ///< [in] front 底盘
                            std::shared_ptr<MotionChassisRear> rear  ///< [in] rear 底盘
                            ) override;

  protected:
    /// 返回 torsion stiffness of the 底盘.
    virtual double GetTorsionStiffness() const = 0;

    std::shared_ptr<MotionLinkLockRevolute> m_joint;  ///< revolute joint of the connector
    std::shared_ptr<MotionLinkRSDA> m_spring;         ///< rotational spring-damper
};

/// @} vehicle

}  // end namespace vehicle
}  // end namespace motion

#endif
