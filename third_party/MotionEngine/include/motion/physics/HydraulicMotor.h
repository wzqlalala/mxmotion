#ifndef MOTION_HYDRAULIC_MOTOR_H
#define MOTION_HYDRAULIC_MOTOR_H

#include "motion/physics/Link.h"
#include "motion/physics/Body.h"
#include "motion/functions/Function.h"
#include "motion/solver/VariablesGenericDiagonalMass.h"
#include "motion/solver/KblockGeneric.h"

#include <utility>

namespace motion {

/// Bidirectional rotary hydraulic motor coupling two rigid bodies around a revolute/cylindrical axis
/// with internal chamber pressure ODE states [P_A, P_B] in [MPa].
///
/// Sign & unit conventions:
/// - Body1 is the driven rotor (Action Body), Body2 is the motor housing (Base Body).
/// - Positive shaft angular speed omega_m = n_z . (omega_1 - omega_2) [rad/s] rotates Body1 positively
///   about the motor Z axis relative to Body2, drawing volumetric flow d_m * omega_m out of port A
///   and returning d_m * omega_m into port B, where d_m = 1000 * displacement_cc_rev / (2 * pi) [mm^3/rad].
/// - Positive net pressure (P_A - P_B) applies positive torque +tau_m * n_z onto Body1 and -tau_m * n_z onto Body2:
///     tau_ext_nmm = eta_hm * d_m * (P_A - P_B) - viscous_nmm_s_per_rad * omega_m
///   Notice 1 MPa * 1 mm^3 == 1 N*mm! Host system torque scaling is configured via SetTorqueFromNmmScale
///   (1000.0 for mm-kg-s, 0.001 for SI m-kg-s).
class MotionApi MotionHydraulicMotor : public MotionLink {
  public:
    enum class SupplyMode {
        ClosedPort = 0,       ///< Sealed A & B ports (hydraulic rotary lock + internal leakage)
        FlowCommand = 1,      ///< Commanded volumetric flow [L/min] (+ drives +omega via A, - drives -omega via B)
        DirectionalValve = 2, ///< 4-way proportional directional valve u(t) in [-1, 1]
        ExternalCircuit = 3   ///< Ports A & B driven by an external MotionHydraulicCircuit network
    };

    MotionHydraulicMotor();
    MotionHydraulicMotor(const MotionHydraulicMotor& other);
    ~MotionHydraulicMotor() override;

    MotionHydraulicMotor* Clone() const override;

    /// Initialize motor frames on rotor (body1) and housing (body2); Z axis of csys is the motor shaft axis.
    void Initialize(std::shared_ptr<MotionBody> body1,
                    std::shared_ptr<MotionBody> body2,
                    const MotionCoordsys<>& csys_abs);

    void Initialize(std::shared_ptr<MotionBody> body1,
                    std::shared_ptr<MotionBody> body2,
                    bool local,
                    const MotionCoordsys<>& csys1,
                    const MotionCoordsys<>& csys2);

    /// Unit scale from engineering torque [N*mm] to host MotionSystem torque units.
    /// Default is 0.001 (SI N*m); for mm-kg-s call SetTorqueFromNmmScale(1000.0).
    void SetTorqueFromNmmScale(double torque_from_nmm);
    double GetTorqueFromNmmScale() const { return m_torque_from_nmm; }

    /// Motor displacement [mL/rev = cm^3/rev], mechanical efficiency, and port chamber volumes [mm^3].
    void SetDisplacementCcRev(double displacement_cc_rev);
    double GetDisplacementCcRev() const { return m_displacement_cc_rev; }
    double GetDisplacementMm3PerRad() const;

    void SetMechanicalEfficiency(double efficiency);
    double GetMechanicalEfficiency() const { return m_mech_efficiency; }

    void SetChamberVolumesMm3(double volume_a_mm3, double volume_b_mm3);
    double GetVolumeAMm3() const { return m_volume_a_mm3; }
    double GetVolumeBMm3() const { return m_volume_b_mm3; }

    void SetFluidProperties(double bulk_modulus_mpa, double density_kg_m3 = 860.0);
    void SetInternalLeakage(double lpm_per_mpa);
    void SetViscousDamping(double nmm_s_per_rad);

    double GetBulkModulusMPa() const { return m_bulk_modulus_mpa; }
    double GetFluidDensityKgM3() const { return m_density_kg_m3; }
    double GetInternalLeakageLpmPerMPa() const { return m_internal_leakage_lpm_per_mpa; }
    double GetViscousDampingNmmSPerRad() const { return m_viscous_nmm_s_per_rad; }

    /// Standalone supply / valve / external circuit configuration.
    void SetSupplyMode(SupplyMode mode) { m_supply_mode = mode; }
    SupplyMode GetSupplyMode() const { return m_supply_mode; }

    void SetSupplyPressures(double supply_mpa, double tank_mpa);
    double GetSupplyPressureMPa() const { return m_supply_pressure_mpa; }
    double GetTankPressureMPa() const { return m_tank_pressure_mpa; }

