#ifndef SEDAN_CHASSIS_H
#define SEDAN_CHASSIS_H

#include <string>

#include "motion/vehicle/chassis/RigidChassisBase.h"

#include "motion/models/ApiModels.h"
#include "motion/models/vehicle/VehicleModelDefs.h"

namespace motion {
namespace vehicle {
namespace sedan {

/// @addtogroup vehicle_模型s_sedan
/// @{

/// Sedan chassis subsystem.
class MOTION_MODELS_API Sedan_Chassis : public MotionRigidChassis {
  public:
    Sedan_Chassis(const std::string& name,
                  bool fixed = false,
                  CollisionType chassis_collision_type = CollisionType::NONE);
    ~Sedan_Chassis() {}

    /// 获取 location (in the local frame of this chassis) of the connection to a rear chassis.
    virtual const MotionVector<> GetLocalPosRearConnector() const override { return m_connector_rear_loc; }

    /// 获取 local driver position and orientation.
    /// This is a coordinate system relative to the chassis reference frame.
    virtual MotionCoordsys<> GetLocalDriverCoordsys() const override { return m_driverCsys; }

  protected:
    virtual double GetBodyMass() const override { return m_body_mass; }
    virtual MotionMatrix33<> GetBodyInertia() const override { return m_body_inertia; }
    virtual MotionFrame<> GetBodyCOMFrame() const override { return MotionFrame<>(m_body_COM_loc, QUNIT); }

    MotionMatrix33<> m_body_inertia;

    static const double m_body_mass;
    static const MotionVector<> m_body_inertiaXX;
    static const MotionVector<> m_body_inertiaXY;
    static const MotionVector<> m_body_COM_loc;
    static const MotionVector<> m_connector_rear_loc;
    static const MotionCoordsys<> m_driverCsys;
};

/// @} vehicle_模型s_sedan

}  // end namespace sedan
}  // end namespace vehicle
}  // end namespace motion

#endif
