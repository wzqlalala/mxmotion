#ifndef RCCAR_CHASSIS_H
#define RCCAR_CHASSIS_H

#include <string>

#include "motion/vehicle/chassis/RigidChassisBase.h"

#include "motion/models/ApiModels.h"
#include "motion/models/vehicle/VehicleModelDefs.h"

using namespace motion;
using namespace motion::vehicle;

namespace motion {
namespace vehicle {
namespace rccar {

/// @addtogroup vehicle_模型s_rccar
/// @{

/// RCCar chassis subsystem.
class MOTION_MODELS_API RCCar_Chassis : public motion::vehicle::MotionRigidChassis {
  public:
    RCCar_Chassis(const std::string& name,
                  bool fixed = false,
                  CollisionType chassis_collision_type = CollisionType::NONE);
    ~RCCar_Chassis() {}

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
    static const MotionCoordsys<> m_driverCsys;
};

/// @} vehicle_模型s_rccar

}  // namespace rccar
}  // namespace vehicle
}  // namespace motion

#endif
