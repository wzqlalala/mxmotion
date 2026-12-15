#ifndef MOTION_HYDRAULIC_CIRCUIT_H
#define MOTION_HYDRAULIC_CIRCUIT_H

#include "motion/physics/PhysicsItem.h"
#include "motion/physics/HydraulicCylinder.h"
#include "motion/physics/HydraulicMotor.h"
#include "motion/functions/Function.h"
#include "motion/solver/VariablesGenericDiagonalMass.h"
#include "motion/solver/KblockGeneric.h"

#include <map>
#include <memory>
#include <vector>

namespace motion {

/// Lumped-parameter multi-component hydraulic circuit network integrated monolithically
/// inside MotionSystem alongside rigid/flexible multibody dynamics and hydraulic actuators.
///
/// Engineering unit convention:
/// - Pressure, cracking pressure, bulk modulus: [MPa]
/// - Control volume: [mm^3] (1 mL = 1 cm^3 = 1000 mm^3; 1 L = 1e6 mm^3)
/// - Volumetric flow rate: [L/min] externally, [mm^3/s] internally
/// - Power: [W] (1 MPa * 1 mm^3/s = 1e-3 W)
class MotionApi MotionHydraulicCircuit : public MotionPhysicsItem {
  public:
    enum class CenterMode {
        ClosedCenter = 0,       ///< O-type: all 4 ports blocked at neutral
        TandemUnloadPToT = 1,   ///< M/H-type: P unloads to T at neutral while A/B blocked
        FloatABToT = 2          ///< Y-type: P blocked, A and B vented to T at neutral
    };

    MotionHydraulicCircuit();
    MotionHydraulicCircuit(const MotionHydraulicCircuit& other);
    ~MotionHydraulicCircuit() override;

    MotionHydraulicCircuit* Clone() const override;

    void SetFluidProperties(double bulk_modulus_mpa,
                            double density_kg_m3 = 860.0,
                            double kinematic_viscosity_cst = 46.0);
    double GetBulkModulusMPa() const { return m_bulk_modulus_mpa; }
    double GetFluidDensityKgM3() const { return m_density_kg_m3; }
    double GetKinematicViscosityCst() const { return m_kinematic_viscosity_cst; }

    // -------------------------------------------------------------------------
    // Nodes: Boundary (Tank / PressureSource), Control Volume, Actuator Ports
    // -------------------------------------------------------------------------

    /// Add a prescribed-pressure boundary node (Tank or PressureSource) [MPa].
    void AddBoundaryNode(int node_id,
                         double constant_pressure_mpa,
                         std::shared_ptr<MotionFunction> pressure_func = nullptr);

    /// Add a compressible hydraulic chamber / manifold node with volume [mm^3] and initial pressure [MPa].
    void AddVolumeNode(int node_id, double volume_mm3, double initial_pressure_mpa);

    /// Bind a circuit node ID directly to Port A (port_b=false) or Port B (port_b=true) of a hydraulic cylinder.
    /// Automatically switches the cylinder into SupplyMode::ExternalCircuit.
    void BindCylinderPortNode(int node_id,
                              const std::shared_ptr<MotionHydraulicCylinder>& cylinder,
                              bool port_b);

    /// Bind a circuit node ID directly to Port A (port_b=false) or Port B (port_b=true) of a hydraulic motor.
    /// Automatically switches the motor into SupplyMode::ExternalCircuit.
    void BindMotorPortNode(int node_id,
                           const std::shared_ptr<MotionHydraulicMotor>& motor,
                           bool port_b);

    bool HasNode(int node_id) const { return m_node_index.count(node_id) != 0; }

    // -------------------------------------------------------------------------
    // Storage & Auxiliary Attachments
    // -------------------------------------------------------------------------

