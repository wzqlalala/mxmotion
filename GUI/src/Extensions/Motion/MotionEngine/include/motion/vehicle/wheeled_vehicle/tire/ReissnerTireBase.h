#ifndef MOTION_REISSNERTIRE_H
#define MOTION_REISSNERTIRE_H

#include "motion/vehicle/wheeled_vehicle/tire/DeformableTire.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_tire
/// @{

/// Tire template for tires based on Reissner shells.
/// This tire is modeled as a mesh composed of Reissner-Mindlin 4 nodes shell elements. 
class MOTION_VEHICLE_API MotionReissnerTire : public MotionDeformableTire {
  public:
    MotionReissnerTire(const std::string& name);

    virtual ~MotionReissnerTire() {}

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "ReissnerTire"; }

  protected:
    /// Create the MotionLoad for applying pressure to the tire.
    virtual void CreatePressureLoad() override final;

    /// Create the contact surface for the tire mesh.
    virtual void CreateContactSurface() override final;

    /// Create the tire-rim connections.
    virtual void CreateRimConnections(std::shared_ptr<MotionBody> wheel) override final;
};

/// @} vehicle_wheeled_tire

}  // end namespace vehicle
}  // end namespace motion

#endif
