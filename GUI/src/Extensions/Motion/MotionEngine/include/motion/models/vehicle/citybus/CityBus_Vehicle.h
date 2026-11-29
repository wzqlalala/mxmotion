#ifndef CITYBUS_VEHICLE_H
#define CITYBUS_VEHICLE_H

#include "motion/models/ApiModels.h"
#include "motion/models/vehicle/VehicleModelDefs.h"

#include "motion/vehicle/wheeled_vehicle/WheeledVehicle.h"

namespace motion {
namespace vehicle {
namespace citybus {

/// @addtogroup vehicle_模型s_citybus
/// @{

/// Bus 模型 with two axles and double tires on rear axle.
class MOTION_MODELS_API CityBus_Vehicle : public MotionWheeledVehicle {
  public:
    CityBus_Vehicle(const bool fixed,
                    BrakeType brake_type,
                    MotionContactMethod contact_method = MotionContactMethod::NSC,
                    CollisionType chassis_collision_type = CollisionType::NONE);

    CityBus_Vehicle(MotionSystem* system,
                    const bool fixed,
                    BrakeType brake_type,
                    CollisionType chassis_collision_type = CollisionType::NONE);

    ~CityBus_Vehicle();

    virtual int GetNumberAxles() const override { return 2; }
    virtual double GetWheelbase() const override { return 7.184; }
    virtual double GetMinTurningRadius() const override { return 13.1; }
    virtual double GetMaxSteeringAngle() const override { return 27.0 * MOTION_DEG_TO_RAD; }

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

    virtual void Initialize(const MotionCoordsys<>& chassisPos, double chassisFwdVel = 0) override;

    // Log debugging information
    void LogHardpointLocations();  /// suspension hardpoints at design
    void DebugLog(int what);       /// shock forces and lengths, constraints, etc.

  private:
    void Create(bool fixed, BrakeType brake_type, CollisionType chassis_collision_type);

    std::vector<double> m_omega;
};

/// @} vehicle_模型s_citybus

}  // end namespace citybus
}  // end namespace vehicle
}  // end namespace motion

#endif
