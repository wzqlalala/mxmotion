#ifndef HMMWV_H
#define HMMWV_H

#include <array>
#include <string>

#include "motion/vehicle/Powertrain.h"
#include "motion/vehicle/wheeled_vehicle/Tire.h"

#include "motion/models/ApiModels.h"
#include "motion/models/vehicle/hmmwv/HMMWV_VehicleFull.h"
#include "motion/models/vehicle/hmmwv/HMMWV_VehicleReduced.h"

namespace motion {
namespace vehicle {
namespace hmmwv {

/// @addtogroup vehicle_模型s_hmmwv
/// @{

/// Definition of the HMMWV assembly.
/// This class encapsulates a concrete wheeled vehicle 模型 with parameters corresponding to
/// a HMMWV, the powertrain 模型, and the 4 tires. It provides wrappers to access the different
/// systems and subsystems, functions for specifying the driveline, powertrain, and tire types,
/// as well as functions for controlling the visualization mode of each component.
/// Note that this is an abstract class which cannot be instantiated.  Instead, use one of the
/// concrete classes HMMWV_Full or HMMWV_Reduced.
class MOTION_MODELS_API HMMWV {
  public:
    virtual ~HMMWV();

    void SetContactMethod(MotionContactMethod val) { m_contactMethod = val; }
    void SetCollisionSystemType(collision::MotionCollisionSystemType collsys_type) { m_collsysType = collsys_type; }

    void SetChassisFixed(bool val) { m_fixed = val; }
    void SetChassisCollisionType(CollisionType val) { m_chassisCollisionType = val; }

    void SetSteeringType(SteeringTypeWV val) { m_steeringType = val; }
    void SetDriveType(DrivelineTypeWV val) { m_driveType = val; }
    void SetBrakeType(BrakeType brake_type) { m_brake_type = brake_type; }
    void SetPowertrainType(PowertrainModelType val) { m_powertrainType = val; }
    void SetTireType(TireModelType val) { m_tireType = val; }

    void SetTireCollisionType(MotionTire::CollisionType collision_type) { m_tire_collision_type = collision_type; }

    void SetInitPosition(const MotionCoordsys<>& pos) { m_initPos = pos; }
    void SetInitFwdVel(double fwdVel) { m_initFwdVel = fwdVel; }
    void SetInitWheelAngVel(const std::vector<double>& omega) { m_initOmega = omega; }

    void SetTireStepSize(double step_size) { m_tire_step_size = step_size; }

    void EnableBrakeLocking(bool lock) { m_brake_locking = lock; }

    MotionSystem* GetSystem() const { return m_vehicle->GetSystem(); }
    MotionWheeledVehicle& GetVehicle() const { return *m_vehicle; }
    std::shared_ptr<MotionChassis> GetChassis() const { return m_vehicle->GetChassis(); }
    std::shared_ptr<MotionBodyAuxRef> GetChassisBody() const { return m_vehicle->GetChassisBody(); }
    std::shared_ptr<MotionPowertrain> GetPowertrain() const { return m_vehicle->GetPowertrain(); }

    void Initialize();

    void LockAxleDifferential(int axle, bool lock) { m_vehicle->LockAxleDifferential(axle, lock); }
    void LockCentralDifferential(int which, bool lock) { m_vehicle->LockCentralDifferential(which, lock); }

    void SetAerodynamicDrag(double Cd, double area, double air_density);

    void SetChassisVisualizationType(VisualizationType vis) { m_vehicle->SetChassisVisualizationType(vis); }
    void SetSuspensionVisualizationType(VisualizationType vis) { m_vehicle->SetSuspensionVisualizationType(vis); }
    void SetSteeringVisualizationType(VisualizationType vis) { m_vehicle->SetSteeringVisualizationType(vis); }
    void SetWheelVisualizationType(VisualizationType vis) { m_vehicle->SetWheelVisualizationType(vis); }
    void SetTireVisualizationType(VisualizationType vis) { m_vehicle->SetTireVisualizationType(vis); }

    void Synchronize(double time, const DriverInputs& driver_inputs, const MotionTerrain& terrain);
    void Advance(double step);

  protected:
    // Protected constructors -- this class cannot be instantiated by itself.
    HMMWV();
    HMMWV(MotionSystem* system);

    virtual HMMWV_Vehicle* CreateVehicle() = 0;

    MotionContactMethod m_contactMethod;
    collision::MotionCollisionSystemType m_collsysType;
    CollisionType m_chassisCollisionType;
    bool m_fixed;
    bool m_brake_locking;

    SteeringTypeWV m_steeringType;
    DrivelineTypeWV m_driveType;
    PowertrainModelType m_powertrainType;
    BrakeType m_brake_type;
    TireModelType m_tireType;
    MotionTire::CollisionType m_tire_collision_type;

    double m_tire_step_size;

    MotionCoordsys<> m_initPos;
    double m_initFwdVel;
    std::vector<double> m_initOmega;

    bool m_apply_drag;
    double m_Cd;
    double m_area;
    double m_air_density;

    MotionSystem* m_system;
    HMMWV_Vehicle* m_vehicle;

    double m_tire_mass;
};

/// Definition of a HMMWV vehicle assembly (vehicle, powertrain, and tires), using full
/// double wishbone suspensions (i.e., suspensions that include rigid bodies for the upper
/// and lower control arms) and a Pitman arm steering mechanism.
class MOTION_MODELS_API HMMWV_Full : public HMMWV {
  public:
    HMMWV_Full();
    HMMWV_Full(MotionSystem* system);

    /// Force a rigid steering column (PITMAN_ARM_SHAFTS only).
    /// Default: false (compliant column).
    void SetRigidSteeringColumn(bool val) { m_rigidColumn = val; }

    /// Use rigid bodies and joints to 模型 the tierods.
    /// Default: false (tierods 模型led with distance constraints).
    void UseTierodBodies(bool val) { m_use_tierod_bodies = val; }

    void LogHardpointLocations() { ((HMMWV_VehicleFull*)m_vehicle)->LogHardpointLocations(); }
    void DebugLog(int what) { ((HMMWV_VehicleFull*)m_vehicle)->DebugLog(what); }

  private:
    virtual HMMWV_Vehicle* CreateVehicle() override;

    bool m_use_tierod_bodies;       ///< tierod bodies + joints (true) or distance constraints (false)
    bool m_rigidColumn;             ///< only used with PITMAN_ARM_SHAFT
};

/// Definition of a HMMWV vehicle assembly (vehicle, powertrain, and tires), using reduced
/// double wishbone suspensions (i.e., suspensions that replace the upper and lower control
/// arms with distance constraints) and a rack-pinion steering mechanism.
class MOTION_MODELS_API HMMWV_Reduced : public HMMWV {
  public:
    HMMWV_Reduced();
    HMMWV_Reduced(MotionSystem* system);

  private:
    virtual HMMWV_Vehicle* CreateVehicle() override;
};

/// @} vehicle_模型s_hmmwv

}  // end namespace hmmwv
}  // end namespace vehicle
}  // end namespace motion

#endif
