#ifndef LMTV_CHASSIS_H
#define LMTV_CHASSIS_H

#include "motion/vehicle/chassis/RigidChassisBase.h"
#include "motion/vehicle/chassis/ChassisConnectorTorsionBase.h"

#include "motion/models/ApiModels.h"
#include "motion/models/vehicle/VehicleModelDefs.h"

namespace motion {
namespace vehicle {
namespace fmtv {

/// @addtogroup vehicle_模型s_fmtv
/// @{

/// LMTV rear chassis subsystem.
class MOTION_MODELS_API LMTV_ChassisRear : public MotionRigidChassisRear {
  public:
    LMTV_ChassisRear(const std::string& name, CollisionType chassis_collision_type = CollisionType::NONE);
    ~LMTV_ChassisRear() {}

    /// 获取 location (in the local frame of this chassis) of the connection to the front chassis.
    virtual const MotionVector<>& GetLocalPosFrontConnector() const override { return m_connector_loc; }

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
};

// -----------------------------------------------------------------------------

/// LMTV torsion chassis connector.
class LMTV_ChassisConnector : public motion::vehicle::MotionChassisConnectorTorsion {
  public:
    LMTV_ChassisConnector(const std::string& name);
    ~LMTV_ChassisConnector() {}

    virtual double GetTorsionStiffness() const override { return m_torsion_stiffness; }

  private:
    static const double m_torsion_stiffness;
};

/// @} vehicle_模型s_fmtv

}  // namespace fmtv
}  // end namespace vehicle
}  // end namespace motion

#endif
