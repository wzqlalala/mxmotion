#ifndef HMMWV_CHASSIS_H
#define HMMWV_CHASSIS_H

#include <string>

#include "motion/vehicle/chassis/RigidChassisBase.h"

#include "motion/models/ApiModels.h"
#include "motion/models/vehicle/VehicleModelDefs.h"

namespace motion {
namespace vehicle {
namespace hmmwv {

/// @addtogroup vehicle_模型s_hmmwv
/// @{

/// HMMWV chassis subsystem.
class MOTION_MODELS_API HMMWV_Chassis : public MotionRigidChassis {
  public:
    HMMWV_Chassis(const std::string& name,
                  bool fixed = false,
                  CollisionType chassis_collision_type = CollisionType::NONE);
    ~HMMWV_Chassis() {}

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

/// @} vehicle_模型s_hmmwv

}  // end namespace hmmwv
}  // end namespace vehicle
}  // end namespace motion

#endif
