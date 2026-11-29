#ifndef BRAKE_SHAFTS_H
#define BRAKE_SHAFTS_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/brake/BrakeShaftsBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_制动器
/// @{

/// Wheeled vehicle shafts-based 制动器 model constructed with data from file (JSON format).
class MOTION_VEHICLE_API BrakeShafts : public MotionBrakeShafts {
  public:
    BrakeShafts(const std::string& filename);
    BrakeShafts(const rapidjson::Document& d);
    ~BrakeShafts() {}

    virtual double GetShaftInertia() override { return m_shaft_inertia; }
    virtual double GetMaxBrakingTorque() override { return m_maxtorque; }

  private:
    virtual void Create(const rapidjson::Document& d) override;

    double m_shaft_inertia;
    double m_maxtorque;
};

/// @} vehicle_wheeled_制动器

}  // end namespace vehicle
}  // end namespace motion

#endif
