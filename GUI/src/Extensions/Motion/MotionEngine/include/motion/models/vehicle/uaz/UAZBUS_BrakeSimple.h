#ifndef UAZBUS_BRAKESIMPLE_H
#define UAZBUS_BRAKESIMPLE_H

#include "motion/vehicle/wheeled_vehicle/brake/BrakeSimpleBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace uaz {

/// @addtogroup vehicle_模型s_uaz
/// @{

/// Simple UAZBUS front brake subsystem (torque applied directly to the spindle joint).
class MOTION_MODELS_API UAZBUS_BrakeSimpleFront : public MotionBrakeSimple {
  public:
    UAZBUS_BrakeSimpleFront(const std::string& name);
    virtual ~UAZBUS_BrakeSimpleFront() {}

    virtual double GetMaxBrakingTorque() override { return m_maxtorque; }

  private:
    static const double m_maxtorque;
};

/// Simple UAZBUS rear brake subsystem (torque applied directly to the spindle joint).
class MOTION_MODELS_API UAZBUS_BrakeSimpleRear : public MotionBrakeSimple {
  public:
    UAZBUS_BrakeSimpleRear(const std::string& name);
    virtual ~UAZBUS_BrakeSimpleRear() {}

    virtual double GetMaxBrakingTorque() override { return m_maxtorque; }

  private:
    static const double m_maxtorque;
};

/// @} vehicle_模型s_uaz

}  // end namespace uaz
}  // end namespace vehicle
}  // end namespace motion

#endif
