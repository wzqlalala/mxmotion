#ifndef MOTION_HYDRAULIC_CYLINDER_H
#define MOTION_HYDRAULIC_CYLINDER_H

#include "motion/physics/LinkTSDA.h"
#include "motion/functions/Function.h"

#include <utility>

namespace motion {

/// Double-acting single-rod (or symmetric) hydraulic cylinder coupled bidirectionally
/// with multi-body mechanics via MotionLinkTSDA + internal pressure ODE states [P_A, P_B].
///
/// Sign & unit conventions:
/// - Endpoint 1 (Body1 / Piston-Rod end) and Endpoint 2 (Body2 / Barrel-Cap end):
///   Positive axial velocity (m_length_dt > 0) corresponds to cylinder extension (stroke increasing),
///   expanding chamber A (cap side, area A_A) and compressing chamber B (rod-annulus side, area A_B).
/// - Positive force pushes Body1 away from Body2:
///   F_ext_N = P_A * A_A - P_B * A_B - c_v * s_dot + F_endstop
/// - Hydraulic quantities use industrial engineering units:
///   Pressures & bulk modulus in [MPa], geometry in [mm, mm^2, mm^3], volumetric flow in [L/min],
///   force in [N] (scaled into host MotionSystem units via SetUnitScales, e.g. length_to_mm=1,
///   force_from_newton=1000 for mm-kg-s, or length_to_mm=1000, force_from_newton=1 for SI m-kg-s).
class MotionApi MotionHydraulicCylinder : public MotionLinkTSDA {
  public:
    enum class SupplyMode {
        ClosedPort = 0,       ///< Sealed A & B ports (compressible oil spring + internal leakage)
        FlowCommand = 1,      ///< Commanded volumetric flow [L/min] (+ extends via A, - retracts via B; opposite port drains to tank)
        DirectionalValve = 2, ///< 4-way proportional directional valve with normalized spool command u(t) in [-1, 1]
        ExternalCircuit = 3   ///< Ports A & B driven by an external MotionHydraulicCircuit network
    };

    MotionHydraulicCylinder();
    MotionHydraulicCylinder(const MotionHydraulicCylinder& other);
    ~MotionHydraulicCylinder() override = default;

    MotionHydraulicCylinder* Clone() const override;

    /// Initialize cylinder endpoints on two bodies and register internal stiff [P_A, P_B] ODEs.
    void Initialize(std::shared_ptr<MotionBody> body1,
                    std::shared_ptr<MotionBody> body2,
                    bool pos_are_relative,
                    MotionVector<> loc1,
                    MotionVector<> loc2);

    /// Unit conversion between host MotionSystem and cylinder engineering units [mm, N].
    /// Default is SI (length_to_mm = 1000.0, force_from_newton = 1.0).
    /// For mm-kg-s systems, call SetUnitScales(1.0, 1000.0).
    void SetUnitScales(double length_to_mm, double force_from_newton);
    double GetLengthToMmScale() const { return m_length_to_mm; }
    double GetForceFromNewtonScale() const { return m_force_from_newton; }

    /// Cylinder bore, rod, stroke, and initial stroke at t=0 [mm].
    void SetGeometry(double piston_diameter_mm,
                     double rod_diameter_mm,
                     double stroke_mm,
                     double initial_stroke_mm);
    void SetDeadVolumesMm3(double dead_volume_a_mm3, double dead_volume_b_mm3);
    void SetRetractedLengthMm(double retracted_length_mm);

    double GetPistonDiameterMm() const { return m_piston_diameter_mm; }
    double GetRodDiameterMm() const { return m_rod_diameter_mm; }
    double GetStrokeLimitMm() const { return m_stroke_mm; }
    double GetInitialStrokeMm() const { return m_initial_stroke_mm; }
    double GetRetractedLengthMm() const { return m_retracted_length_mm; }
    double GetDeadVolumeAMm3() const { return m_dead_volume_a_mm3; }
    double GetDeadVolumeBMm3() const { return m_dead_volume_b_mm3; }
    double GetAreaAMm2() const;
    double GetAreaBMm2() const;

    /// Oil properties and cylinder dissipation / end-stop parameters.
    void SetFluidProperties(double bulk_modulus_mpa, double density_kg_m3 = 860.0);
    void SetInternalLeakage(double lpm_per_mpa);
    void SetViscousFriction(double n_s_per_mm);
    void SetEndStopParameters(double stiffness_n_per_mm, double damping_n_s_per_mm, double ramp_mm = 0.5);

