#ifndef SHAFTS_POWERTRAIN_H
#define SHAFTS_POWERTRAIN_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/powertrain/ShaftsPowertrainBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_动力总成
/// @{

/// Shafts-based 动力总成 subsystem (specified through JSON file).
class MOTION_VEHICLE_API ShaftsPowertrain : public MotionShaftsPowertrain {
  public:
    ShaftsPowertrain(const std::string& filename);
    ShaftsPowertrain(const rapidjson::Document& d);
    ~ShaftsPowertrain() {}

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
    struct MapData {
        unsigned int m_n;
        std::vector<double> m_x;
        std::vector<double> m_y;
    };

    virtual void Create(const rapidjson::Document& d) override;

    void ReadMapData(const rapidjson::Value& a, MapData& map_data);
    void SetMapData(const MapData& map_data, double x_factor, double y_factor, std::shared_ptr<MotionFunction_Recorder>& map);

    double m_motorblock_inertia;
    double m_crankshaft_inertia;
    double m_ingear_shaft_inertia;
    double m_power_shaft_inertia;

    double m_rev_gear;
    std::vector<double> m_fwd_gear;

    double m_upshift_RPM;
    double m_downshift_RPM;

    MapData m_engine_torque;
    MapData m_engine_losses;
    MapData m_tc_capacity_factor;
    MapData m_tc_torque_ratio;
};

/// @} vehicle_动力总成

}  // end namespace vehicle
}  // end namespace motion

#endif
