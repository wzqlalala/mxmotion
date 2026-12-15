#ifndef MOTION_VEHCOSIM_OTHER_NODE_H
#define MOTION_VEHCOSIM_OTHER_NODE_H

#include "motion/vehicle/cosim/VehicleCosimBaseNode.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_cosim
/// @{

/// Definition of an additional MPI node not directly involved in co-simulation.
/// Such nodes can be used for distributed terrain simulation.
class MotionVehicleCosimOtherNode : public MotionVehicleCosimBaseNode {
  public:
    MotionVehicleCosimOtherNode() : MotionVehicleCosimBaseNode("other") {}
    ~MotionVehicleCosimOtherNode() {}

    /// 返回 node type as NodeType::TIRE.
    virtual NodeType GetNodeType() const override final { return NodeType::TERRAIN; }

    /// Synchronize this node.
    virtual void Synchronize(int step_number, double time) override final {}

    /// Advance simulation.
    virtual void Advance(double step_size) override final {}

    /// Output logging and debugging data.
    virtual void OutputData(int frame) override final {}

    /// Output post-processing visualization data.
    virtual void OutputVisualizationData(int frame) override final {}
};

/// @} vehicle_cosim

}  // end namespace vehicle
}  // end namespace motion

#endif