    /// Attach a gas-charged bladder/piston accumulator to a VolumeNode (or ActuatorPort node).
    /// gas_volume_l: total gas volume [L] at precharge_pressure_mpa [MPa]; polytropic_gamma in [1.0, 2.0].
    void AddAccumulator(int acc_id,
                        int node_id,
                        double precharge_pressure_mpa,
                        double gas_volume_l,
                        double polytropic_gamma = 1.3);

    // -------------------------------------------------------------------------
    // Two-Port & Four-Port Hydraulic Branches / Valves / Pumps / Pipes
    // -------------------------------------------------------------------------

    /// Positive-displacement pump from suction_node to delivery_node.
    void AddPump(int comp_id,
                 int suction_node,
                 int delivery_node,
                 double displacement_cc_rev,
                 double constant_speed_rpm,
                 std::shared_ptr<MotionFunction> speed_rpm_func = nullptr,
                 double volumetric_efficiency = 0.95,
                 double mechanical_efficiency = 0.90,
                 double rated_pressure_mpa = 21.0);

    /// Ideal volumetric flow source [L/min] from inlet_node to outlet_node.
    void AddFlowSource(int comp_id,
                       int inlet_node,
                       int outlet_node,
                       double constant_flow_lpm,
                       std::shared_ptr<MotionFunction> flow_lpm_func = nullptr);

    /// Normally-closed pressure-limiting relief valve from inlet_node to outlet_node.
    void AddReliefValve(int comp_id,
                        int inlet_node,
                        int outlet_node,
                        double cracking_pressure_mpa,
                        double pressure_override_mpa = 1.0,
                        double rated_flow_lpm = 60.0);

    /// Directional check valve allowing forward flow when P_in - P_out > cracking_pressure_mpa.
    void AddCheckValve(int comp_id,
                       int inlet_node,
                       int outlet_node,
                       double cracking_pressure_mpa = 0.05,
                       double rated_flow_lpm = 60.0,
                       double rated_pressure_drop_mpa = 0.5);

    /// Adjustable throttle / orifice valve with opening command u(t) in [0, 1].
    void AddThrottleValve(int comp_id,
                          int inlet_node,
                          int outlet_node,
                          double rated_flow_lpm,
                          double rated_pressure_drop_mpa = 1.0,
                          double constant_opening = 1.0,
                          std::shared_ptr<MotionFunction> opening_func = nullptr);

    /// Downstream-pressure-regulating reducing valve (normally open, closes as P_out -> regulated_pressure_mpa).
    void AddPressureReducingValve(int comp_id,
                                  int inlet_node,
                                  int outlet_node,
                                  double regulated_pressure_mpa,
                                  double pressure_band_mpa = 0.5,
                                  double rated_flow_lpm = 50.0,
                                  double rated_pressure_drop_mpa = 1.0);

    /// Upstream-pressure-triggered sequence valve (opens when P_in > sequence_pressure_mpa).
    void AddSequenceValve(int comp_id,
                          int inlet_node,
                          int outlet_node,
                          double sequence_pressure_mpa,
                          double pressure_band_mpa = 0.5,
                          double rated_flow_lpm = 50.0,
                          double rated_pressure_drop_mpa = 1.0);

    /// Laminar-turbulent resistive-capacitive hydraulic pipe between node_a and node_b.
    void AddPipe(int comp_id,
                 int node_a,
                 int node_b,
                 double length_mm,
                 double diameter_mm,
                 double local_loss_coeff = 0.5);

    /// Hydraulic line filter with clean pressure drop at rated flow and fouling factor >= 1.
    void AddFilter(int comp_id,
                   int inlet_node,
                   int outlet_node,
                   double rated_flow_lpm,
                   double clean_pressure_drop_mpa = 0.15,
                   double fouling_factor = 1.0);

