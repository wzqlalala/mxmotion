#ifndef SEDAN_WHEEL_H
#define SEDAN_WHEEL_H

#include "motion/assets/TriangleMeshShape.h"

#include "motion/vehicle/SubsysDefs.h"
#include "motion/vehicle/VehicleModelData.h"
#include "motion/vehicle/wheeled_vehicle/Wheel.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace sedan {

/// @addtogroup vehicle_模型s_sedan
/// @{

/// Sedan wheel (can be used on any axle, left or right).
class MOTION_MODELS_API Sedan_Wheel : public MotionWheel {
  public:
    Sedan_Wheel(const std::string& name);
    ~Sedan_Wheel() {}

    virtual double GetWheelMass() const override { return m_mass; }
    virtual const MotionVector<>& GetWheelInertia() const override { return m_inertia; }
    virtual double GetRadius() const override { return m_radius; }
    virtual double GetWidth() const override { return m_width; }

  protected:
    static const double m_radius;
    static const double m_width;
    static const double m_mass;
    static const MotionVector<> m_inertia;
};

/// @} vehicle_模型s_sedan

}  // end namespace sedan
}  // end namespace vehicle
}  // end namespace motion

#endif
