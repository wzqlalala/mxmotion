#ifndef GATOR_VEHICLE_H
#define GATOR_VEHICLE_H

#include "motion/vehicle/wheeled_vehicle/WheeledVehicle.h"

#include "motion/models/ApiModels.h"
#include "motion/models/vehicle/VehicleModelDefs.h"

namespace motion {
namespace vehicle {
namespace gator {

/// @addtogroup vehicle_模型s_gator
/// @{

/// Gator vehicle system.
class MOTION_MODELS_API Gator_Vehicle : public MotionWheeledVehicle {
  public:
    Gator_Vehicle(const bool fixed,
                  DrivelineTypeWV driveline_type,
                  BrakeType brake_type,
                  MotionContactMethod contact_method,
                  CollisionType chassis_collision_type);

    Gator_Vehicle(MotionSystem* system,
                  const bool fixed,
                  DrivelineTypeWV driveline_type,
                  BrakeType brake_type,
                  CollisionType chassis_collision_type);

    ~Gator_Vehicle();

    virtual int GetNumberAxles() const override { return 2; }

    virtual double GetWheelbase() const override { return 2.776; }
    virtual double GetMinTurningRadius() const override { return 7.6; }
    virtual double GetMaxSteeringAngle() const override { return 25.0 * MOTION_DEG_TO_RAD; }

    void SetInitWheelAngVel(const std::vector<double>& omega) {
        assert(omega.size() == 4);
        m_omega = omega;
    }

    double GetShockForce(int axle, VehicleSide side) const;
    double GetShockLength(int axle, VehicleSide side) const;
    double GetShockVelocity(int axle, VehicleSide side) const;

    virtual void Initialize(const MotionCoordsys<>& chassisPos, double chassisFwdVel = 0) override;

    // Log debugging information
    void LogHardpointLocations();  /// suspension hardpoints at design
    void DebugLog(int what);       /// shock forces and lengths, constraints, etc.

  private:
    void Create(bool fixed, DrivelineTypeWV driveline_type, BrakeType brake_type, CollisionType chassis_collision_type);

    std::vector<double> m_omega;
};

/// @} vehicle_模型s_gator

}  // end namespace gator
}  // end namespace vehicle
}  // end namespace motion

#endif
