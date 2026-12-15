#ifndef RCCAR_H
#define RCCAR_H

#include <array>
#include <string>

#include "motion/models/ApiModels.h"
#include "motion/models/vehicle/rccar/RCCar_Vehicle.h"
#include "motion/models/vehicle/rccar/RCCar_SimpleMapPowertrain.h"
#include "motion/models/vehicle/rccar/RCCar_RigidTire.h"
#include "motion/models/vehicle/rccar/RCCar_TMeasyTire.h"

using namespace motion;
using namespace motion::vehicle;

namespace motion {
namespace vehicle {
namespace rccar {

/// @addtogroup vehicle_模型s_rccar
/// @{

/// Definition of the RCCar assembly.
/// This class encapsulates a concrete wheeled vehicle 模型 with parameters corresponding to
/// a RC car, the powertrain 模型, and the 4 tires. It provides wrappers to access the different
/// systems and subsystems, functions for specifying the tire types, as well as functions for
/// controlling the visualization mode of each component.
class MOTION_MODELS_API RCCar {
  public:
    RCCar();
    RCCar(MotionSystem* system);

    ~RCCar();

    void SetContactMethod(MotionContactMethod val) { m_contactMethod = val; }

    void SetChassisFixed(bool val) { m_fixed = val; }
    void SetChassisCollisionType(CollisionType val) { m_chassisCollisionType = val; }

    void SetTireType(TireModelType val) { m_tireType = val; }

    void SetInitPosition(const MotionCoordsys<>& pos) { m_initPos = pos; }
    void SetInitFwdVel(double fwdVel) { m_initFwdVel = fwdVel; }
    void SetInitWheelAngVel(const std::vector<double>& omega) { m_initOmega = omega; }

    void SetTireStepSize(double step_size) { m_tire_step_size = step_size; }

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

    /// Set parameters for tuning engine map.
    void SetMaxMotorVoltageRatio(double voltage_ratio) { m_voltage_ratio = voltage_ratio; }

    /// Set stall torque.
    void SetStallTorque(double stall_torque) { m_stall_torque = stall_torque; }

    /// Set tire rolling friction coefficient.
    void SetTireRollingResistance(double rolling_resistance) { m_rolling_friction_coeff = rolling_resistance; }
    
    /// Set coefficients for motor resistance torque.
    void SetMotorResistanceCoefficients(double c0, double c1) {
        m_motor_resistance_c0 = c0;
        m_motor_resistance_c1 = c1;
    }

    void Synchronize(double time, const DriverInputs& driver_inputs, const MotionTerrain& terrain);
    void Advance(double step);

    void LogHardpointLocations() { m_vehicle->LogHardpointLocations(); }
    void DebugLog(int what) { m_vehicle->DebugLog(what); }

  protected:
    MotionContactMethod m_contactMethod;
    CollisionType m_chassisCollisionType;
    bool m_fixed;

    TireModelType m_tireType;

    double m_tire_step_size;

    MotionCoordsys<> m_initPos;
    double m_initFwdVel;
    std::vector<double> m_initOmega;

    bool m_apply_drag;
    double m_Cd;
    double m_area;
    double m_air_density;

    MotionSystem* m_system;
    RCCar_Vehicle* m_vehicle;

    double m_tire_mass;

    double m_stall_torque;
    double m_voltage_ratio;
    double m_rolling_friction_coeff;
    double m_motor_resistance_c0;
    double m_motor_resistance_c1;
};

/// @} vehicle_模型s_rccar

}  // namespace rccar
}  // namespace vehicle
}  // namespace motion

#endif
