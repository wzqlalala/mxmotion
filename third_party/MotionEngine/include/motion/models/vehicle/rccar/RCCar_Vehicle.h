#ifndef RCCAR_VEHICLE_H
#define RCCAR_VEHICLE_H

#include <vector>

#include "motion/core/Coordsys.h"
#include "motion/physics/MaterialSurface.h"
#include "motion/physics/System.h"

#include "motion/vehicle/wheeled_vehicle/WheeledVehicle.h"

#include "motion/models/ApiModels.h"
#include "motion/models/vehicle/VehicleModelDefs.h"

#include "motion/models/vehicle/rccar/RCCar_BrakeSimple.h"
#include "motion/models/vehicle/rccar/RCCar_Chassis.h"
#include "motion/models/vehicle/rccar/RCCar_DoubleWishbone.h"
#include "motion/models/vehicle/rccar/RCCar_Driveline4WD.h"
#include "motion/models/vehicle/rccar/RCCar_PitmanArm.h"
#include "motion/models/vehicle/rccar/RCCar_Wheel.h"

using namespace motion;
using namespace motion::vehicle;

namespace motion {
namespace vehicle {
namespace rccar {

/// @addtogroup vehicle_模型s_rccar
/// @{

/// RCCar vehicle system.
class MOTION_MODELS_API RCCar_Vehicle : public MotionWheeledVehicle {
  public:
    RCCar_Vehicle(const bool fixed, MotionContactMethod contact_method, CollisionType chassis_collision_type);

    RCCar_Vehicle(MotionSystem* system, const bool fixed, CollisionType chassis_collision_type);

    ~RCCar_Vehicle();

    virtual int GetNumberAxles() const override { return 2; }

    virtual double GetWheelbase() const override { return 2.776; }
    virtual double GetMinTurningRadius() const override { return 7.6; }
    virtual double GetMaxSteeringAngle() const override { return 25.0 * MOTION_DEG_TO_RAD; }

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
    void Create(bool fixed, CollisionType chassis_collision_type);

    std::vector<double> m_omega;
};

/// @} vehicle_模型s_rccar

}  // namespace rccar
}  // namespace vehicle
}  // namespace motion

#endif
