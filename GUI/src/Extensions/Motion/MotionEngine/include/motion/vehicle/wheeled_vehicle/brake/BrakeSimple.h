#ifndef BRAKE_SIMPLE_H
#define BRAKE_SIMPLE_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/brake/BrakeSimpleBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_制动器
/// @{

/// Vehicle simple 制动器 model constructed with data from file (JSON format).
class MOTION_VEHICLE_API BrakeSimple : public MotionBrakeSimple {
  public:
    BrakeSimple(const std::string& filename);
    BrakeSimple(const rapidjson::Document& d);
    ~BrakeSimple() {}

    virtual double GetMaxBrakingTorque() override { return m_maxtorque; }

  private:
    virtual void Create(const rapidjson::Document& d) override;

    double m_maxtorque;
};

/// @} vehicle_wheeled_制动器

}  // end namespace vehicle
}  // end namespace motion

#endif
