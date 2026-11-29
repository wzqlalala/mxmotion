#ifndef HMMWV_POWERTRAIN_H
#define HMMWV_POWERTRAIN_H

#include "motion/vehicle/Vehicle.h"
#include "motion/vehicle/powertrain/ShaftsPowertrainBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace hmmwv {

/// @addtogroup vehicle_模型s_hmmwv
/// @{

/// Shafts-based powertrain 模型 for the HMMWV vehicle.
class MOTION_MODELS_API HMMWV_Powertrain : public MotionShaftsPowertrain {
  public:
    HMMWV_Powertrain(const std::string& name);

    ~HMMWV_Powertrain() {}

    virtual void SetGearRatios(std::vector<double>& fwd, double& rev) override;

    virtual double GetMotorBlockInertia() const override { return m_motorblock_inertia; }
    virtual double GetCrankshaftInertia() const override { return m_crankshaft_inertia; }
    virtual double GetIngearShaftInertia() const override { return m_ingear_shaft_inertia; }
    virtual double GetPowershaftInertia() const override { return m_power_shaft_inertia; }

    virtual double GetUpshiftRPM() const override { return m_upshift_RPM; }
    virtual double GetDownshiftRPM() const override { return m_downshift_RPM; }

    virtual void SetEngineTorqueMap(std::shared_ptr<MotionFunction_Recorder>& map) override;
    virtual void SetEngineLossesMap(std::shared_ptr<MotionFunction_Recorder>& map) override;
    virtual void SetTorqueConverterCapacityFactorMap(std::shared_ptr<MotionFunction_Recorder>& map) override;
    virtual void SetTorqeConverterTorqueRatioMap(std::shared_ptr<MotionFunction_Recorder>& map) override;

  private:
    // Shaft inertias.
    static const double m_motorblock_inertia;
    static const double m_crankshaft_inertia;
    static const double m_ingear_shaft_inertia;
    static const double m_power_shaft_inertia;

    // Gear shifting characteristics
    static const double m_upshift_RPM;
    static const double m_downshift_RPM;
};

/// @} vehicle_模型s_hmmwv

}  // end namespace hmmwv
}  // end namespace vehicle
}  // end namespace motion

#endif
