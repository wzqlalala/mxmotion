#ifndef MOTION_VEHCOSIM_TIRE_NODE_RIGID_H
#define MOTION_VEHCOSIM_TIRE_NODE_RIGID_H

#include "motion/utils/UtilsInputOutput.h"

#include "motion/vehicle/wheeled_vehicle/tire/RigidTire.h"

#include "motion/vehicle/cosim/VehicleCosimTireNode.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_cosim_tire
/// @{

/// Definition of the rigid tire node.
class MOTION_VEHICLE_API MotionVehicleCosimTireNodeRigid : public MotionVehicleCosimTireNode {
  public:
    MotionVehicleCosimTireNodeRigid(int index);
    ~MotionVehicleCosimTireNodeRigid() {}

    /// 返回 tire type.
    virtual TireType GetTireType() const override { return TireType::RIGID; }

    /// Advance simulation.
    /// A rigid tire node need not advance dynamics.
    virtual void Advance(double step_size) override final {}

  private:
    /// A rigid tire implements the BODY communication interface.
    virtual InterfaceType GetInterfaceType() const override { return InterfaceType::BODY; }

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

    /// Apply the spindle state (received from MBS node).
    virtual void ApplySpindleState(const BodyState& spindle_state) override;

    /// Apply the spindle force (received from TERRAIN node).
    virtual void ApplySpindleForce(const TerrainForce& spindle_force) override;

    /// Perform additional output at the specified frame (called once per integration step).
    virtual void OnOutputData(int frame) override;

    /// Output post-processing visualization data.
    virtual void OutputVisualizationData(int frame) override;

  private:
    /// Write mesh vertex positions and velocities.
    void WriteTireStateInformation(utils::CSV_writer& csv);
    /// Write mesh connectivity and strain information.
    void WriteTireMeshInformation(utils::CSV_writer& csv);

    std::shared_ptr<MotionRigidTire> m_tire;                   ///< rigid tire
    std::vector<std::vector<unsigned int>> m_adjElements;  ///< list of neighboring elements for each mesh vertex
    std::vector<double> m_vertexArea;                      ///< representative areas for each mesh vertex
    TerrainForce m_force;                                  ///< cached force received from Terran node
};

/// @} vehicle_cosim_tire

}  // end namespace vehicle
}  // end namespace motion

#endif
