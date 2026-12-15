#ifndef MOTION_CHASSIS_H
#define MOTION_CHASSIS_H

#include "motion/physics/System.h"
#include "motion/physics/BodyAuxRef.h"
#include "motion/physics/LoadContainer.h"

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/Part.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle
/// @{

// -----------------------------------------------------------------------------

/// 基类 for the 底盘 vehicle subsystem.
/// MotionChassis is the base class for a main vehicle 底盘 (a single 底盘 or a front 底盘).
class MOTION_VEHICLE_API MotionChassis : public MotionPart {
  public:
    /// Construct a 底盘 subsystem with the specified name.
    MotionChassis(const std::string& name,  ///< [in] name of the subsystem
              bool fixed = false        ///< [in] is the 底盘 body fixed to ground?
    );

    virtual ~MotionChassis();

    /// 获取 local driver position and orientation.
    /// This is a coordinate system relative to the 底盘 reference frame.
    virtual MotionCoordsys<> GetLocalDriverCoordsys() const = 0;

    /// Get the location (in the local frame of this 底盘) of the connection to a rear 底盘.
    virtual const MotionVector<> GetLocalPosRearConnector() const { return MotionVector<>(0); }

    /// 获取一个 handle to the vehicle's 底盘 body.
    std::shared_ptr<MotionBodyAuxRef> GetBody() const { return m_body; }

    /// 获取一个 pointer to the containing system.
    MotionSystem* GetSystem() const { return m_body->GetSystem(); }

    /// Get the global location of the 底盘 reference frame origin.
    const MotionVector<>& GetPos() const;

    /// Get the orientation of the 底盘 reference frame.
    /// 返回一个 rotation with respect to the global reference frame.
    MotionQuaternion<> GetRot() const;

    /// 获取 global location of the driver.
    MotionVector<> GetDriverPos() const;

    /// 获取 vehicle speed.
    /// 返回 speed measured at the origin of the 底盘 reference frame.
    double GetSpeed() const;

    /// Get the speed of the 底盘 COM.
    /// 返回 speed measured at the 底盘 center of mass.
    double GetCOMSpeed() const;

    /// 获取 global position of the specified point.
    /// The point is assumed to be given relative to the 底盘 reference frame.
    /// The returned location is expressed in the global reference frame.
    MotionVector<> GetPointLocation(const MotionVector<>& locpos) const;

    /// 获取 global velocity of the specified point.
    /// The point is assumed to be given relative to the 底盘 reference frame.
    /// The returned velocity is expressed in the global reference frame.
    MotionVector<> GetPointVelocity(const MotionVector<>& locpos) const;

    /// 获取 acceleration at the specified point.
    /// The point is assumed to be given relative to the 底盘 reference frame.
    /// The returned acceleration is expressed in the 底盘 reference frame.
    MotionVector<> GetPointAcceleration(const MotionVector<>& locpos) const;

    /// Initialize the 底盘 at the specified global position and orientation.
    /// The initial position and forward velocity are assumed to be given in the current world frame.
    virtual void Initialize(MotionSystem* system,                ///< [in] containing system
                            const MotionCoordsys<>& 底盘Pos,  ///< [in] absolute 底盘 position
                            double 底盘FwdVel,            ///< [in] initial 底盘 forward velocity
                            int collision_family = 0         ///< [in] 底盘 collision family
    );

    /// Enable/disable contact for the 底盘. This function controls contact of
    /// the 底盘 with all other collision shapes in the simulation.
    virtual void SetCollide(bool state) = 0;

    /// Set the "fixed to ground" status of the 底盘 body.
    void SetFixed(bool val) { m_body->SetBodyFixed(val); }

    /// Return true if the 底盘 body is fixed to ground.
    bool IsFixed() const { return m_body->GetBodyFixed(); }

    /// Return true if the vehicle model contains bushings.
    bool HasBushings() const { return m_bushings->GetNumLoads() > 0; }

    /// Add a marker on the 底盘 body at the specified position (relative to the 底盘 reference frame).
    /// If called before initialization, this function has no effect.
    void AddMarker(const std::string& name,  ///< [in] marker name
                   const MotionCoordsys<>& pos   ///< [in] marker position relative to 底盘 reference frame
    );

    const std::vector<std::shared_ptr<MotionMarker>>& GetMarkers() const { return m_markers; }

    /// Set parameters and enable aerodynamic drag force calculation.
    /// By default, aerodynamic drag force calculation is disabled.
    void SetAerodynamicDrag(double Cd,          ///< [in] drag coefficient
                            double area,        ///< [in] reference area
                            double air_density  ///< [in] air density
    );

    /// Update the state of the 底盘 subsystem.
    /// The base class implementation applies all defined external forces to the 底盘 body.
    virtual void Synchronize(double time);

    /// 工具函数 function to add a joint (kinematic or bushing) to the vehicle system.
    void AddJoint(std::shared_ptr<MotionVehicleJoint> joint);

