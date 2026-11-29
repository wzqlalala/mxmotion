#ifndef SIMPLE_DRIVELINE_H
#define SIMPLE_DRIVELINE_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/driveline/SimpleDrivelineBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_传动系统
/// @{

/// Simple 传动系统 model template using data from file (JSON format).
class MOTION_VEHICLE_API SimpleDriveline : public MotionSimpleDriveline {
  public:
    SimpleDriveline(const std::string& filename);
    SimpleDriveline(const rapidjson::Document& d);
    ~SimpleDriveline() {}

    virtual double GetFrontTorqueFraction() const override { return m_front_torque_frac; }
    virtual double GetFrontDifferentialMaxBias() const override { return m_front_diff_bias; }
    virtual double GetRearDifferentialMaxBias() const override { return m_rear_diff_bias; }

  private:
    virtual void Create(const rapidjson::Document& d) override;

    double m_front_torque_frac;
    double m_front_diff_bias;
    double m_rear_diff_bias;
};

/// @} vehicle_wheeled_传动系统

}  // end namespace vehicle
}  // end namespace motion

#endif
