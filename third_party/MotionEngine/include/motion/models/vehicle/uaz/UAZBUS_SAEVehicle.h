#ifndef UAZBUS_SAE_VEHICLE_H
#define UAZBUS_SAE_VEHICLE_H

#include <vector>

#include "motion/core/Coordsys.h"
#include "motion/physics/MaterialSurface.h"
#include "motion/physics/System.h"

#include "motion/vehicle/wheeled_vehicle/WheeledVehicle.h"

#include "motion/models/ApiModels.h"
#include "motion/models/vehicle/VehicleModelDefs.h"

#include "motion/models/vehicle/uaz/UAZBUS_BrakeSimple.h"
#include "motion/models/vehicle/uaz/UAZBUS_Chassis.h"
#include "motion/models/vehicle/uaz/UAZBUS_Driveline4WD.h"
#include "motion/models/vehicle/uaz/UAZBUS_SAELeafspringAxle.h"
#include "motion/models/vehicle/uaz/UAZBUS_RotaryArm.h"
#include "motion/models/vehicle/uaz/UAZBUS_SimpleMapPowertrain.h"
#include "motion/models/vehicle/uaz/UAZBUS_SAEToeBarLeafspringAxle.h"
#include "motion/models/vehicle/uaz/UAZBUS_Wheel.h"

namespace motion {
namespace vehicle {
namespace uaz {

/// @addtogroup vehicle_模型s_uaz
/// @{

/// UAZ vehicle system.
class MOTION_MODELS_API UAZBUS_SAEVehicle : public MotionWheeledVehicle {
  public:
    UAZBUS_SAEVehicle(const bool fixed = false,
                      SteeringTypeWV steering_model = SteeringTypeWV::PITMAN_ARM,
                      MotionContactMethod contact_method = MotionContactMethod::NSC,
                      CollisionType chassis_collision_type = CollisionType::NONE);

    UAZBUS_SAEVehicle(MotionSystem* system,
                      const bool fixed = false,
                      SteeringTypeWV steering_model = SteeringTypeWV::PITMAN_ARM,
                      CollisionType chassis_collision_type = CollisionType::NONE);

    ~UAZBUS_SAEVehicle();

    virtual int GetNumberAxles() const override { return 2; }

    virtual double GetWheelbase() const override { return 2.3; }
    virtual double GetMinTurningRadius() const override { return 5.8; }
    virtual double GetMaxSteeringAngle() const override { return 27 * MOTION_DEG_TO_RAD; }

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
    void Create(bool fixed, SteeringTypeWV steering_model, CollisionType chassis_collision_type);

    std::vector<double> m_omega;
};

/// @} vehicle_模型s_uaz

}  // end namespace uaz
}  // end namespace vehicle
}  // end namespace motion

#endif