    /// 工具函数 function to remove a joint (kinematic or bushing) from the vehicle system.
    static void RemoveJoint(std::shared_ptr<MotionVehicleJoint> joint);

    /// 基类 for a user-defined custom force acting on the 底盘 body.
    class ExternalForce {
      public:
        virtual ~ExternalForce() {}

        /// The external load is updated at each vehicle synchronization.
        /// A derived class must load the current values for the external force and its application point on the 底盘
        /// body, both assumed to be provided in the 底盘 body local frame.
        virtual void Update(double time, const MotionChassis& chassis, MotionVector<>& force, MotionVector<>& point) {}
    };

    /// 工具函数 force to add an external load to the chassis body.
    void AddExternalForce(std::shared_ptr<ExternalForce> force);

    virtual void InitializeInertiaProperties() override;
    virtual void UpdateInertiaProperties() override;

  protected:
    virtual double GetBodyMass() const = 0;
    virtual MotionFrame<> GetBodyCOMFrame() const = 0;
    virtual MotionMatrix33<> GetBodyInertia() const = 0;

    std::shared_ptr<MotionBodyAuxRef> m_body;                  ///< handle to the 底盘 body
    std::shared_ptr<MotionLoadContainer> m_bushings;           ///< load container for vehicle bushings
    std::shared_ptr<MotionLoadContainer> m_container_forces;   ///< load container for external forces
    std::vector<std::shared_ptr<ExternalForce>> m_forces;  ///< external forces
    std::vector<std::shared_ptr<MotionMarker>> m_markers;      ///< list of user-defined markers
    bool m_fixed;                                          ///< is the 底盘 body fixed to ground?
};

// -----------------------------------------------------------------------------

/// 基类 for a rear 底盘 vehicle subsystem.
/// A rear 底盘 is attached (through one of the provided ChassisConnector templates) to another 底盘.
/// As such, a rear 底盘 is initialized with a position relative to the other 底盘.
class MOTION_VEHICLE_API MotionChassisRear : public MotionChassis {
  public:
    /// Construct a rear 底盘 subsystem with the specified name.
    MotionChassisRear(const std::string& name);

    virtual ~MotionChassisRear() {}

    /// Get the location (in the local frame of this 底盘) of the connection to the front 底盘.
    virtual const MotionVector<>& GetLocalPosFrontConnector() const = 0;

    /// Initialize the rear 底盘 relative to the specified front 底盘.
    /// The orientation is set to be the same as that of the front 底盘 while the location is based on the connector
    /// position on the front and rear 底盘.
    virtual void Initialize(std::shared_ptr<MotionChassis> 底盘,  ///< [in] front 底盘
                            int collision_family = 0             ///< [in] 底盘 collision family
    );

  private:
    /// No driver in a rear 底盘.
    virtual MotionCoordsys<> GetLocalDriverCoordsys() const override final { return MotionCoordsys<>(); }

    /// A rear 底盘 cannot be initialized as a root body.
    virtual void Initialize(MotionSystem* system,
                            const MotionCoordsys<>& chassisPos,
                            double chassisFwdVel,
                            int collision_family = 0) override final {}
};

/// Vector of handles to rear 底盘 subsystems.
typedef std::vector<std::shared_ptr<MotionChassisRear>> MotionChassisRearList;

// -----------------------------------------------------------------------------

/// 基类 for a 底盘 connector subsystem.
class MOTION_VEHICLE_API MotionChassisConnector : public MotionPart {
  public:
    MotionChassisConnector(const std::string& name);

    virtual ~MotionChassisConnector() {}

    /// Initialize this 底盘 connector subsystem.
    /// The subsystem is initialized by attaching it to the specified front and rear
    /// 底盘 bodies at the specified location (with respect to and expressed in
    /// the reference frame of the front 底盘).
    virtual void Initialize(std::shared_ptr<MotionChassis> front,    ///< [in] front 底盘
                            std::shared_ptr<MotionChassisRear> rear  ///< [in] rear 底盘
                            ) = 0;

    /// Update the state of this connector subsystem at the current time.
    /// The connector subsystem is provided the current 转向 driver input (a
    /// value between -1 and +1).  Positive 转向 input indicates 转向
    /// to the left. This function is called during the vehicle update.
    /// The default implementation is no-op.
    virtual void Synchronize(double time,                           ///< [in] current time
                             const DriverInputs& driver_inputs  ///< [in] current driver inputs
    ) {}

  private:
    virtual void InitializeInertiaProperties() override;
    virtual void UpdateInertiaProperties() override;
};

/// Vector of handles to rear 底盘 subsystems.
typedef std::vector<std::shared_ptr<MotionChassisConnector>> MotionChassisConnectorList;

/// @} vehicle

}  // end namespace vehicle
}  // end namespace motion

#endif
