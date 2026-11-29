#ifndef RIGID_CHASSIS_H
#define RIGID_CHASSIS_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/chassis/RigidChassisBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle
/// @{

/// Vehicle rigid 底盘 model constructed with data from file (JSON format).
class MOTION_VEHICLE_API RigidChassis : public MotionRigidChassis {
  public:
    RigidChassis(const std::string& filename);
    RigidChassis(const rapidjson::Document& d);
    ~RigidChassis() {}

    /// Get the location (in the local frame of this 底盘) of the connection to a rear 底盘.
    virtual const MotionVector<> GetLocalPosRearConnector() const override { return m_connector_rear_loc; }

    /// 获取 local driver position and orientation.
    /// This is a coordinate system relative to the 底盘 reference frame.
    virtual MotionCoordsys<> GetLocalDriverCoordsys() const override { return m_driverCsys; }

  private:
    virtual double GetBodyMass() const override { return m_body_mass; }
    virtual MotionMatrix33<> GetBodyInertia() const override { return m_body_inertia; }
    virtual MotionFrame<> GetBodyCOMFrame() const override { return MotionFrame<>(m_body_COM_loc, QUNIT); }

    virtual void Create(const rapidjson::Document& d) override;

    double m_body_mass;               ///< 底盘 body mass
    MotionMatrix33<> m_body_inertia;      ///< 底盘 body inertia tensor, w.r.t. centroidal frame
    MotionVector<> m_body_COM_loc;        ///< location of the 底盘 COM in the 底盘 reference frame
    MotionVector<> m_connector_rear_loc;  ///< location of connector to a potential rear 底盘
    MotionCoordsys<> m_driverCsys;        ///< driver position and orientation relative to 底盘
};

/// Vehicle rigid rear 底盘 model constructed with data from file (JSON format).
class MOTION_VEHICLE_API RigidChassisRear : public MotionRigidChassisRear {
  public:
    RigidChassisRear(const std::string& filename);
    RigidChassisRear(const rapidjson::Document& d);
    ~RigidChassisRear() {}

    /// Get the location (in the local frame of this 底盘) of the connection to the front 底盘.
    virtual const MotionVector<>& GetLocalPosFrontConnector() const override { return m_connector_front_loc; }

    /// Get the location (in the local frame of this 底盘) of the connection to a rear 底盘.
    virtual const MotionVector<> GetLocalPosRearConnector() const override { return m_connector_rear_loc; }

  private:
    virtual double GetBodyMass() const override { return m_body_mass; }
    virtual MotionMatrix33<> GetBodyInertia() const override { return m_body_inertia; }
    virtual MotionFrame<> GetBodyCOMFrame() const override { return MotionFrame<>(m_body_COM_loc, QUNIT); }

    virtual void Create(const rapidjson::Document& d) override;

    double m_body_mass;                ///< 底盘 body mass
    MotionMatrix33<> m_body_inertia;       ///< 底盘 body inertia tensor, w.r.t. centroidal frame
    MotionVector<> m_body_COM_loc;         ///< location of the 底盘 body COM in the 底盘 reference frame
    MotionVector<> m_connector_front_loc;  ///< location of connector to the front 底盘
    MotionVector<> m_connector_rear_loc;   ///< location of connector to a potential rear 底盘
};

/// @} vehicle

}  // end namespace vehicle
}  // end namespace motion

#endif
