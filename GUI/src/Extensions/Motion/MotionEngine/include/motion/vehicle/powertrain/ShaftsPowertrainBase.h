#ifndef MOTION_SHAFTS_POWERTRAIN_H
#define MOTION_SHAFTS_POWERTRAIN_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/Powertrain.h"

#include "motion/physics/ShaftsGear.h"
#include "motion/physics/ShaftsGearbox.h"
#include "motion/physics/ShaftsGearboxAngled.h"
#include "motion/physics/ShaftsClutch.h"
#include "motion/physics/ShaftsPlanetary.h"
#include "motion/physics/ShaftsBody.h"
#include "motion/physics/ShaftsTorsionSpring.h"
#include "motion/physics/ShaftsTorqueConverter.h"
#include "motion/physics/ShaftsMotor.h"
#include "motion/physics/ShaftsTorque.h"
#include "motion/physics/ShaftsThermalEngine.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_动力总成
/// @{

// Forward reference
class MotionVehicle;

/// Template for a 动力总成 model using shaft elements.
/// This 动力总成 template includes a torque converter and a manumatic transmission.
class MOTION_VEHICLE_API MotionShaftsPowertrain : public MotionPowertrain {
  public:
    /// Construct a shafts-based 动力总成 model.
    MotionShaftsPowertrain(const std::string& name,
                       const MotionVector<>& dir_motor_block = MotionVector<>(1, 0, 0));

    virtual ~MotionShaftsPowertrain();

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "ShaftsPowertrain"; }

    /// 返回 current engine speed.
    virtual double GetMotorSpeed() const override { return m_crankshaft->GetPos_dt(); }

    /// 返回 current engine torque.
    virtual double GetMotorTorque() const override { return m_engine->GetTorqueReactionOn1(); }

    /// 返回 value of slippage in the torque converter.
    virtual double GetTorqueConverterSlippage() const override { return m_torqueconverter->GetSlippage(); }

    /// 返回 input torque to the torque converter.
    virtual double GetTorqueConverterInputTorque() const override { return -m_torqueconverter->GetTorqueReactionOnInput(); }

    /// 返回 output torque from the torque converter.
    virtual double GetTorqueConverterOutputTorque() const override { return m_torqueconverter->GetTorqueReactionOnOutput(); }

    /// 返回 torque converter output shaft speed.
    virtual double GetTorqueConverterOutputSpeed() const override { return m_shaft_ingear->GetPos_dt(); }

    /// 返回 output torque from the 动力总成.
    /// This is the torque that is passed to a vehicle system, thus providing the interface between the 动力总成 and
    /// vehicle co-simulation modules.
    virtual double GetOutputTorque() const override;

    /// Use this to define the gear shift latency, in seconds.
    void SetGearShiftLatency(double ml) { m_gear_shift_latency = ml; }

    /// Use this to get the gear shift latency, in seconds.
    double GetGearShiftLatency(double ml) { return m_gear_shift_latency; }

  protected:
    /// Inertias of the component MotionShaft objects.
    virtual double GetMotorBlockInertia() const = 0;
    virtual double GetCrankshaftInertia() const = 0;
    virtual double GetIngearShaftInertia() const = 0;
    virtual double GetPowershaftInertia() const = 0;

    /// Upshift and downshift rotation speeds (in RPM)
    virtual double GetUpshiftRPM() const = 0;
    virtual double GetDownshiftRPM() const = 0;

    /// Engine speed-torque map.
    virtual void SetEngineTorqueMap(std::shared_ptr<MotionFunction_Recorder>& map) = 0;
    /// Engine speed-torque braking effect because of losses.
    virtual void SetEngineLossesMap(std::shared_ptr<MotionFunction_Recorder>& map) = 0;

    /// 设置 capacity factor map.
    /// Specify the capacity factor as a function of the speed ratio.
    virtual void SetTorqueConverterCapacityFactorMap(std::shared_ptr<MotionFunction_Recorder>& map) = 0;
 
    /// 设置 torque ratio map.
    /// Specify torque ratio as a function of the speed ratio.
    virtual void SetTorqeConverterTorqueRatioMap(std::shared_ptr<MotionFunction_Recorder>& map) = 0;

  private:
    /// Initialize this 动力总成 system.
    /// This creates all the wrapped MotionShaft objects and their constraints, torques etc.
    /// and connects the 动力总成 to the vehicle.
    virtual void Initialize(std::shared_ptr<MotionChassis> chassis) override;

    /// Update the state of this 动力总成 system at the current time.
    /// The 动力总成 system is provided the current driver throttle input, a value in the range [0,1].
    virtual void Synchronize(double time,                            ///< [in] current time
                             const DriverInputs& driver_inputs,  ///< [in] current driver inputs
                             double shaft_speed                      ///< [in] driveshaft speed
                             ) override;

    /// Advance the state of this 动力总成 system by the specified time step.
    /// Since the state of a ShaftsPowertrain is advanced as part of the vehicle
    /// state, this function does nothing.
    virtual void Advance(double step) override {}

    /// Perform any action required on a gear shift (the new gear and gear ratio are available).
    virtual void OnGearShift() override;

    /// Perform any action required on placing the transmission in neutral.
    virtual void OnNeutralShift() override;

    std::shared_ptr<MotionShaftsBody> m_motorblock_to_body;
    std::shared_ptr<MotionShaft> m_motorblock;
    std::shared_ptr<MotionShaftsThermalEngine> m_engine;
    std::shared_ptr<MotionShaftsThermalEngine> m_engine_losses;
    std::shared_ptr<MotionShaft> m_crankshaft;
    std::shared_ptr<MotionShaftsTorqueConverter> m_torqueconverter;
    std::shared_ptr<MotionShaft> m_shaft_ingear;
    std::shared_ptr<MotionShaftsGearbox> m_gears;
    std::shared_ptr<MotionShaft> m_shaft;  ///< connection to 传动系统

    MotionVector<> m_dir_motor_block;

    double m_last_time_gearshift;
    double m_gear_shift_latency;
    double m_upshift_speed;
    double m_downshift_speed;
};

/// @} vehicle_动力总成

}  // end namespace vehicle
}  // end namespace motion

#endif