    /// 4-way proportional directional valve or dynamic electro-hydraulic servo valve (P, T, A, B).
    /// When response_time_s > 0, integrates a 1st-order spool state tau_v * x_v' = clamp(u(t),-1,1) - x_v.
    void AddFourWayValve(int comp_id,
                         int node_p,
                         int node_t,
                         int node_a,
                         int node_b,
                         double rated_flow_lpm,
                         double rated_pressure_drop_mpa = 3.5,
                         CenterMode center_mode = CenterMode::ClosedCenter,
                         double response_time_s = 0.0,
                         double underlap = 0.0,
                         double constant_command = 0.0,
                         std::shared_ptr<MotionFunction> command_func = nullptr);

    /// Finalize internal ODE state layout and KRM Jacobian variable bindings before solver initialization.
    void Finalize();

    // -------------------------------------------------------------------------
    // Runtime Telemetry Queries
    // -------------------------------------------------------------------------
    double GetNodePressureMPa(int node_id) const;
    double GetNodeNetFlowLpm(int node_id) const;

    double GetAccumulatorPressureMPa(int acc_id) const;
    double GetAccumulatorGasVolumeL(int acc_id) const;
    double GetAccumulatorOilVolumeL(int acc_id) const;
    double GetAccumulatorFlowLpm(int acc_id) const;

    double GetComponentFlowLpm(int comp_id) const;         ///< 2-port flow in->out, or 4-way supply P port flow
    double GetComponentFlowALpm(int comp_id) const;        ///< 4-way port A flow (into A)
    double GetComponentFlowBLpm(int comp_id) const;        ///< 4-way port B flow (into B)
    double GetComponentDeltaPressureMPa(int comp_id) const;
    double GetComponentSpoolPosition(int comp_id) const;
    double GetComponentCommand(int comp_id) const;
    double GetComponentPowerW(int comp_id) const;

    // -------------------------------------------------------------------------
    // MotionPhysicsItem Solver Interface
    // -------------------------------------------------------------------------
    void Setup() override;
    void Update(double mytime, bool update_assets = true) override;

    int GetDOF() override { return m_num_internal_states; }
    void InjectVariables(MotionSystemDescriptor& descriptor) override;
    void InjectKRMmatrices(MotionSystemDescriptor& descriptor) override;

    void IntStateGather(const unsigned int off_x,
                        MotionState& x,
                        const unsigned int off_v,
                        MotionStateDelta& v,
                        double& T) override;
    void IntStateScatter(const unsigned int off_x,
                         const MotionState& x,
                         const unsigned int off_v,
                         const MotionStateDelta& v,
                         const double T,
                         bool full_update) override;
    void IntStateGatherAcceleration(const unsigned int off_a, MotionStateDelta& a) override;
    void IntStateScatterAcceleration(const unsigned int off_a, const MotionStateDelta& a) override;
    void IntLoadResidual_F(const unsigned int off, MotionVectorDynamic<>& R, const double c) override;
    void IntLoadResidual_Mv(const unsigned int off,
                            MotionVectorDynamic<>& R,
                            const MotionVectorDynamic<>& w,
                            const double c) override;
    void IntToDescriptor(const unsigned int off_v,
                         const MotionStateDelta& v,
                         const MotionVectorDynamic<>& R,
                         const unsigned int off_L,
                         const MotionVectorDynamic<>& L,
                         const MotionVectorDynamic<>& Qc) override;
    void IntFromDescriptor(const unsigned int off_v,
                           MotionStateDelta& v,
                           const unsigned int off_L,
                           MotionVectorDynamic<>& L) override;
    void KRMmatricesLoad(double Kfactor, double Rfactor, double Mfactor) override;

    void VariablesFbReset() override;
    void VariablesFbLoadForces(double factor = 1) override;
    void VariablesQbLoadSpeed() override;
    void VariablesQbSetSpeed(double step = 0) override;
    void VariablesFbIncrementMq() override;

  private:
    enum class NodeKind {
        Boundary = 0,
        Volume = 1,
        CylinderPort = 2,
        MotorPort = 3
    };

