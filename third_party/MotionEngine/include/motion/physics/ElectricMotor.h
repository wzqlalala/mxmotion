#ifndef MOTION_ELECTRIC_MOTOR_H
#define MOTION_ELECTRIC_MOTOR_H

#include "motion/physics/Link.h"
#include "motion/physics/Body.h"
#include "motion/functions/Function.h"
#include "motion/solver/VariablesGenericDiagonalMass.h"
#include "motion/solver/KblockGeneric.h"

#include <utility>

namespace motion {

/// Bidirectional rotary electric servo motor (PMSM / BLDC / DC equivalent) coupling two rigid bodies
/// around a revolute/cylindrical axis with internal armature current & servo integral ODE states [i_a, v_int].
///
/// Sign & unit conventions:
/// - Body1 is the driven rotor (Action Body), Body2 is the stator/housing (Base Body).
/// - Joint angular speed omega_j = n_z . (omega_1 - omega_2) [rad/s]; motor shaft speed omega_m = gear_ratio * omega_j [rad/s].
/// - Armature ODE: L_a * di_a/dt = V_term - R_a * i_a - K_e * omega_m  (V in [V], i_a in [A], R_a in [Ohm], L_a in [H]).
/// - Output joint torque [N*mm]:
///     tau_em_nmm  = 1000.0 * gear_efficiency * gear_ratio * K_t * i_a   (K_t in [N*m/A])
///     tau_tot_nmm = tau_em_nmm - viscous_nmm_s_per_rad * omega_j
class MotionApi MotionElectricMotor : public MotionLink {
  public:
    enum class ControlMode {
        VoltageCommand = 0,     ///< Direct terminal voltage command V(t) [V]
        CurrentClosedLoop = 1,  ///< Armature current command I_ref(t) [A]
        SpeedClosedLoop = 2,    ///< Closed-loop joint speed command N_ref(t) [rpm]
        PositionClosedLoop = 3, ///< Closed-loop joint angle command theta_ref(t) [deg]
        ExternalInverter = 4    ///< Terminal voltage supplied monolithically by MotionElectricDriveNetwork
    };

    MotionElectricMotor();
    MotionElectricMotor(const MotionElectricMotor& other);
    ~MotionElectricMotor() override;

    MotionElectricMotor* Clone() const override;

    void Initialize(std::shared_ptr<MotionBody> body1,
                    std::shared_ptr<MotionBody> body2,
                    const MotionCoordsys<>& csys_abs);

    void Initialize(std::shared_ptr<MotionBody> body1,
                    std::shared_ptr<MotionBody> body2,
                    bool local,
                    const MotionCoordsys<>& csys1,
                    const MotionCoordsys<>& csys2);

    /// Unit scale from engineering torque [N*mm] to host MotionSystem torque units (1000.0 for mm-kg-s).
    void SetTorqueFromNmmScale(double torque_from_nmm);
    double GetTorqueFromNmmScale() const { return m_torque_from_nmm; }

    void SetElectricalParameters(double resistance_ohm,
                                 double inductance_h,
                                 double kt_nm_per_a,
                                 double ke_vs_per_rad);
    double GetResistanceOhm() const { return m_resistance_ohm; }
    double GetInductanceH() const { return m_inductance_h; }
    double GetTorqueConstantNmPerA() const { return m_kt_nm_per_a; }
    double GetBackEmfConstantVsPerRad() const { return m_ke_vs_per_rad; }

    void SetMechanicalParameters(double gear_ratio,
                                 double gear_efficiency,
                                 double viscous_nmm_s_per_rad,
                                 double max_current_a);
    double GetGearRatio() const { return m_gear_ratio; }
    double GetGearEfficiency() const { return m_gear_efficiency; }
    double GetViscousDampingNmmSPerRad() const { return m_viscous_nmm_s_per_rad; }
    double GetMaxCurrentA() const { return m_max_current_a; }

    void SetBusVoltageV(double bus_voltage_v);
    double GetBusVoltageV() const { return m_bus_voltage_v; }

    void SetControlMode(ControlMode mode) { m_control_mode = mode; }
    ControlMode GetControlMode() const { return m_control_mode; }

