#ifndef MOTION_ASSIS_CONNECTOR_HITCH_H
#define MOTION_ASSIS_CONNECTOR_HITCH_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/chassis/ChassisConnectorHitchBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle
/// @{

/// Hitch 底盘 connector model constructed with data from file (JSON format).
class MOTION_VEHICLE_API ChassisConnectorHitch : public MotionChassisConnectorHitch {
  public:
    ChassisConnectorHitch(const std::string& filename);
    ChassisConnectorHitch(const rapidjson::Document& d);
    ~ChassisConnectorHitch() {}

  private:
    virtual void Create(const rapidjson::Document& d) override;
};

/// @} vehicle

}  // end namespace vehicle
}  // end namespace motion

#endif
