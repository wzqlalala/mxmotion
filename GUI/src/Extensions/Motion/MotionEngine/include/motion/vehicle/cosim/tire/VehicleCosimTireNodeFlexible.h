#ifndef MOTION_VEHCOSIM_TIRE_NODE_FLEXIBLE_H
#define MOTION_VEHCOSIM_TIRE_NODE_FLEXIBLE_H

#include "motion/fea/LoadContactSurfaceMesh.h"
#include "motion/utils/UtilsInputOutput.h"

#include "motion/vehicle/wheeled_vehicle/tire/ANCFTire.h"

#include "motion/vehicle/cosim/VehicleCosimTireNode.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_cosim_tire
/// @{

/// Definition of the flexible tire node.
class MOTION_VEHICLE_API MotionVehicleCosimTireNodeFlexible : public MotionVehicleCosimTireNode {
  public:
    MotionVehicleCosimTireNodeFlexible(int index);
    ~MotionVehicleCosimTireNodeFlexible() {}

    /// 返回 tire type.
    virtual TireType GetTireType() const override { return TireType::FLEXIBLE; }

    /// Advance simulation.
    /// This function is called after a synchronization to allow the node to advance
    /// its state by the specified time step.  A node is allowed to take as many internal
    /// integration steps as required, but no inter-node communication should occur.
    virtual void Advance(double step_size) override final;

  private:
    /// A flexible tire implements the MESH communication interface.
    virtual InterfaceType GetInterfaceType() const override { return InterfaceType::MESH; }

    /// Construct the tire.
    /// The tire radius and mass must be available after this function is called.
    virtual void ConstructTire() override;

    /// 返回 tire mass.
    virtual double GetTireMass() const override { return m_tire->GetMass(); }

    /// 返回 tire radius.
    virtual double GetTireRadius() const override { return m_tire->GetRadius(); }

    /// 返回 tire width.
    virtual double GetTireWidth() const override { return m_tire->GetWidth(); }

    /// Initialize the tire by attaching it to the provided MotionWheel.
    virtual void InitializeTire(std::shared_ptr<MotionWheel> wheel) override;

    /// Load current tire mesh state.
    virtual void LoadMeshState(MeshState& mesh_state) override;

    /// 返回 tire force at the spindle.
    virtual void LoadSpindleForce(TerrainForce& spindle_force) override;

    /// Apply the spindle state (received from MBS node).
    virtual void ApplySpindleState(const BodyState& spindle_state) override;

    /// Apply the mesh contact forces (received from Terrain node).
    virtual void ApplyMeshForces(const MeshContact& mesh_contact) override;

    /// Perform additional output at the specified frame (called once per integration step).
    virtual void OnOutputData(int frame) override;

    /// Output post-processing visualization data.
    virtual void OutputVisualizationData(int frame) override;

  private:
    /// Write mesh vertex positions and velocities.
    void WriteTireStateInformation(utils::CSV_writer& csv);
    /// Write mesh connectivity and strain information.
    void WriteTireMeshInformation(utils::CSV_writer& csv);
    /// Print the current lowest mesh node.
    void PrintLowestNode();
    /// Print current contact forces.
    void PrintContactData(const std::vector<MotionVector<>>& forces, const std::vector<int>& indices);

    std::shared_ptr<MotionDeformableTire> m_tire;                       ///< deformable tire
    std::shared_ptr<fea::MotionLoadContactSurfaceMesh> m_contact_load;  ///< tire contact surface
    std::vector<std::vector<unsigned int>> m_adjElements;  ///< list of neighboring elements for each mesh vertex
    std::vector<std::vector<unsigned int>> m_adjVertices;  ///< list of vertex indices for each mesh element
};

/// @} vehicle_cosim_tire

}  // end namespace vehicle
}  // end namespace motion

#endif
