#ifndef FMTV_CHASSIS_FRONT_H
#define FMTV_CHASSIS_FRONT_H

#include "motion/vehicle/chassis/RigidChassisBase.h"
#include "motion/vehicle/chassis/ChassisConnectorTorsionBase.h"

#include "motion/models/ApiModels.h"
#include "motion/models/vehicle/VehicleModelDefs.h"

namespace motion {
namespace vehicle {
namespace fmtv {

/// @addtogroup vehicle_模型s_fmtv
/// @{

/// FMTV front chassis subsystem (common for MTV and LMTV trucks).
class MOTION_MODELS_API FMTV_ChassisFront : public MotionRigidChassis {
  public:
    FMTV_ChassisFront(const std::string& name,
                      bool fixed = false,
                      CollisionType chassis_collision_type = CollisionType::NONE);
    ~FMTV_ChassisFront() {}

    /// 获取 location (in the local frame of this chassis) of the connection to the rear chassis.
    virtual const motion::MotionVector<> GetLocalPosRearConnector() const override { return m_connector_loc; }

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
    static const motion::MotionVector<> m_connector_loc;
    static const MotionCoordsys<> m_driverCsys;
};

/// @} vehicle_模型s_fmtv

}  // namespace fmtv
}  // end namespace vehicle
}  // end namespace motion

#endif
