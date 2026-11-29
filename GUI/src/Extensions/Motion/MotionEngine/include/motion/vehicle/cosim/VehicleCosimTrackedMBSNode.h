#ifndef MOTION_VEHCOSIM_TRACKED_MBS_NODE_H
#define MOTION_VEHCOSIM_TRACKED_MBS_NODE_H

#include "motion/physics/SystemSMC.h"
#include "motion/utils/UtilsInputOutput.h"

#include "motion/vehicle/SubsysDefs.h"
#include "motion/vehicle/VehicleGeometry.h"

#include "motion/vehicle/cosim/VehicleCosimBaseNode.h"
#include "motion/vehicle/cosim/VehicleCosimDBPRig.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_cosim
/// @{

/// 基类 for all MBS nodes with tracks.
class MOTION_VEHICLE_API MotionVehicleCosimTrackedMBSNode : public MotionVehicleCosimBaseNode {
  public:
    virtual ~MotionVehicleCosimTrackedMBSNode();

    /// 返回 node type as NodeType::MBS_TRACKED.
    virtual NodeType GetNodeType() const override { return NodeType::MBS_TRACKED; }

    /// 设置 number of OpenMP threads used in Motion simulation (default: 1).
    void SetNumThreads(int num_threads);

    /// Set integrator and solver types.
    /// For the MKL solver, use slv_type = MotionSolver::Type::CUSTOM.
    void SetIntegratorType(MotionTimestepper::Type int_type,  ///< integrator type (default: HHT)
                           MotionSolver::Type slv_type        ///< solver type (default:: MKL)
    );

    /// Fix the 底盘 to ground (default: false).
    void SetChassisFixed(bool val) { m_fix_chassis = val; }

    /// Attach a drawbar pull rig to the MBS system.
    void AttachDrawbarPullRig(std::shared_ptr<MotionVehicleCosimDBPRig> rig);

    /// 返回 drawbar-pull rig, if one is attached.
    std::shared_ptr<MotionVehicleCosimDBPRig> GetDrawbarPullRig() const;

    /// Initialize this node.
    /// This function allows the node to initialize itself and, optionally, perform an initial data exchange with any
    /// other node.
    virtual void Initialize() override final;

    /// Synchronize this node.
    /// This function is called at every co-simulation synchronization time to
    /// allow the node to exchange information with any other node.
    virtual void Synchronize(int step_number, double time) override final;

    /// Advance simulation.
    /// This function is called after a synchronization to allow the node to advance
    /// its state by the specified time step.  A node is allowed to take as many internal
    /// integration steps as required, but no inter-node communication should occur.
    virtual void Advance(double step_size) override final;

    /// Output logging and debugging data.
    virtual void OutputData(int frame) override final;

    /// Output post-processing visualization data.
    virtual void OutputVisualizationData(int frame) override final;

  protected:
    /// Construct a base class tracked MBS node.
    MotionVehicleCosimTrackedMBSNode();

    /// Initialize the underlying MBS
    virtual void InitializeMBS(const MotionVector2<>& terrain_size,  ///< terrain length x width
                               double terrain_height             ///< initial terrain height
                               ) = 0;

    /// Return terrain contact geometry and material information for one track shoe.
    virtual MotionVehicleGeometry GetTrackShoeContactGeometry() const = 0;

    /// Return mass of one track shoe.
    virtual double GetTrackShoeMass() const = 0;

    /// Perform any required operations before advancing the state of the MBS.
    /// This function is called before every integration step.
    virtual void PreAdvance() {}

    /// Perform any required operations after advancing the state of the MBS.
    /// This function is called after every integration step.
    virtual void PostAdvance() {}

    /// Perform additional output at the specified frame (called from within OutputData).
    /// For example, output mechanism-specific data for post-procesing.
    virtual void OnOutputData(int frame) {}

    /// Apply the provided force to the specified track shoe body
    /// This function is called during synchronization when the force is received from the corresponding track node.
    virtual void ApplyTrackShoeForce(int track_id, int shoe_id, const TerrainForce& force) = 0;

    /// 获取 number of track subsystems defined by the underlying MBS.
    virtual int GetNumTracks() const = 0;

    /// 返回 number of track shoes in the specified track subsystem.
    virtual size_t GetNumTrackShoes(int track_id) const = 0;

    /// 返回 total number of track shoes (in all track subsystems).
    virtual size_t GetNumTrackShoes() const = 0;

    /// 返回 specified track shoe.
    virtual std::shared_ptr<MotionBody> GetTrackShoeBody(int track_id, int shoe_id) const = 0;

    /// 获取 body state of the specified track shoe body.
    virtual BodyState GetTrackShoeState(int track_id, int shoe_id) const = 0;

    /// Get the "底盘" body.
    /// Only used is a drawbar-pull rig is attached.
    virtual std::shared_ptr<MotionBody> GetChassisBody() const = 0;

    /// 获取 sprocket addendum radius (for slip calculation).
    virtual double GetSprocketAddendumRadius() const = 0;

    /// Impose sprocket angular speed function.
    /// This function is called (during initialization, after the call to InitializeMBS) only if a drawbar-pull rig is
    /// attached. A derived class must enforce the specified angular speed on all sprockets and, if appropriate,
    /// disconnect any other power transmission mechanism (such as a 动力总成/driveline).
    virtual void OnInitializeDBPRig(std::shared_ptr<MotionFunction> func) = 0;

  protected:
    MotionSystemSMC* m_system;                            ///< containing system
    MotionTimestepper::Type m_int_type;                   ///< integrator type
    MotionSolver::Type m_slv_type;                        ///< solver type
    std::shared_ptr<MotionTimestepperHHT> m_integrator;   ///< HHT integrator object
    std::shared_ptr<MotionVehicleCosimDBPRig> m_DBP_rig;  ///< DBP rig
    std::ofstream m_DBP_outf;                         ///< DBP output file stream

  private:
    void InitializeSystem();

    bool m_fix_chassis;
};

/// @} vehicle_cosim

}  // end namespace vehicle
}  // end namespace motion

#endif
