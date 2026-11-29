#ifndef UAZBUS_H
#define UAZBUS_H

#include <array>
#include <string>

#include "motion/models/ApiModels.h"
#include "motion/models/vehicle/uaz/UAZBUS_Vehicle.h"
#include "motion/models/vehicle/uaz/UAZBUS_SimpleMapPowertrain.h"
#include "motion/models/vehicle/uaz/UAZBUS_RigidTire.h"
#include "motion/models/vehicle/uaz/UAZBUS_TMeasyTire.h"
#include "motion/models/vehicle/uaz/UAZBUS_Pac02Tire.h"

namespace motion {
namespace vehicle {
namespace uaz {

/// @addtogroup vehicle_模型s_uaz
/// @{

/// Definition of the UAZ assembly.
/// This class encapsulates a concrete wheeled vehicle 模型 with parameters corresponding to
/// a UAZ vehicle, the powertrain 模型, and the 4 tires.
class MOTION_MODELS_API UAZBUS {
  public:
    UAZBUS();
    UAZBUS(MotionSystem* system);

    ~UAZBUS();

    void SetContactMethod(MotionContactMethod val) { m_contactMethod = val; }

    void SetChassisFixed(bool val) { m_fixed = val; }
    void SetChassisCollisionType(CollisionType val) { m_chassisCollisionType = val; }

    void SetBrakeType(BrakeType brake_type) { m_brake_type = brake_type; }
    void SetTireType(TireModelType val) { m_tireType = val; }

    // void setSteeringType(SteeringTypeWV val) { m_steeringType = val; }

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

    void LogHardpointLocations() { m_vehicle->LogHardpointLocations(); }
    void DebugLog(int what) { m_vehicle->DebugLog(what); }

  protected:
    MotionSystem* m_system;
    UAZBUS_Vehicle* m_vehicle;

    MotionContactMethod m_contactMethod;
    CollisionType m_chassisCollisionType;
    bool m_fixed;
    bool m_brake_locking;

    BrakeType m_brake_type;
    TireModelType m_tireType;

    double m_tire_step_size;

    SteeringTypeWV m_steeringType;

    MotionCoordsys<> m_initPos;
    double m_initFwdVel;
    std::vector<double> m_initOmega;

    bool m_apply_drag;
    double m_Cd;
    double m_area;
    double m_air_density;

    double m_tire_mass;
};

/// @} vehicle_模型s_uaz

}  // end namespace uaz
}  // end namespace vehicle
}  // end namespace motion

#endif
