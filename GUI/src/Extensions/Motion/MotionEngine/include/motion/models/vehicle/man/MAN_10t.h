#ifndef MAN10T_H
#define MAN10T_H

#include <array>
#include <string>

#include "motion/models/ApiModels.h"
#include "motion/models/vehicle/man/MAN_10t_Vehicle.h"
#include "motion/models/vehicle/man/MAN_7t_SimpleMapPowertrain.h"
#include "motion/models/vehicle/man/MAN_7t_SimpleCVTPowertrain.h"
#include "motion/models/vehicle/man/MAN_5t_TMeasyTire.h"

namespace motion {
namespace vehicle {
namespace man {

/// @addtogroup vehicle_模型s_man
/// @{

/// Wrapper class for 模型ing an entire MAN 10t vehicle assembly
/// (including the vehicle itself, the powertrain, and the tires).
class MOTION_MODELS_API MAN_10t {
  public:
    MAN_10t();
    MAN_10t(MotionSystem* system);

    ~MAN_10t();

    void SetContactMethod(MotionContactMethod val) { m_contactMethod = val; }

    void SetChassisFixed(bool val) { m_fixed = val; }
    void SetChassisCollisionType(CollisionType val) { m_chassisCollisionType = val; }

    void SetDriveline8WD(bool val) { m_use_8WD_drivetrain = val; }
    void SetPowertrainType(PowertrainModelType val) { m_powertrainType = val; }
    void SetBrakeType(BrakeType brake_type) { m_brake_type = brake_type; }
    void SetTireType(TireModelType val) { m_tireType = val; }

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
    bool m_brake_locking;

    PowertrainModelType m_powertrainType;
    BrakeType m_brake_type;
    TireModelType m_tireType;
    bool m_use_8WD_drivetrain;

    double m_tire_step_size;

    MotionCoordsys<> m_initPos;
    double m_initFwdVel;
    std::vector<double> m_initOmega;

    bool m_apply_drag;
    double m_Cd;
    double m_area;
    double m_air_density;

    MotionSystem* m_system;
    MAN_10t_Vehicle* m_vehicle;

    double m_tire_mass;
};

/// @} vehicle_模型s_man

}  // namespace man
}  // end namespace vehicle
}  // end namespace motion

#endif
