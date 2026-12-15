#ifndef MOTION_INTEGRATED_ACTUATORS_H
#define MOTION_INTEGRATED_ACTUATORS_H

#include "motion/physics/LinkTSDA.h"
#include "motion/functions/Function.h"

#include <utility>

namespace motion {

/// Integrated Electro-Mechanical Actuator (EMA): brushless servo motor + gear reducer + ball/roller screw
/// coupled bidirectionally with multibody mechanics via MotionLinkTSDA + internal stiff [i_a, i_int] ODEs.
class MotionApi MotionElectroMechanicalActuator : public MotionLinkTSDA {
  public:
    enum class ControlMode {
        PositionServo = 0,     ///< Command is target stroke s_ref(t) [mm]
        VelocityServo = 1,     ///< Command is target extension speed v_ref(t) [mm/s]
        VoltageCommand = 2,    ///< Command is motor terminal voltage V(t) [V]
        ExternalInverter = 3   ///< Terminal voltage supplied monolithically by MotionElectricDriveNetwork
    };

    MotionElectroMechanicalActuator();
    MotionElectroMechanicalActuator(const MotionElectroMechanicalActuator& other);
    ~MotionElectroMechanicalActuator() override = default;

    MotionElectroMechanicalActuator* Clone() const override;

    void Initialize(std::shared_ptr<MotionBody> body1,
                    std::shared_ptr<MotionBody> body2,
                    bool pos_are_relative,
                    MotionVector<> loc1,
                    MotionVector<> loc2);

    void SetUnitScales(double length_to_mm, double force_from_newton);
    double GetLengthToMmScale() const { return m_length_to_mm; }
    double GetForceFromNewtonScale() const { return m_force_from_newton; }

    void SetGeometry(double screw_lead_mm_rev,
                     double gear_ratio,
                     double stroke_mm,
                     double initial_stroke_mm);
    double GetScrewLeadMmRev() const { return m_screw_lead_mm_rev; }
    double GetGearRatio() const { return m_gear_ratio; }
    double GetStrokeLimitMm() const { return m_stroke_mm; }
    double GetInitialStrokeMm() const { return m_initial_stroke_mm; }
    double GetRetractedLengthMm() const { return m_retracted_length_mm; }
    double GetRadPerMmRatio() const;

    void SetMotorParameters(double resistance_ohm,
                            double inductance_h,
                            double kt_nm_per_a,
                            double ke_vs_per_rad,
                            double bus_voltage_v,
                            double max_current_a);
    double GetResistanceOhm() const { return m_resistance_ohm; }
    double GetInductanceH() const { return m_inductance_h; }
    double GetTorqueConstantNmPerA() const { return m_kt_nm_per_a; }
    double GetBackEmfConstantVsPerRad() const { return m_ke_vs_per_rad; }
    double GetBusVoltageV() const { return m_bus_voltage_v; }
    double GetMaxCurrentA() const { return m_max_current_a; }

    void SetMechanicalLoss(double mechanical_efficiency, double viscous_friction_n_s_per_mm);
    double GetMechanicalEfficiency() const { return m_mech_efficiency; }
    double GetViscousFrictionNSPerMm() const { return m_viscous_n_s_per_mm; }

    void SetControlMode(ControlMode mode) { m_control_mode = mode; }
    ControlMode GetControlMode() const { return m_control_mode; }

    void SetServoGains(double kp_pos_mms_per_mm,
                       double kp_vel_a_per_mms,
                       double ki_vel_a_per_mm,
                       double kp_current_v_per_a);

    void SetCommandFunction(std::shared_ptr<MotionFunction> function);
    void SetConstantCommand(double command_value);
    double GetCommandValue(double time) const;

    double ApplySteadyInitialLoad(double required_extension_force_n);

    void SetExternalTerminalVoltageV(double voltage_v) { m_external_voltage_v = voltage_v; }
    double GetExternalTerminalVoltageV() const { return m_external_voltage_v; }

    double EvaluateStrokeMmFromLength(double length_sys) const;
    double EvaluateEndStopForceN(double stroke_mm, double stroke_rate_mm_s) const;
    double EvaluateTerminalVoltage(double time,
                                   double stroke_mm,
                                   double vel_mm_s,
                                   double ia,
                                   double i_int,
                                   double* dv_dia = nullptr,
                                   double* dv_dint = nullptr,
                                   double* dint_dt = nullptr,
                                   double* dint_dint = nullptr) const;

