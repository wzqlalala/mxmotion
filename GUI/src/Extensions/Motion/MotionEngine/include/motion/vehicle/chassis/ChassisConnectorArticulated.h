#ifndef MOTION_ASSIS_CONNECTOR_ARTICULATED_H
#define MOTION_ASSIS_CONNECTOR_ARTICULATED_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/chassis/ChassisConnectorArticulatedBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle
/// @{

/// Articulated 底盘 connector model constructed with data from file (JSON format).
class MOTION_VEHICLE_API ChassisConnectorArticulated : public MotionChassisConnectorArticulated {
  public:
    ChassisConnectorArticulated(const std::string& filename);
    ChassisConnectorArticulated(const rapidjson::Document& d);
    ~ChassisConnectorArticulated() {}

    ///  返回 maximum 转向 angle.  The 转向 input is scaled by this value to produce the angle applied to
    ///  the underlying rotational motor.
    virtual double GetMaxSteeringAngle() const override { return m_maxangle; }

  private:
    virtual void Create(const rapidjson::Document& d) override;

    double m_maxangle;
};

/// @} vehicle

}  // end namespace vehicle
}  // end namespace motion

#endif
