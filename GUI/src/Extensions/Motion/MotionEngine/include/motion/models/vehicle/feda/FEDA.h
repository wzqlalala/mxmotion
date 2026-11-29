#ifndef FEDA_H
#define FEDA_H

#include <array>
#include <string>

#include "motion/models/ApiModels.h"
#include "motion/models/vehicle/feda/FEDA_Vehicle.h"
#include "motion/models/vehicle/feda/FEDA_Powertrain.h"
#include "motion/models/vehicle/feda/FEDA_SimpleMapPowertrain.h"
#include "motion/models/vehicle/feda/FEDA_RigidTire.h"
#include "motion/models/vehicle/feda/FEDA_Pac02Tire.h"

namespace motion {
namespace vehicle {
namespace feda {

/// @addtogroup vehicle_模型s_feda
/// @{

/// Definition of the FED-alpha assembly.
/// This class encapsulates a concrete wheeled vehicle 模型 with parameters corresponding to
/// a FED-alpha, the powertrain 模型, and the 4 tires. It provides wrappers to access the different
/// systems and subsystems, functions for specifying the driveline, powertrain, and tire types,
/// as well as functions for controlling the visualization mode of each component.
class MOTION_MODELS_API FEDA {
  public:
    enum class DamperMode { FSD, PASSIVE_LOW, PASSIVE_HIGH };
    FEDA();
    FEDA(MotionSystem* system);

    ~FEDA();

    void SetContactMethod(MotionContactMethod val) { m_contactMethod = val; }

    void SetChassisFixed(bool val) { m_fixed = val; }
    void SetChassisCollisionType(CollisionType val) { m_chassisCollisionType = val; }

    void SetBrakeType(BrakeType brake_type) { m_brake_type = brake_type; }
    void SetPowertrainType(PowertrainModelType val) { m_powertrain_type = val; }

    void SetTireType(TireModelType val) { m_tireType = val; }
    void SetTireCollisionType(MotionTire::CollisionType collType) { m_tire_collision_type = collType; }
    void SetTirePressureLevel(unsigned int pressure_level = 2) { m_tire_pressure_level = pressure_level; }

    void SetInitPosition(const MotionCoordsys<>& pos) { m_initPos = pos; }
    void SetInitFwdVel(double fwdVel) { m_initFwdVel = fwdVel; }
    void SetInitWheelAngVel(const std::vector<double>& omega) { m_initOmega = omega; }

    void SetTireStepSize(double step_size) { m_tire_step_size = step_size; }

    void SetRideHeight_Low() { m_ride_height_config = 0; }
    void SetRideHeight_OnRoad() { m_ride_height_config = 1; }
    void SetRideHeight_ObstacleCrossing() { m_ride_height_config = 2; }

    void SetDamperMode(DamperMode theDamperMode = DamperMode::FSD);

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
    void SetWheelVisualizationType(VisualizationType vis) { m_vehicle->SetWheelVisualizationType(vis); }
    void SetTireVisualizationType(VisualizationType vis) { m_vehicle->SetTireVisualizationType(vis); }

    void Synchronize(double time, const DriverInputs& driver_inputs, const MotionTerrain& terrain);
    void Advance(double step);

    void LogHardpointLocations() { m_vehicle->LogHardpointLocations(); }
    void DebugLog(int what) { m_vehicle->DebugLog(what); }

  protected:
    MotionContactMethod m_contactMethod;
    CollisionType m_chassisCollisionType;
    bool m_fixed;

    TireModelType m_tireType;
    BrakeType m_brake_type;
    PowertrainModelType m_powertrain_type;

    double m_tire_step_size;

    MotionCoordsys<> m_initPos;
    double m_initFwdVel;
    std::vector<double> m_initOmega;

    bool m_apply_drag;
    double m_Cd;
    double m_area;
    double m_air_density;

    MotionSystem* m_system;
    FEDA_Vehicle* m_vehicle;

    double m_tire_mass;

    unsigned int m_tire_pressure_level;

    int m_ride_height_config;
    int m_damper_mode;

    MotionTire::CollisionType m_tire_collision_type;
};

/// @} vehicle_模型s_feda

}  // namespace feda
}  // end namespace vehicle
}  // end namespace motion

#endif
