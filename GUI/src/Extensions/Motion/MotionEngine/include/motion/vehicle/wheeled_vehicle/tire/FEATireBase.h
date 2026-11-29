#ifndef MOTION_FEATIRE_H
#define MOTION_FEATIRE_H

#include "motion/vehicle/wheeled_vehicle/tire/DeformableTire.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_tire
/// @{

/// Co-rotational FEA tire template.
/// This tire is modeled as a mesh composed of co-rotational elements.
class MOTION_VEHICLE_API MotionFEATire : public MotionDeformableTire {
  public:
    MotionFEATire(const std::string& name);

    virtual ~MotionFEATire() {}

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "FEATire"; }

  protected:
    /// Return list of internal nodes.
    /// These nodes define the mesh surface over which pressure loads are applied.
    virtual std::vector<std::shared_ptr<fea::MotionNodeFEAbase>> GetInternalNodes() const = 0;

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