    void SetValveRating(double rated_flow_lpm,
                        double rated_pressure_drop_mpa,
                        double regularization_mpa = 0.01);
    double GetRatedFlowLpm() const { return m_rated_flow_lpm; }
    double GetRatedPressureDropMPa() const { return m_rated_pressure_drop_mpa; }

    void SetCommandFunction(std::shared_ptr<MotionFunction> function);
    void SetConstantCommand(double command_value);
    std::shared_ptr<MotionFunction> GetCommandFunction() const { return m_command_func; }
    double GetCommandValue(double time) const;

    void SetInitialPressures(double pressure_a_mpa, double pressure_b_mpa);
    double GetInitialPressureAMPa() const { return m_initial_pressure_a_mpa; }
    double GetInitialPressureBMPa() const { return m_initial_pressure_b_mpa; }

    std::pair<double, double> ComputeSteadyInitialPressures(double required_torque_nmm,
                                                            double preload_pressure_mpa = 1.0) const;
    std::pair<double, double> ApplySteadyInitialPressures(double required_torque_nmm,
                                                          double preload_pressure_mpa = 1.0);

    const MotionVectorDynamic<>& GetStates() const { return m_states; }
    void SetStates(const MotionVectorDynamic<>& states);
    MotionVariablesGenericDiagonalMass* GetInternalVariables() const { return m_variables; }

    void SetExternalCircuitFlowsMm3S(double qa_mm3_s, double qb_mm3_s) {
        m_external_qa_mm3_s = qa_mm3_s;
        m_external_qb_mm3_s = qb_mm3_s;
    }
    std::pair<double, double> GetExternalCircuitFlowsMm3S() const {
        return std::make_pair(m_external_qa_mm3_s, m_external_qb_mm3_s);
    }

    std::pair<double, double> EvaluatePortFlowsMm3S(double time,
                                                    double pa_mpa,
                                                    double pb_mpa,
                                                    double* dqa_dpa = nullptr,
                                                    double* dqb_dpb = nullptr) const;

    /// Runtime telemetry queries.
    double GetPressureAMPa() const;
    double GetPressureBMPa() const;
    double GetAngleRad() const;
    double GetAngleDeg() const;
    double GetSpeedRadS() const { return m_omega_rad_s; }
    double GetSpeedDegS() const;
    double GetSpeedRpm() const;
    double GetHydraulicTorqueNmm() const;
    double GetTotalTorqueNmm() const;
    double GetFlowALpm() const;
    double GetFlowBLpm() const;
    double GetMechanicalPowerW() const;
    double GetFluidPowerW() const;

    MotionCoordsys<> GetLinkRelativeCoords() override { return m_csys2; }

  protected:
    void Update(double mytime, bool update_assets = true) override;

  private:
    int GetDOF() override { return 2; }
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
    void ConstraintsFbLoadForces(double factor = 1) override;

    void AllocateSolverBlocks();
    void UpdateKinematicsAndJacobians(double time);

    MotionCoordsys<> m_csys1;
    MotionCoordsys<> m_csys2;
    MotionVector<> m_axis_world = VECT_Z;

    int m_turns = 0;
    double m_angle = 0.0;
    double m_last_angle = 0.0;
    double m_rest_angle = 0.0;
    double m_omega_rad_s = 0.0;

    double m_torque_from_nmm = 0.001;
    double m_displacement_cc_rev = 50.0;
    double m_mech_efficiency = 0.95;
    double m_volume_a_mm3 = 5.0e4;
    double m_volume_b_mm3 = 5.0e4;

    double m_bulk_modulus_mpa = 1400.0;
    double m_density_kg_m3 = 860.0;
    double m_internal_leakage_lpm_per_mpa = 0.0;
    double m_viscous_nmm_s_per_rad = 100.0;

    SupplyMode m_supply_mode = SupplyMode::DirectionalValve;
    double m_supply_pressure_mpa = 21.0;
    double m_tank_pressure_mpa = 0.1;
    double m_rated_flow_lpm = 40.0;
    double m_rated_pressure_drop_mpa = 3.5;
    double m_regularization_mpa = 0.01;

    std::shared_ptr<MotionFunction> m_command_func;
    double m_constant_command = 0.0;

    double m_initial_pressure_a_mpa = 1.0;
    double m_initial_pressure_b_mpa = 1.0;
    double m_external_qa_mm3_s = 0.0;
    double m_external_qb_mm3_s = 0.0;

    MotionVectorDynamic<> m_states;
    MotionVectorDynamic<> m_states_dt;
    bool m_has_scattered_acc = false;
    MotionVectorDynamic<> m_Qforce;  ///< [torque1_loc(3), torque2_loc(3), rhs_PA, rhs_PB]
    MotionVariablesGenericDiagonalMass* m_variables = nullptr;
    MotionKblockGeneric* m_krm = nullptr;
    MotionMatrixDynamic<> m_R;       ///< 14 x 14 analytical damping/pressure Jacobian
};

MOTION_CLASS_VERSION(MotionHydraulicMotor, 0)

}  // namespace motion

#endif