    /// Runtime telemetry queries.
    double GetStrokeMm() const;
    double GetVelocityMmS() const;
    double GetMotorSpeedRadS() const;
    double GetMotorSpeedRpm() const;
    double GetCurrentA() const;
    double GetVoltageV() const;
    double GetThrustForceN() const;
    double GetTotalForceN() const;
    double GetElectricalPowerW() const;
    double GetMechanicalPowerW() const;

  private:
    void BindCallbacks();

    double m_length_to_mm = 1000.0;
    double m_force_from_newton = 1.0;

    double m_screw_lead_mm_rev = 10.0;
    double m_gear_ratio = 2.0;
    double m_stroke_mm = 300.0;
    double m_initial_stroke_mm = 150.0;
    double m_retracted_length_mm = 0.0;
    bool m_auto_retracted_length = true;

    double m_resistance_ohm = 0.40;
    double m_inductance_h = 0.0025;
    double m_kt_nm_per_a = 0.65;
    double m_ke_vs_per_rad = 0.65;
    double m_bus_voltage_v = 270.0;
    double m_max_current_a = 45.0;

    double m_mech_efficiency = 0.90;
    double m_viscous_n_s_per_mm = 2.5;
    double m_endstop_stiffness_n_per_mm = 5.0e4;
    double m_endstop_damping_n_s_per_mm = 80.0;

    ControlMode m_control_mode = ControlMode::PositionServo;
    double m_kp_pos_mms_per_mm = 12.0;
    double m_kp_vel_a_per_mms = 0.35;
    double m_ki_vel_a_per_mm = 2.0;
    double m_kp_current_v_per_a = 5.0;

    std::shared_ptr<MotionFunction> m_command_func;
    double m_constant_command = 150.0;

    double m_initial_current_a = 0.0;
    double m_initial_integral = 0.0;
    double m_external_voltage_v = 0.0;
};

/// Integrated Electro-Hydrostatic Actuator (EHA): variable-speed bidirectional servo motor + micro-pump
/// + pressurized boost accumulator + double-acting cylinder with internal [P_A, P_B, omega_p, v_int] ODEs.
class MotionApi MotionElectroHydraulicActuator : public MotionLinkTSDA {
  public:
    enum class ControlMode {
        PositionServo = 0,     ///< Command is target stroke s_ref(t) [mm]
        SpeedCommand = 1,      ///< Command is target pump speed N_ref(t) [rpm]
        VoltageCommand = 2,    ///< Command is servo motor voltage V(t) [V]
        ExternalInverter = 3   ///< Motor voltage supplied monolithically by MotionElectricDriveNetwork
    };

    MotionElectroHydraulicActuator();
    MotionElectroHydraulicActuator(const MotionElectroHydraulicActuator& other);
    ~MotionElectroHydraulicActuator() override = default;

    MotionElectroHydraulicActuator* Clone() const override;

    void Initialize(std::shared_ptr<MotionBody> body1,
                    std::shared_ptr<MotionBody> body2,
                    bool pos_are_relative,
                    MotionVector<> loc1,
                    MotionVector<> loc2);

    void SetUnitScales(double length_to_mm, double force_from_newton);

    void SetCylinderGeometry(double piston_diameter_mm,
                             double rod_diameter_mm,
                             double stroke_mm,
                             double initial_stroke_mm,
                             double dead_volume_mm3 = 5.0e4);
    double GetPistonDiameterMm() const { return m_piston_diameter_mm; }
    double GetRodDiameterMm() const { return m_rod_diameter_mm; }
    double GetStrokeLimitMm() const { return m_stroke_mm; }
    double GetInitialStrokeMm() const { return m_initial_stroke_mm; }
    double GetAreaAMm2() const;
    double GetAreaBMm2() const;

    void SetPumpAndFluidParameters(double pump_displacement_cc_rev,
                                   double bulk_modulus_mpa,
                                   double boost_pressure_mpa,
                                   double max_relief_pressure_mpa,
                                   double leakage_lpm_per_mpa = 0.02,
                                   double pump_efficiency = 0.92);
    double GetPumpDisplacementCcRev() const { return m_pump_disp_cc_rev; }
    double GetPumpDispMm3PerRad() const;
    double GetBoostPressureMPa() const { return m_boost_pressure_mpa; }
    double GetMaxReliefPressureMPa() const { return m_max_pressure_mpa; }

