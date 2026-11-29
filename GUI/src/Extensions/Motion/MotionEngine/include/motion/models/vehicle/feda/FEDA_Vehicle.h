#ifndef FEDA_VEHICLE_H
#define FEDA_VEHICLE_H

#include <vector>

#include "motion/core/Coordsys.h"
#include "motion/physics/MaterialSurface.h"
#include "motion/physics/System.h"

#include "motion/vehicle/wheeled_vehicle/WheeledVehicle.h"

#include "motion/models/ApiModels.h"
#include "motion/models/vehicle/VehicleModelDefs.h"

namespace motion {
namespace vehicle {
namespace feda {

/// @addtogroup vehicle_模型s_feda
/// @{

/// FEDA vehicle system.
class MOTION_MODELS_API FEDA_Vehicle : public MotionWheeledVehicle {
  public:
    FEDA_Vehicle(const bool fixed = false,
                 BrakeType brake_type = BrakeType::SIMPLE,
                 MotionContactMethod contact_method = MotionContactMethod::NSC,
                 CollisionType chassis_collision_type = CollisionType::NONE,
                 int ride_height = 1,
                 int damperMode = 2);

    FEDA_Vehicle(MotionSystem* system,
                 const bool fixed = false,
                 BrakeType brake_type = BrakeType::SIMPLE,
                 CollisionType chassis_collision_type = CollisionType::NONE,
                 int ride_height = 1,
                 int damperMode = 2);

    ~FEDA_Vehicle();

    virtual int GetNumberAxles() const override { return 2; }

    virtual double GetWheelbase() const override { return 3.302; }
    virtual double GetMinTurningRadius() const override { return 7.7; }
    virtual double GetMaxSteeringAngle() const override { return 27.05 * MOTION_DEG_TO_RAD; }

    void SetInitWheelAngVel(const std::vector<double>& omega) {
        assert(omega.size() == 4);
        m_omega = omega;
    }

    double GetSpringForce(int axle, VehicleSide side) const;
    double GetSpringLength(int axle, VehicleSide side) const;
    double GetSpringDeformation(int axle, VehicleSide side) const;

    double GetShockForce(int axle, VehicleSide side) const;
    double GetShockLength(int axle, VehicleSide side) const;
    double GetShockVelocity(int axle, VehicleSide side) const;

    void SetRideHeight(int theConfig) { m_ride_height = MotionClamp(theConfig, 0, 2); }

    virtual void Initialize(const MotionCoordsys<>& chassisPos, double chassisFwdVel = 0) override;

    // Log debugging information
    void LogHardpointLocations();  /// suspension hardpoints at design
    void DebugLog(int what);       /// shock forces and lengths, constraints, etc.

  private:
    void Create(bool fixed, BrakeType brake_type, CollisionType chassis_collision_type);

    std::vector<double> m_omega;

    int m_ride_height;
    int m_damper_mode;
};

/// @} vehicle_模型s_feda

}  // namespace feda
}  // end namespace vehicle
}  // end namespace motion

#endif
