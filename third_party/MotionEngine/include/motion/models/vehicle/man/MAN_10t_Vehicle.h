#ifndef MAN10T_VEHICLE_H
#define MAN10T_VEHICLE_H

#include "motion/models/ApiModels.h"
#include "motion/models/vehicle/VehicleModelDefs.h"

#include "motion/vehicle/wheeled_vehicle/WheeledVehicle.h"

namespace motion {
namespace vehicle {
namespace man {

/// @addtogroup vehicle_模型s_man
/// @{

class MOTION_MODELS_API MAN_10t_Vehicle : public MotionWheeledVehicle {
  public:
    MAN_10t_Vehicle(const bool fixed,
                    BrakeType brake_type,
                    MotionContactMethod contact_method = MotionContactMethod::NSC,
                    CollisionType chassis_collision_type = CollisionType::NONE,
                    bool use_8WD_drivetrain = false);

    MAN_10t_Vehicle(MotionSystem* system,
                    const bool fixed,
                    BrakeType brake_type,
                    CollisionType chassis_collision_type = CollisionType::NONE,
                    bool use_8WD_drivetrain = false);

    ~MAN_10t_Vehicle();

    virtual int GetNumberAxles() const override { return 4; }
    virtual double GetWheelbase() const override { return 6.3; }  // average wheelbase
    virtual double GetMinTurningRadius() const override { return 13.1; }
    virtual double GetMaxSteeringAngle() const override { return 39.0 * MOTION_DEG_TO_RAD; }

    void SetInitWheelAngVel(const std::vector<double>& omega) {
        assert(omega.size() == 8);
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

    bool m_use_8WD_drivetrain;
};

/// @} vehicle_模型s_man

}  // namespace man
}  // end namespace vehicle
}  // end namespace motion

#endif