    void SetServoMotorParameters(double resistance_ohm,
                                 double kt_nm_per_a,
                                 double ke_vs_per_rad,
                                 double rotor_inertia_kg_mm2,
                                 double bus_voltage_v,
                                 double max_current_a);
    double GetResistanceOhm() const { return m_resistance_ohm; }
    double GetTorqueConstantNmPerA() const { return m_kt_nm_per_a; }
    double GetBackEmfConstantVsPerRad() const { return m_ke_vs_per_rad; }
    double GetRotorInertiaKgMm2() const { return m_rotor_inertia_kg_mm2; }
    double GetEffectiveInertiaNmmS2() const;
    double GetBusVoltageV() const { return m_bus_voltage_v; }
    double GetMaxCurrentA() const { return m_max_current_a; }

    void SetViscousFriction(double cylinder_viscous_n_s_per_mm, double pump_viscous_nmm_s_per_rad = 2.0);

    void SetControlMode(ControlMode mode) { m_control_mode = mode; }
    ControlMode GetControlMode() const { return m_control_mode; }
    void SetServoGains(double kp_pos_rpm_per_mm, double kp_speed_v_per_rpm, double ki_speed_v_per_rpm_s);

    void SetCommandFunction(std::shared_ptr<MotionFunction> function);
    void SetConstantCommand(double command_value);
    double GetCommandValue(double time) const;

    std::pair<double, double> ApplySteadyInitialLoad(double required_extension_force_n);

    void SetExternalTerminalVoltageV(double voltage_v) { m_external_voltage_v = voltage_v; }
    double GetExternalTerminalVoltageV() const { return m_external_voltage_v; }

    double EvaluateStrokeMmFromLength(double length_sys) const;
    double EvaluateEndStopForceN(double stroke_mm, double stroke_rate_mm_s) const;
    double EvaluateControlVoltage(double time,
                                  double stroke_mm,
                                  double omega_p,
                                  double v_int,
                                  double* dv_domega = nullptr,
                                  double* dv_dint = nullptr,
                                  double* dint_dt = nullptr,
                                  double* dint_domega = nullptr,
                                  double* dint_dint = nullptr) const;

    /// Runtime telemetry queries.
    double GetPressureAMPa() const;
    double GetPressureBMPa() const;
    double GetPumpSpeedRadS() const;
    double GetPumpSpeedRpm() const;
    double GetCurrentA() const;
    double GetVoltageV() const;
    double GetStrokeMm() const;
    double GetVelocityMmS() const;
    double GetHydraulicForceN() const;
    double GetTotalForceN() const;
    double GetElectricalPowerW() const;
    double GetHydraulicPowerW() const;
    double GetMechanicalPowerW() const;

  private:
    void BindCallbacks();

    double m_length_to_mm = 1000.0;
    double m_force_from_newton = 1.0;

    double m_piston_diameter_mm = 70.0;
    double m_rod_diameter_mm = 40.0;
    double m_stroke_mm = 300.0;
    double m_initial_stroke_mm = 150.0;
    double m_retracted_length_mm = 0.0;
    bool m_auto_retracted_length = true;
    double m_dead_volume_mm3 = 5.0e4;

    double m_pump_disp_cc_rev = 4.5;
    double m_bulk_modulus_mpa = 1400.0;
    double m_boost_pressure_mpa = 1.5;
    double m_max_pressure_mpa = 28.0;
    double m_leakage_lpm_per_mpa = 0.02;
    double m_pump_efficiency = 0.92;

    double m_resistance_ohm = 0.35;
    double m_kt_nm_per_a = 0.55;
    double m_ke_vs_per_rad = 0.55;
    double m_rotor_inertia_kg_mm2 = 800.0;
    double m_bus_voltage_v = 270.0;
    double m_max_current_a = 55.0;

    double m_cyl_viscous_n_s_per_mm = 3.0;
    double m_pump_viscous_nmm_s_per_rad = 2.0;
    double m_endstop_stiffness_n_per_mm = 5.0e4;
    double m_endstop_damping_n_s_per_mm = 80.0;

    ControlMode m_control_mode = ControlMode::PositionServo;
    double m_kp_pos_rpm_per_mm = 60.0;
    double m_kp_speed_v_per_rpm = 0.25;
    double m_ki_speed_v_per_rpm_s = 3.0;

    std::shared_ptr<MotionFunction> m_command_func;
    double m_constant_command = 150.0;

    double m_initial_pa_mpa = 1.5;
    double m_initial_pb_mpa = 1.5;
    double m_initial_vint = 0.0;
    double m_external_voltage_v = 0.0;
};

}  // namespace motion

#endif
