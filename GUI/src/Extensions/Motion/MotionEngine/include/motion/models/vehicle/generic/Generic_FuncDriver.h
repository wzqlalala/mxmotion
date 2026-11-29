#ifndef GENERIC_FUNCDRIVER_H
#define GENERIC_FUNCDRIVER_H

#include "motion/vehicle/Driver.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace generic {

/// @addtogroup vehicle_模型s_generic
/// @{

/// Open-loop driver 模型 for use with a generic vehicle.
class Generic_FuncDriver : public MotionDriver {
  public:
    Generic_FuncDriver(MotionVehicle& vehicle) : MotionDriver(vehicle) {}
    ~Generic_FuncDriver() {}

    virtual void Synchronize(double time) override {
        if (time < 0.5)
            m_throttle = 0;
        else if (time < 1.5)
            m_throttle = 0.4 * (time - 0.5);
        else
            m_throttle = 0.4;

        if (time < 4)
            m_steering = 0;
        else if (time < 6)
            m_steering = 0.25 * (time - 4);
        else if (time < 10)
            m_steering = -0.25 * (time - 6) + 0.5;
        else
            m_steering = -0.5;
    }
};

/// @} vehicle_模型s_generic

}  // end namespace generic
}  // end namespace vehicle
}  // end namespace motion

#endif
