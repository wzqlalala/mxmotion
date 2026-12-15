#ifndef SIMPLE_DRIVELINE_XWD_H
#define SIMPLE_DRIVELINE_XWD_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/driveline/SimpleDrivelineXWDBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_传动系统
/// @{

/// Simple 传动系统 model template using data from file (JSON format).
class MOTION_VEHICLE_API SimpleDrivelineXWD : public MotionSimpleDrivelineXWD {
  public:
    SimpleDrivelineXWD(const std::string& filename);
    SimpleDrivelineXWD(const rapidjson::Document& d);
    ~SimpleDrivelineXWD() {}

    virtual double GetDifferentialMaxBias() const override { return m_diff_bias; }

  private:
    virtual void Create(const rapidjson::Document& d) override;

    double m_diff_bias;
};

/// @} vehicle_wheeled_传动系统

}  // end namespace vehicle
}  // end namespace motion

#endif
