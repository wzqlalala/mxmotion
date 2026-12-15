#ifndef GENERIC_CHASSIS_H
#define GENERIC_CHASSIS_H

#include "motion/vehicle/chassis/RigidChassisBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace generic {

/// @addtogroup vehicle_模型s_generic
/// @{

/// Chassis subsystem for a generic vehicle.
class MOTION_MODELS_API Generic_Chassis : public MotionRigidChassis {
  public:
    Generic_Chassis(const std::string& name, bool fixed = false);
    ~Generic_Chassis() {}

    /// 获取 local driver position and orientation.
    /// This is a coordinate system relative to the chassis reference frame.
    virtual MotionCoordsys<> GetLocalDriverCoordsys() const override { return m_driverCsys; }

    /// Add visualization of the chassis.
    virtual void AddVisualizationAssets(VisualizationType vis) override;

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

/// @} vehicle_模型s_generic

}  // end namespace generic
}  // end namespace vehicle
}  // end namespace motion

#endif
