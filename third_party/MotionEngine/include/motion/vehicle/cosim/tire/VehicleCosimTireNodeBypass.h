#ifndef MOTION_VEHCOSIM_TIRE_NODE_BYPASS_H
#define MOTION_VEHCOSIM_TIRE_NODE_BYPASS_H

#include "motion/vehicle/cosim/VehicleCosimTireNode.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_cosim_tire
/// @{

/// Definition of the bypass tire node.
/// A tire node of this type does not provide mesh information nor contact material information.
class MOTION_VEHICLE_API MotionVehicleCosimTireNodeBypass : public MotionVehicleCosimTireNode {
  public:
    MotionVehicleCosimTireNodeBypass(int index, double mass, double radius, double width);
    ~MotionVehicleCosimTireNodeBypass() {}

    /// 返回 tire type.
    virtual TireType GetTireType() const override { return TireType::BYPASS; }

    /// Advance simulation.
    /// A bypass tire node has no dynamics.
    virtual void Advance(double step_size) override {}

  private:
    /// A bypass tire implements the BODY communication interface.
    virtual InterfaceType GetInterfaceType() const override { return InterfaceType::BODY; }

    /// Construct the tire.
    /// A bypass tire requires no construction.
    virtual void ConstructTire() override {}

    /// 返回 tire mass.
    virtual double GetTireMass() const override { return m_mass; }

    /// 返回 tire radius.
    virtual double GetTireRadius() const override { return m_radius; }

    /// 返回 tire width.
    virtual double GetTireWidth() const override { return m_width; }

    /// Initialize the tire by attaching it to the provided MotionWheel.
    /// A bypass tire requires no construction.
    virtual void InitializeTire(std::shared_ptr<MotionWheel> wheel) override {}

    /// Output post-processing visualization data.
    virtual void OutputVisualizationData(int frame) override {}

  private:
    double m_mass;
    double m_radius;
    double m_width;
};

/// @} vehicle_cosim_tire

}  // end namespace vehicle
}  // end namespace motion

#endif
