#ifndef MOTION_VEHCOSIM_TIRE_NODE_H
#define MOTION_VEHCOSIM_TIRE_NODE_H

#include "motion/physics/SystemSMC.h"

#include "motion/vehicle/wheeled_vehicle/Wheel.h"

#include "motion/vehicle/cosim/VehicleCosimBaseNode.h"

namespace motion {
namespace vehicle {

/** @addtogroup vehicle_cosim_tire
 *
 * This module defines concrete tire nodes using Motion physics:
 * - MotionVehicleCosimTireNodeRigid wraps a rigid tire model and implements the MotionVehicleCosimBaseNode::InterfaceType::BODY
 * communication interface.
 * - MotionVehicleCosimTireNodeFlexible wraps a flexible FEA-based tire model and implements the
 * MotionVehicleCosimBaseNode::InterfaceType::MESH communication interface.
 * - MotionVehicleCosimTireNodeBypass is a simple counduit between the MBS and Terrain node and implements the
 * MotionVehicleCosimBaseNode::InterfaceType::BODY communication interface.
 */

/// @addtogroup vehicle_cosim
/// @{

/// 基类 for all tire nodes.
class MOTION_VEHICLE_API MotionVehicleCosimTireNode : public MotionVehicleCosimBaseNode {
  public:
    /// Tire type.
    enum class TireType {
        RIGID,     ///< rigid tire
        FLEXIBLE,  ///< flexible tire
        BYPASS,    ///< bypass (dummy) tire
        UNKNOWN    ///< unknown tire type
    };

    virtual ~MotionVehicleCosimTireNode() {}

    /// 返回 node type as NodeType::TIRE.
    virtual NodeType GetNodeType() const override final { return NodeType::TIRE; }

    /// 返回 tire type.
    virtual TireType GetTireType() const = 0;

    /// 返回一个 string describing the tire type.
    static std::string GetTireTypeAsString(TireType type);

    /// Infer the tire type from the given string.
    static TireType GetTireTypeFromString(const std::string& type);

    /// Read a JSON specification file for a tire.
    static bool ReadSpecfile(const std::string& specfile, rapidjson::Document& d);

    /// 获取 tire type from the given JSON specification file.
    static TireType GetTireTypeFromSpecfile(const std::string& specfile);

    /// Specify the tire JSON specification file name.
    void SetTireFromSpecfile(const std::string& filename);

    /// Enable/disable tire pressure (default: true).
    void EnableTirePressure(bool val);

    /// 设置 number of OpenMP threads used in Motion simulation (default: 1).
    void SetNumThreads(int num_threads);

    /// Set integrator and solver types.
    /// For the MKL solver, use slv_type = MotionSolver::Type::CUSTOM.
    void SetIntegratorType(MotionTimestepper::Type int_type,  ///< integrator type (default: HHT)
                           MotionSolver::Type slv_type        ///< solver type (default:: MKL)
    );

    /// Initialize this node.
    /// This function allows the node to initialize itself and, optionally, perform an
    /// initial data exchange with any other node.
    virtual void Initialize() override final;

    /// Synchronize this node.
    /// This function is called at every co-simulation synchronization time to
    /// allow the node to exchange information with any other node.
    virtual void Synchronize(int step_number, double time) override final;

    /// Output logging and debugging data.
    virtual void OutputData(int frame) override final;

  protected:
    MotionVehicleCosimTireNode(int index);

    /// Specify the type of communication interface (BODY or MESH) required by this the tire node.
    /// See MotionVehicleCosimBaseNode::InterfaceType.
    virtual InterfaceType GetInterfaceType() const = 0;

    /// Construct the tire.
    /// The tire radius and mass must be available after this function is called.
    virtual void ConstructTire() = 0;

    /// 返回 tire mass.
    virtual double GetTireMass() const = 0;

    /// 返回 tire radius.
    virtual double GetTireRadius() const = 0;

    /// 返回 tire width.
    virtual double GetTireWidth() const = 0;

    /// Initialize the tire by attaching it to the provided MotionWheel.
    /// A derived class must load m_geometry (collision shape and contact material).
    virtual void InitializeTire(std::shared_ptr<MotionWheel>) = 0;

    /// Apply the spindle state.
    /// The BodyState struct contains the spindle body state as received from the MBS node.
    virtual void ApplySpindleState(const BodyState& spindle_state) {}

    /// Load current spindle force.
    /// A derived class which implements the MESH communication interface must override this function and must load the
    /// provided TerrainForce struct to be sent to the MBS node.
    virtual void LoadSpindleForce(TerrainForce& spindle_force) {
        if (GetInterfaceType() == InterfaceType::MESH) {
            throw MotionException("Current tire does not properly implement the MESH communication interface!");
        }
    }
 
    /// Apply the spindle force (BODY communication interface).
    /// The TerrainForce struct contains the terrain forces applied to the spindle as received from the TERRAIN node.
    virtual void ApplySpindleForce(const TerrainForce& spindle_force) {}

    /// Load current tire mesh state.
    /// A derived class which implements the MESH communication interface must override this function and must load the
    /// provided MeshState struct to be sent to the TERRAIN node.
    virtual void LoadMeshState(MeshState& mesh_state) {
        if (GetInterfaceType() == InterfaceType::MESH) {
            throw MotionException("Current tire does not properly implement the MESH communication interface!");
        }
    }

    /// Apply the mesh contact forces.
    /// A derived class which implements the MESH communication interface must override this function and must use the
    /// MeshContact struct received from the TERRAIN node.
    virtual void ApplyMeshForces(const MeshContact& mesh_contact) {
        if (GetInterfaceType() == InterfaceType::MESH) {
            throw MotionException("Current tire does not properly implement the MESH communication interface!");
        }
    }

    /// Perform additional output at the specified frame (called once per integration step).
    virtual void OnOutputData(int frame) {}

  protected:
    MotionSystemSMC* m_system;                           ///< containing system
    MotionTimestepper::Type m_int_type;                  ///< integrator type
    MotionSolver::Type m_slv_type;                       ///< solver type
    std::shared_ptr<MotionTimestepperHHT> m_integrator;  ///< HHT integrator object

    std::string m_tire_json;  ///< name of tire JSON specification file
    bool m_tire_pressure;     ///< tire pressure enabled?
    int m_index;              ///< index of the tire

    std::shared_ptr<MotionBody> m_spindle;  ///< spindle body
    std::shared_ptr<MotionWheel> m_wheel;   ///< wheel subsystem (to which a tire is attached)

    // Communication data (loaded by derived classes)
    MotionVehicleGeometry m_geometry; ///< tire geometry and contact material

  private:
    void InitializeSystem();
    void SynchronizeBody(int step_number, double time);
    void SynchronizeMesh(int step_number, double time);
};

/// @} vehicle_cosim

}  // end namespace vehicle
}  // end namespace motion

#endif
