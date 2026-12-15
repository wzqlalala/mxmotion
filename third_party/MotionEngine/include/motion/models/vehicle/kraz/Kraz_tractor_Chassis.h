#ifndef KRAZ_TRACTOR_CHASSIS_H
#define KRAZ_TRACTOR_CHASSIS_H

#include "motion/vehicle/chassis/RigidChassisBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace kraz {

/// @addtogroup vehicle_模型s_kraz
/// @{

/// Kraz tractor chassis subsystem.
class MOTION_MODELS_API Kraz_tractor_Chassis : public MotionRigidChassis {
  public:
    Kraz_tractor_Chassis(const std::string& name);
    ~Kraz_tractor_Chassis() {}

    /// 获取 location (in the local frame of this chassis) of the connection to the rear chassis.
    virtual const MotionVector<> GetLocalPosRearConnector() const override { return m_connector_loc; }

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
    static const MotionVector<> m_connector_loc;
    static const MotionCoordsys<> m_driverCsys;
};

#endif

/// @} vehicle_模型s_kraz

}  // end namespace kraz
}  // end namespace vehicle
}  // end namespace motion
