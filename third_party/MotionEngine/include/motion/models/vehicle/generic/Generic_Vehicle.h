#ifndef GENERIC_VEHICLE_H
#define GENERIC_VEHICLE_H

#include "motion/core/Coordsys.h"
#include "motion/physics/System.h"
#include "motion/physics/MaterialSurface.h"

#include "motion/vehicle/wheeled_vehicle/WheeledVehicle.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace generic {

/// @addtogroup vehicle_模型s_generic
/// @{

/// Definition of a Generic wheeled vehicle.
/// This 2-axle vehicle is used as a sandbox for testing the various templates for wheeled vehicle
/// subsystems (suspensions, steering, tires, etc.)
class MOTION_MODELS_API Generic_Vehicle : public MotionWheeledVehicle {
  public:
    Generic_Vehicle(const bool fixed, SuspensionTypeWV suspType, MotionContactMethod contactMethod = MotionContactMethod::NSC);

    ~Generic_Vehicle() {}

    virtual int GetNumberAxles() const override { return 2; }

    virtual double GetWheelbase() const override { return 3.378; }
    virtual double GetMinTurningRadius() const override { return 8.0; }
    virtual double GetMaxSteeringAngle() const override { return 25 * MOTION_DEG_TO_RAD; }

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
    SuspensionTypeWV m_suspType;
};

/// @} vehicle_模型s_generic

}  // end namespace generic
}  // end namespace vehicle
}  // end namespace motion

#endif
