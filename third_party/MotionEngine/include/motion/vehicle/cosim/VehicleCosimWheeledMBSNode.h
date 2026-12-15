#ifndef MOTION_VEHCOSIM_WHEELED_MBS_NODE_H
#define MOTION_VEHCOSIM_WHEELED_MBS_NODE_H

#include "motion/physics/SystemSMC.h"
#include "motion/utils/UtilsInputOutput.h"

#include "motion/vehicle/SubsysDefs.h"

#include "motion/vehicle/cosim/VehicleCosimBaseNode.h"
#include "motion/vehicle/cosim/VehicleCosimDBPRig.h"

namespace motion {
namespace vehicle {

/** @addtogroup vehicle_cosim_mbs
 *
 * This module defines concrete multibody system nodes:
 * - MotionVehicleCosimRigNode wraps a single-wheel test rig.
 * - MotionVehicleCosimWheeledVehicleNode wraps a Motion::Vehicle wheeled vehicle defined through JSON specification files.
 * - MotionVehicleCosimCuriosityNode wraps the Curiosity Mars rover model.
 * - MotionVehicleCosimViperNode wraps the Viper lunar rover model.
 *
 * Additionally, this module provides various drawbar pull rigs which can be attached to any of the MBS nodes:
 * - MotionVehicleCosimDBPRigImposedSlip allows imposing known (fixed) vehicle forward linear velocity and wheel angular velocity to maintain
 * a prescribed value of the longitudinal slip. The actuation specifies if the linear velocity or angular velocity is
 * considered as "base velocity", with the other one derived from the slip value. The DBP force is extracted as the
 * reaction force required to enforce the vehicle forward linear velocity (at steady state).  Each run of this
 * experiment produces one point on the slip-DBP curve.
 * - MotionVehicleCosimDBPRigImposedAngVel enforces a prescribed wheel angular velocity. A linearly increasing resistive force is applied
 * against the forward motion of the vehicle and the experiment is ended when the vehicle stops. At each time, the
 * vehicle forward speed and resulting slip are calculated and stored together with the current resistive force (DBP).
 * This experiment produces the entire slip-DBP curve at once.
 */

/// @addtogroup vehicle_cosim
/// @{

/// 基类 for all MBS nodes with wheels.
class MOTION_VEHICLE_API MotionVehicleCosimWheeledMBSNode : public MotionVehicleCosimBaseNode {
  public:
    virtual ~MotionVehicleCosimWheeledMBSNode();

    /// 返回 node type as NodeType::MBS_WHEELED.
    virtual NodeType GetNodeType() const override { return NodeType::MBS_WHEELED; }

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
    /// Construct a base class wheeled MBS node.
    MotionVehicleCosimWheeledMBSNode();

    /// Initialize the underlying MBS
    virtual void InitializeMBS(const std::vector<MotionVector<>>& tire_info,  ///< mass, radius, width for each tire
                               const MotionVector2<>& terrain_size,           ///< terrain length x width
                               double terrain_height                      ///< initial terrain height
                               ) = 0;

    /// Perform any required operations before advancing the state of the MBS.
    /// This function is called before every integration step.
    virtual void PreAdvance() {}

    /// Perform any required operations after advancing the state of the MBS.
    /// This function is called after every integration step.
    virtual void PostAdvance() {}

    /// Perform additional output at the specified frame (called from within OutputData).
    /// For example, output mechanism-specific data for post-procesing.
    virtual void OnOutputData(int frame) {}

    /// Apply the provided force to the i-th spindle body.
    /// This function is called during synchronization when the force is received from the corresponding tire node.
    virtual void ApplySpindleForce(unsigned int i, const TerrainForce& spindle_force) = 0;

    /// 获取 number of spindles/wheels defined by the underlying MBS.
    /// A co-simulation must have a matching number of TIRE nodes.
    virtual int GetNumSpindles() const = 0;

    /// 获取 spindle body to which the i-th wheel/tire is attached.
    virtual std::shared_ptr<MotionBody> GetSpindleBody(unsigned int i) const = 0;

    /// 获取 load weight on the i-th wheel/tire.
    /// Note: this must also include the mass of the tire itself.
    virtual double GetSpindleLoad(unsigned int i) const = 0;

    /// 获取 body state of the spindle body to which the i-th wheel/tire is attached.
    virtual BodyState GetSpindleState(unsigned int i) const = 0;

    /// Get the "底盘" body.
    /// Only used is a drawbar-pull rig is attached.
    virtual std::shared_ptr<MotionBody> GetChassisBody() const = 0;

    /// Impose spindle angular speed function.
    /// This function is called (during initialization, after the call to InitializeMBS) only if a drawbar-pull rig is
    /// attached. A derived class must enforce the specified angular speed on all spindles and, if appropriate,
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
