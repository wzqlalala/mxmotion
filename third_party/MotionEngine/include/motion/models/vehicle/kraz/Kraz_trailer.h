#ifndef KRAZ_TRAILER_H
#define KRAZ_TRAILER_H

#include "motion/vehicle/wheeled_vehicle/WheeledTrailer.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace kraz {

/// @addtogroup vehicle_模型s_kraz
/// @{

/// Kraz trailer system.
class MOTION_MODELS_API Kraz_trailer : public MotionWheeledTrailer {
  public:
    Kraz_trailer(MotionSystem* system);

    ~Kraz_trailer() {}

    virtual int GetNumberAxles() const override { return 3; }

    double GetSpringForce(int axle, VehicleSide side) const;
    double GetSpringLength(int axle, VehicleSide side) const;
    double GetSpringDeformation(int axle, VehicleSide side) const;

    double GetShockForce(int axle, VehicleSide side) const;
    double GetShockLength(int axle, VehicleSide side) const;
    double GetShockVelocity(int axle, VehicleSide side) const;

    virtual void Initialize(std::shared_ptr<MotionChassis> frontChassis) override;
};

/// @} vehicle_模型s_kraz

}  // end namespace kraz
}  // end namespace vehicle
}  // end namespace motion

#endif
