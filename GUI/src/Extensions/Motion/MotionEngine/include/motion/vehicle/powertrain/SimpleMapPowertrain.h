#ifndef SIMPLEMAP_POWERTRAIN_H
#define SIMPLEMAP_POWERTRAIN_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/powertrain/SimpleMapPowertrainBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_动力总成
/// @{

/// Simple speed-torque engine map 动力总成 subsystem (specified through JSON file).
class MOTION_VEHICLE_API SimpleMapPowertrain : public MotionSimpleMapPowertrain {
  public:
    SimpleMapPowertrain(const std::string& filename);
    SimpleMapPowertrain(const rapidjson::Document& d);
    ~SimpleMapPowertrain() {}

    /// Specify maximum engine speed.
    virtual double GetMaxEngineSpeed() override { return m_max_engine_speed; }

    /// 设置 transmission gear ratios (one or more forward gear ratios and a single reverse gear ratio).
    virtual void SetGearRatios(std::vector<double>& fwd, double& rev) override;

    /// 设置 ideal shift points for automatic gear shifting.
    /// For each forward gear, specify a pair (min, max) with the minimum and
    /// maximum engine speed for shifting (down and up, respectively).
    virtual void SetShiftPoints(
        std::vector<std::pair<double, double>>& shift_bands  ///< [out] down-shift/up-shift points
        ) override;

    /// 设置 Maps for engine characteristics
    virtual void SetEngineTorqueMaps(MotionFunction_Recorder& map0,  ///< [out] engine map at zero throttle
                                     MotionFunction_Recorder& mapF   ///< [out] engine map at full throttle
                                     ) override;

  private:
    struct MapData {
        unsigned int m_n;
        std::vector<double> m_x;
        std::vector<double> m_y;
    };

    virtual void Create(const rapidjson::Document& d) override;

    void ReadMapData(const rapidjson::Value& a, MapData& map_data);
    void SetMapData(const MapData& map_data, std::shared_ptr<MotionFunction_Recorder>& map);

    double m_max_engine_speed;

    double m_rev_gear;
    std::vector<double> m_fwd_gear;

    MapData m_engine_map_full;
    MapData m_engine_map_zero;
    MapData m_shift_bands;
};

/// @} vehicle_动力总成

}  // end namespace vehicle
}  // end namespace motion

#endif