    struct NodeDef {
        int id = -1;
        NodeKind kind = NodeKind::Volume;
        double volume_mm3 = 5.0e4;
        double extra_pipe_volume_mm3 = 0.0;
        double initial_pressure_mpa = 0.1;
        double constant_pressure_mpa = 0.1;
        std::shared_ptr<MotionFunction> pressure_func;
        std::shared_ptr<MotionHydraulicCylinder> cylinder;
        std::shared_ptr<MotionHydraulicMotor> motor;
        bool port_b = false;

        int internal_state_idx = -1;  ///< >=0 for Volume nodes
        int krm_col_idx = -1;         ///< >=0 in m_krm_R for Volume / CylinderPort / MotorPort

        double current_pressure_mpa = 0.1;
        double current_net_flow_mm3_s = 0.0;
        double current_dp_dt_mpa_s = 0.0;
    };

    struct AccumulatorDef {
        int id = -1;
        int node_idx = -1;
        double precharge_mpa = 10.0;
        double gas_volume_mm3 = 1.0e6;
        double gamma = 1.3;
    };

    enum class BranchKind {
        Pump = 0,
        FlowSource = 1,
        ReliefValve = 2,
        CheckValve = 3,
        ThrottleValve = 4,
        PressureReducingValve = 5,
        SequenceValve = 6,
        Pipe = 7,
        Filter = 8,
        FourWayValve = 9
    };

    struct BranchDef {
        int id = -1;
        BranchKind kind = BranchKind::ThrottleValve;
        int n1 = -1;  ///< suction / inlet / P
        int n2 = -1;  ///< delivery / outlet / T
        int n3 = -1;  ///< A (FourWayValve)
        int n4 = -1;  ///< B (FourWayValve)

        double p1 = 0.0;
        double p2 = 0.0;
        double p3 = 0.0;
        double p4 = 0.0;
        double p5 = 0.0;
        CenterMode center_mode = CenterMode::ClosedCenter;
        double constant_cmd = 0.0;
        std::shared_ptr<MotionFunction> cmd_func;

        int spool_internal_idx = -1;  ///< >=0 for dynamic ServoValve
        int spool_krm_col_idx = -1;

        // Cached telemetry
        double flow_mm3_s = 0.0;
        double flow_a_mm3_s = 0.0;
        double flow_b_mm3_s = 0.0;
        double delta_p_mpa = 0.0;
        double spool_pos = 0.0;
        double cmd_val = 0.0;
        double power_w = 0.0;
    };

    struct ExternalVarEntry {
        MotionPhysicsItem* owner_item = nullptr;
        MotionVariablesGenericDiagonalMass* vars = nullptr;
        int krm_base_col = -1;
    };

    int RequireNodeIndex(int node_id) const;
    void EvaluateNetwork(double time, const MotionStateDelta* full_v = nullptr);

    double m_bulk_modulus_mpa = 1400.0;
    double m_density_kg_m3 = 860.0;
    double m_kinematic_viscosity_cst = 46.0;
    double m_regularization_mpa = 0.01;

    std::vector<NodeDef> m_nodes;
    std::map<int, int> m_node_index;

    std::vector<AccumulatorDef> m_accumulators;
    std::map<int, int> m_acc_index;

    std::vector<BranchDef> m_branches;
    std::map<int, int> m_branch_index;

    bool m_finalized = false;
    int m_num_internal_states = 0;
    int m_total_krm_dofs = 0;
    std::vector<ExternalVarEntry> m_external_vars;
    MotionVectorDynamic<> m_external_rhs;

    MotionVectorDynamic<> m_states;
    MotionVectorDynamic<> m_states_dt;
    bool m_has_scattered_acc = false;
    MotionVectorDynamic<> m_internal_rhs;
    MotionVariablesGenericDiagonalMass* m_variables = nullptr;
    MotionKblockGeneric* m_krm = nullptr;
    MotionMatrixDynamic<> m_krm_R;
};

MOTION_CLASS_VERSION(MotionHydraulicCircuit, 0)

}  // namespace motion

#endif
