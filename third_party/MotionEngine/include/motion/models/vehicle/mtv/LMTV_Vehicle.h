#ifndef LMTV_VEHICLE_H
#define LMTV_VEHICLE_H

#include "motion/vehicle/wheeled_vehicle/WheeledVehicle.h"

#include "motion/models/ApiModels.h"
#include "motion/models/vehicle/VehicleModelDefs.h"

namespace motion {
namespace vehicle {
namespace fmtv {

/// @addtogroup vehicle_模型s_fmtv
/// @{

/// LMTV vehicle system.
class MOTION_MODELS_API LMTV_Vehicle : public MotionWheeledVehicle {
  public:
    LMTV_Vehicle(const bool fixed,
                 BrakeType brake_type,
                 SteeringTypeWV steering_model,
                 MotionContactMethod contact_method = MotionContactMethod::NSC,
                 CollisionType chassis_collision_type = CollisionType::NONE);

    LMTV_Vehicle(MotionSystem* system,
                 const bool fixed,
                 BrakeType brake_type,
                 SteeringTypeWV steering_model,
                 CollisionType chassis_collision_type = CollisionType::NONE);

    ~LMTV_Vehicle();

    virtual int GetNumberAxles() const override { return 2; }

    virtual double GetWheelbase() const override { return 3.8; }
    virtual double GetMinTurningRadius() const override { return 11.0; }
    virtual double GetMaxSteeringAngle() const override { return 24.6 * MOTION_DEG_TO_RAD; }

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
    void Create(bool fixed, BrakeType brake_type, SteeringTypeWV steering_model, CollisionType chassis_collision_type);

    std::vector<double> m_omega;
};

/// @} vehicle_模型s_fmtv

}  // namespace fmtv
}  // end namespace vehicle
}  // end namespace motion

#endif
