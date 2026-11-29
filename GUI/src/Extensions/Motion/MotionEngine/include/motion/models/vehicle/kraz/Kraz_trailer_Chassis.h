#ifndef KRAZ_TRAILER_CHASSIS_H
#define KRAZ_TRAILER_CHASSIS_H

#include "motion/vehicle/chassis/RigidChassisBase.h"
#include "motion/vehicle/chassis/ChassisConnectorHitchBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace kraz {

/// @addtogroup vehicle_模型s_kraz
/// @{

// -----------------------------------------------------------------------------

/// Kraz trailer chassis subsystem.
class MOTION_MODELS_API Kraz_trailer_Chassis : public MotionRigidChassisRear {
  public:
    Kraz_trailer_Chassis(const std::string& name);
    ~Kraz_trailer_Chassis() {}

    /// 获取 location (in the local frame of this chassis) of the connection to the front chassis.
    virtual const MotionVector<>& GetLocalPosFrontConnector() const override { return m_connector_loc; }

  private:
    virtual double GetBodyMass() const override { return m_body_mass; }
    virtual MotionMatrix33<> GetBodyInertia() const override { return m_body_inertia; }
    virtual MotionFrame<> GetBodyCOMFrame() const override { return MotionFrame<>(m_body_COM_loc, QUNIT); }

    MotionMatrix33<> m_body_inertia;

    static const double m_body_mass;
    static const MotionVector<> m_body_inertiaXX;
    static const MotionVector<> m_body_inertiaXY;
    static const MotionVector<> m_body_COM_loc;

    static const MotionVector<> m_connector_loc;
};

// -----------------------------------------------------------------------------

/// Kraz tractor-trailer hitch connector subsystem.
class MOTION_MODELS_API Kraz_trailer_Connector : public MotionChassisConnectorHitch {
  public:
    Kraz_trailer_Connector(const std::string& name) : MotionChassisConnectorHitch(name) {}
    ~Kraz_trailer_Connector() {}
};


/// @} vehicle_模型s_kraz

}  // end namespace kraz
}  // end namespace vehicle
}  // end namespace motion

#endif