    double GetBulkModulusMPa() const { return m_bulk_modulus_mpa; }
    double GetFluidDensityKgM3() const { return m_density_kg_m3; }
    double GetInternalLeakageLpmPerMPa() const { return m_internal_leakage_lpm_per_mpa; }
    double GetViscousFrictionNSPerMm() const { return m_viscous_friction_n_s_per_mm; }

    /// Hydraulic supply & control valve / flow command configuration.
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

    /// Initial chamber pressures [MPa] and steady-state load-balancing initialization.
    void SetInitialPressures(double pressure_a_mpa, double pressure_b_mpa);
    double GetInitialPressureAMPa() const { return m_initial_pressure_a_mpa; }
    double GetInitialPressureBMPa() const { return m_initial_pressure_b_mpa; }

    /// Compute non-cavitating initial pressures (P_A0, P_B0) >= max(P_tank, preload_pressure_mpa)
    /// such that P_A0 * A_A - P_B0 * A_B == required_extension_force_n.
    std::pair<double, double> ComputeSteadyInitialPressures(double required_extension_force_n,
                                                            double preload_pressure_mpa = 1.0) const;

    /// Compute and immediately load steady-state pressures into initial conditions and active ODE states.
    std::pair<double, double> ApplySteadyInitialPressures(double required_extension_force_n,
                                                          double preload_pressure_mpa = 1.0);

    /// Runtime physical state & telemetry queries (all pure const evaluations on accepted state).
    double GetPressureAMPa() const;
    double GetPressureBMPa() const;
    double GetStrokeMm() const;
    double GetStrokeRateMmS() const;
    double GetVolumeAMm3() const;
    double GetVolumeBMm3() const;
    double GetHydraulicForceN() const;
    double GetEndStopForceN() const;
    double GetTotalForceN() const;
    double GetFlowALpm() const;
    double GetFlowBLpm() const;
    double GetMechanicalPowerW() const;
    double GetFluidPowerW() const;

    /// Evaluate chamber flows [mm^3/s] (positive into chamber) and optional dQ/dP [mm^3/(s*MPa)].
    std::pair<double, double> EvaluatePortFlowsMm3S(double time,
                                                    double pa_mpa,
                                                    double pb_mpa,
                                                    double* dqa_dpa = nullptr,
                                                    double* dqb_dpb = nullptr) const;

    /// Record external circuit net flows [mm^3/s] for telemetry when SupplyMode == ExternalCircuit.
    void SetExternalCircuitFlowsMm3S(double qa_mm3_s, double qb_mm3_s) {
        m_external_qa_mm3_s = qa_mm3_s;
        m_external_qb_mm3_s = qb_mm3_s;
    }
    std::pair<double, double> GetExternalCircuitFlowsMm3S() const {
        return std::make_pair(m_external_qa_mm3_s, m_external_qb_mm3_s);
    }

    double EvaluateStrokeMmFromLength(double length_sys) const;
    double EvaluateEndStopForceN(double stroke_mm, double stroke_rate_mm_s) const;
    double EvaluateVolumeAMm3(double stroke_mm) const;
    double EvaluateVolumeBMm3(double stroke_mm) const;

  private:
    void BindCallbacks();

    double m_length_to_mm = 1000.0;
    double m_force_from_newton = 1.0;

    double m_piston_diameter_mm = 80.0;
    double m_rod_diameter_mm = 45.0;
    double m_stroke_mm = 400.0;
    double m_initial_stroke_mm = 200.0;
    double m_retracted_length_mm = 0.0;
    bool m_auto_retracted_length = true;

    double m_dead_volume_a_mm3 = 5.0e4;
    double m_dead_volume_b_mm3 = 5.0e4;

    double m_bulk_modulus_mpa = 1400.0;
    double m_density_kg_m3 = 860.0;
    double m_internal_leakage_lpm_per_mpa = 0.0;
    double m_viscous_friction_n_s_per_mm = 5.0;

    double m_end_stop_stiffness_n_per_mm = 1.0e5;
    double m_end_stop_damping_n_s_per_mm = 50.0;
    double m_end_stop_ramp_mm = 0.5;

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
};

MOTION_CLASS_VERSION(MotionHydraulicCylinder, 0)

}  // namespace motion

#endif