    void SetServoGains(double kp_pos_rpm_per_deg,
                       double kp_speed_a_per_rpm,
                       double ki_speed_a_per_rpm_s,
                       double kp_current_v_per_a);
    double GetKpPosRpmPerDeg() const { return m_kp_pos_rpm_per_deg; }
    double GetKpSpeedAPerRpm() const { return m_kp_speed_a_per_rpm; }
    double GetKiSpeedAPerRpmS() const { return m_ki_speed_a_per_rpm_s; }
    double GetKpCurrentVPerA() const { return m_kp_current_v_per_a; }

    void SetCommandFunction(std::shared_ptr<MotionFunction> function);
    void SetConstantCommand(double command_value);
    std::shared_ptr<MotionFunction> GetCommandFunction() const { return m_command_func; }
    double GetCommandValue(double time) const;

    void SetInitialCurrentA(double current_a, double integral_state = 0.0);
    double ApplySteadyInitialLoadTorque(double required_joint_torque_nmm);

    const MotionVectorDynamic<>& GetStates() const { return m_states; }
    void SetStates(const MotionVectorDynamic<>& states);
    MotionVariablesGenericDiagonalMass* GetInternalVariables() const { return m_variables; }

    /// Used by MotionElectricDriveNetwork when ControlMode == ExternalInverter.
    void SetExternalTerminalVoltageV(double voltage_v) { m_external_voltage_v = voltage_v; }
    double GetExternalTerminalVoltageV() const { return m_external_voltage_v; }

    /// Runtime telemetry queries.
    double GetCurrentA() const;
    double GetTerminalVoltageV() const;
    double GetBackEmfV() const;
    double GetAngleRad() const;
    double GetAngleDeg() const;
    double GetJointSpeedRadS() const { return m_omega_rad_s; }
    double GetJointSpeedRpm() const;
    double GetMotorSpeedRadS() const { return m_gear_ratio * m_omega_rad_s; }
    double GetMotorSpeedRpm() const;
    double GetElectromagneticTorqueNmm() const;
    double GetTotalTorqueNmm() const;
    double GetElectricalPowerW() const;
    double GetMechanicalPowerW() const;
    double GetCopperLossW() const;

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
    double EvaluateControlVoltage(double time,
                                  double ia,
                                  double int_state,
                                  double* dv_dia,
                                  double* dv_dint,
                                  double* dv_domega,
                                  double* dint_dt,
                                  double* dint_dint,
                                  double* dint_domega) const;
    void UpdateKinematicsAndJacobians(double time);

    MotionCoordsys<> m_csys1 = CSYSNORM;
    MotionCoordsys<> m_csys2 = CSYSNORM;
    MotionVector<> m_axis_world = VECT_Z;

    int m_turns = 0;
    double m_angle = 0.0;
    double m_last_angle = 0.0;
    double m_rest_angle = 0.0;
    double m_omega_rad_s = 0.0;

    double m_torque_from_nmm = 0.001;
    double m_resistance_ohm = 0.45;
    double m_inductance_h = 0.003;
    double m_kt_nm_per_a = 0.85;
    double m_ke_vs_per_rad = 0.85;

    double m_gear_ratio = 1.0;
    double m_gear_efficiency = 0.96;
    double m_viscous_nmm_s_per_rad = 10.0;
    double m_max_current_a = 60.0;
    double m_bus_voltage_v = 48.0;

    ControlMode m_control_mode = ControlMode::SpeedClosedLoop;
    double m_kp_pos_rpm_per_deg = 8.0;
    double m_kp_speed_a_per_rpm = 0.25;
    double m_ki_speed_a_per_rpm_s = 2.5;
    double m_kp_current_v_per_a = 6.0;

    std::shared_ptr<MotionFunction> m_command_func;
    double m_constant_command = 0.0;

    double m_initial_current_a = 0.0;
    double m_initial_integral = 0.0;
    double m_external_voltage_v = 0.0;
    mutable double m_last_terminal_voltage_v = 0.0;

    MotionVariablesGenericDiagonalMass* m_variables = nullptr;
    MotionKblockGeneric* m_krm = nullptr;
    MotionVectorDynamic<> m_states;
    MotionVectorDynamic<> m_states_dt;
    bool m_has_scattered_acc = false;
    MotionVectorDynamic<> m_Qforce; ///< [tau1_loc(3), tau2_loc(3), rhs_ia, rhs_int]
    Eigen::MatrixXd m_R;            ///< 14x14 Jacobian wrt [v1,w1, v2,w2, ia, v_int]
};

}  // namespace motion

#endif
