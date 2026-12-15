#ifndef GENERIC_WHEEL_H
#define GENERIC_WHEEL_H

#include "motion/core/Global.h"
#include "motion/assets/CylinderShape.h"
#include "motion/assets/Texture.h"

#include "motion/vehicle/VehicleModelData.h"
#include "motion/vehicle/SubsysDefs.h"
#include "motion/vehicle/wheeled_vehicle/Wheel.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace generic {

/// @addtogroup vehicle_模型s_generic
/// @{

/// Wheel subsystem for the generic vehicle.
class MOTION_MODELS_API Generic_Wheel : public MotionWheel {
  public:
    Generic_Wheel(const std::string& name);
    ~Generic_Wheel() {}

    virtual double GetWheelMass() const override { return m_mass; }
    virtual const MotionVector<>& GetWheelInertia() const override { return m_inertia; }

    virtual double GetRadius() const override { return m_radius; }
    virtual double GetWidth() const override { return m_width; }

  private:
    static const double m_mass;
    static const MotionVector<> m_inertia;
    static const double m_radius;
    static const double m_width;
};

/// @} vehicle_模型s_generic

}  // end namespace generic
}  // end namespace vehicle
}  // end namespace motion

#endif
