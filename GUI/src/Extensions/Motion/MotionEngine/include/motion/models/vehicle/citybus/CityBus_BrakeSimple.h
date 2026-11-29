#ifndef CITYBUS_BRAKESIMPLE_H
#define CITYBUS_BRAKESIMPLE_H

#include "motion/vehicle/wheeled_vehicle/brake/BrakeSimpleBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace citybus {

/// @addtogroup vehicle_模型s_citybus
/// @{

/// Simple CityBus brake subsystem (torque applied directly to the spindle joint).
class MOTION_MODELS_API CityBus_BrakeSimple : public MotionBrakeSimple {
  public:
    CityBus_BrakeSimple(const std::string& name);
    virtual ~CityBus_BrakeSimple() {}

    virtual double GetMaxBrakingTorque() override { return m_maxtorque; }

  private:
    static const double m_maxtorque;
};

/// @} vehicle_模型s_citybus

}  // end namespace citybus
}  // end namespace vehicle
}  // end namespace motion

#endif
