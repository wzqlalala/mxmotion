#ifndef GATOR_H
#define GATOR_H

#include <array>
#include <string>

#include "motion/models/ApiModels.h"
#include "motion/models/vehicle/gator/Gator_Vehicle.h"

namespace motion {
namespace vehicle {
namespace gator {

/// @addtogroup vehicle_模型s_gator
/// @{

/// Definition of the Gator assembly.
/// This class encapsulates a concrete wheeled vehicle 模型 with parameters corresponding to
/// a Gator 模型 E4X2, the powertrain 模型, and the 4 tires.
class MOTION_MODELS_API Gator {
  public:
    Gator();
    Gator(MotionSystem* system);

    ~Gator();

    void SetContactMethod(MotionContactMethod contact_method) { m_contact_method = contact_method; }

    void SetChassisFixed(bool val) { m_fixed = val; }
    void SetChassisCollisionType(CollisionType chassis_collision_type) {
        m_chassis_collision_type = chassis_collision_type;
    }

    void SetBrakeType(BrakeType brake_type) { m_brake_type = brake_type; }
    void SetDrivelineType(DrivelineTypeWV driveline_type) { m_driveline_type = driveline_type; }
    void SetTireType(TireModelType tire_type) { m_tire_type = tire_type; }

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

    void SetAerodynamicDrag(double Cd, double area, double air_density);

    void SetChassisVisualizationType(VisualizationType vis) { m_vehicle->SetChassisVisualizationType(vis); }
    void SetSuspensionVisualizationType(VisualizationType vis) { m_vehicle->SetSuspensionVisualizationType(vis); }
    void SetSteeringVisualizationType(VisualizationType vis) { m_vehicle->SetSteeringVisualizationType(vis); }
    void SetWheelVisualizationType(VisualizationType vis);
    void SetTireVisualizationType(VisualizationType vis) { m_vehicle->SetTireVisualizationType(vis); }

    void Synchronize(double time, const DriverInputs& driver_inputs, const MotionTerrain& terrain);
    void Advance(double step);

    void LogHardpointLocations() { m_vehicle->LogHardpointLocations(); }
    void DebugLog(int what) { m_vehicle->DebugLog(what); }

  protected:
    MotionContactMethod m_contact_method;
    CollisionType m_chassis_collision_type;
    bool m_fixed;
    bool m_brake_locking;

    DrivelineTypeWV m_driveline_type;
    BrakeType m_brake_type;
    TireModelType m_tire_type;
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
    Gator_Vehicle* m_vehicle;

    double m_tire_mass;
};

/// @} vehicle_模型s_gator

}  // end namespace gator
}  // end namespace vehicle
}  // end namespace motion

#endif
