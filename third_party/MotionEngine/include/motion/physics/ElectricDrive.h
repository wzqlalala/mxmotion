#ifndef MOTION_ELECTRIC_DRIVE_H
#define MOTION_ELECTRIC_DRIVE_H

#include "motion/physics/PhysicsItem.h"
#include "motion/physics/ElectricMotor.h"
#include "motion/physics/IntegratedActuators.h"
#include "motion/functions/Function.h"
#include "motion/solver/VariablesGenericDiagonalMass.h"
#include "motion/solver/KblockGeneric.h"

#include <map>
#include <memory>
#include <vector>

namespace motion {

/// Monolithic DC power bus & PWM servo inverter network coupling PowerSupply (DC bus capacitor + source
/// internal resistance + regenerative braking chopper) <-> Inverter <-> (MotionElectricMotor | EMA | EHA).
class MotionApi MotionElectricDriveNetwork : public MotionPhysicsItem {
  public:
    enum class InverterMode {
        DutyCommand = 0,        ///< Normalized modulation command u(t) in [-1, 1] -> V_out = u * V_bus
        CurrentClosedLoop = 1,  ///< Phase/armature current tracking I_ref(t) [A]
        SpeedClosedLoop = 2,    ///< Shaft/actuator speed tracking ([rpm] for motor/EHA, [mm/s] for EMA)
        PositionClosedLoop = 3  ///< Position tracking ([deg] for motor, [mm] for EMA/EHA)
    };

    MotionElectricDriveNetwork();
    MotionElectricDriveNetwork(const MotionElectricDriveNetwork& other);
    ~MotionElectricDriveNetwork() override;

    MotionElectricDriveNetwork* Clone() const override;

    /// Add a DC bus power supply with open-circuit voltage [V], internal resistance [Ohm],
    /// bus filter capacitance [F], current limit [A], and optional regenerative braking chopper.
    void AddPowerSupply(int supply_id,
                        double nominal_voltage_v,
                        std::shared_ptr<MotionFunction> voltage_func,
                        double internal_resistance_ohm,
                        double capacitance_f,
                        double max_current_a,
                        double brake_chopper_voltage_v = 0.0,
                        double brake_resistance_ohm = 10.0);

    bool HasPowerSupply(int supply_id) const { return m_supply_index.count(supply_id) != 0; }

    /// Add a PWM servo inverter fed by supply_id (-1 for ideal standalone nominal_dc_voltage_v).
    void AddInverter(int inverter_id,
                     int supply_id,
                     double nominal_dc_voltage_v,
                     InverterMode mode,
                     double efficiency,
                     double max_current_a,
                     double kp_pos,
                     double kp_speed,
                     double ki_speed,
                     double kp_current,
                     double constant_cmd,
                     std::shared_ptr<MotionFunction> cmd_func = nullptr);

    bool HasInverter(int inverter_id) const { return m_inverter_index.count(inverter_id) != 0; }

    /// Bind an inverter output to a rotary electric motor, linear EMA, or linear EHA.
    /// Automatically switches the target actuator into ExternalInverter mode.
    void BindElectricMotor(int inverter_id, const std::shared_ptr<MotionElectricMotor>& motor);
    void BindEma(int inverter_id, const std::shared_ptr<MotionElectroMechanicalActuator>& ema);
    void BindEha(int inverter_id, const std::shared_ptr<MotionElectroHydraulicActuator>& eha);

    void Finalize();

    // -------------------------------------------------------------------------
    // Runtime Telemetry Queries
    // -------------------------------------------------------------------------
    double GetSupplyBusVoltageV(int supply_id) const;
    double GetSupplySourceCurrentA(int supply_id) const;
    double GetSupplyLoadCurrentA(int supply_id) const;
    double GetSupplyChopperCurrentA(int supply_id) const;
    double GetSupplyOutputPowerW(int supply_id) const;
    double GetSupplyStoredEnergyJ(int supply_id) const;

    double GetInverterBusVoltageV(int inverter_id) const;
    double GetInverterOutputVoltageV(int inverter_id) const;
    double GetInverterPhaseCurrentA(int inverter_id) const;
    double GetInverterDcCurrentA(int inverter_id) const;
    double GetInverterModulationIndex(int inverter_id) const;
    double GetInverterOutputPowerW(int inverter_id) const;
    double GetInverterLossW(int inverter_id) const;
    double GetInverterCommand(int inverter_id) const;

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
    enum class TargetKind {
        None = 0,
        Motor = 1,
        Ema = 2,
        Eha = 3
    };

    struct SupplyDef {
        int id = -1;
        double nominal_voltage_v = 48.0;
        std::shared_ptr<MotionFunction> voltage_func;
        double resistance_ohm = 0.05;
        double capacitance_f = 0.0047;
        double max_current_a = 120.0;
        double chopper_voltage_v = 0.0;
        double chopper_resistance_ohm = 8.0;

        int state_idx = -1;
        double last_vbus_v = 48.0;
        double last_isrc_a = 0.0;
        double last_iload_a = 0.0;
        double last_ichop_a = 0.0;
    };

    struct InverterDef {
        int id = -1;
        int supply_idx = -1;
        double nominal_dc_v = 48.0;
        InverterMode mode = InverterMode::SpeedClosedLoop;
        double efficiency = 0.96;
        double max_current_a = 60.0;
        double kp_pos = 8.0;
        double kp_speed = 0.30;
        double ki_speed = 2.5;
        double kp_current = 5.0;
        double constant_cmd = 0.0;
        std::shared_ptr<MotionFunction> cmd_func;

        TargetKind target_kind = TargetKind::None;
        std::shared_ptr<MotionElectricMotor> motor;
        std::shared_ptr<MotionElectroMechanicalActuator> ema;
        std::shared_ptr<MotionElectroHydraulicActuator> eha;

        int int_state_idx = -1;
        int ext_krm_col = -1; // Column in m_krm for target's driven ODE state (ia for Motor/EMA, omega_p for EHA)
        int ext_rhs_idx = -1; // Index in m_external_rhs

        double initial_int_state = 0.0;
        double last_vbus_v = 48.0;
        double last_vout_v = 0.0;
        double last_iphase_a = 0.0;
        double last_idc_a = 0.0;
        double last_mod = 0.0;
        double last_cmd = 0.0;
    };

    struct ExternalVarBlock {
        MotionPhysicsItem* owner_item = nullptr;
        MotionVariablesGenericDiagonalMass* vars = nullptr;
        int krm_base_col = -1;
        int ndof = 0;
    };

    void EvaluateNetwork(double time, const MotionStateDelta* full_v);

    std::vector<SupplyDef> m_supplies;
    std::map<int, int> m_supply_index;
    std::vector<InverterDef> m_inverters;
    std::map<int, int> m_inverter_index;

    bool m_finalized = false;
    int m_num_internal_states = 0;
    int m_total_krm_dofs = 0;

    MotionVariablesGenericDiagonalMass* m_variables = nullptr;
    std::vector<ExternalVarBlock> m_external_vars;
    MotionKblockGeneric* m_krm = nullptr;

    MotionVectorDynamic<> m_states;
    MotionVectorDynamic<> m_states_dt;
    bool m_has_scattered_acc = false;
    MotionVectorDynamic<> m_internal_rhs;
    MotionVectorDynamic<> m_external_rhs;
    Eigen::MatrixXd m_krm_R;
};

}  // namespace motion

#endif
