#ifndef KRAZ_TRACTOR_H
#define KRAZ_TRACTOR_H

#include "motion/vehicle/wheeled_vehicle/WheeledVehicle.h"

#include "motion/models/ApiModels.h"
#include "motion/models/vehicle/VehicleModelDefs.h"

namespace motion {
namespace vehicle {
namespace kraz {

/// @addtogroup vehicle_模型s_kraz
/// @{

/// Kraz tractor system.
class MOTION_MODELS_API Kraz_tractor : public MotionWheeledVehicle {
  public:
    Kraz_tractor(bool fixed, MotionContactMethod contactMethod = MotionContactMethod::NSC);
    Kraz_tractor(MotionSystem* system, bool fixed);
    ~Kraz_tractor() {}

    virtual int GetNumberAxles() const override { return 3; }

    virtual double GetWheelbase() const override { return 4.78; }
    virtual double GetMinTurningRadius() const override { return 7.7; }
    virtual double GetMaxSteeringAngle() const override { return 30 * motion::MOTION_DEG_TO_RAD; }

    double GetSpringForce(int axle, VehicleSide side) const;
    double GetSpringLength(int axle, VehicleSide side) const;
    double GetSpringDeformation(int axle, VehicleSide side) const;

    double GetShockForce(int axle, VehicleSide side) const;
    double GetShockLength(int axle, VehicleSide side) const;
    double GetShockVelocity(int axle, VehicleSide side) const;

    virtual void Initialize(const MotionCoordsys<>& chassisPos, double chassisFwdVel = 0) override;

    // Log debugging information
    void LogHardpointLocations();  /// suspension hardpoints at design
    void DebugLog(int what);       /// shock forces and lengths, constraints, etc.

  private:
    void Create(bool fixed);
};

/// @} vehicle_模型s_kraz

}  // end namespace kraz
}  // end namespace vehicle
}  // end namespace motion

#endif
