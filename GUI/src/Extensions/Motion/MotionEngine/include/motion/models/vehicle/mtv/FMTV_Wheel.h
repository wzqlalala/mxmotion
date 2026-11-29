#ifndef FMTV_WHEEL_H
#define FMTV_WHEEL_H

#include "motion/assets/TriangleMeshShape.h"

#include "motion/vehicle/SubsysDefs.h"
#include "motion/vehicle/VehicleModelData.h"
#include "motion/vehicle/wheeled_vehicle/Wheel.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace fmtv {

/// @addtogroup vehicle_模型s_fmtv
/// @{

/// FMTV wheel (can be used on any axle, left or right).
class MOTION_MODELS_API FMTV_Wheel : public MotionWheel {
  public:
    FMTV_Wheel(const std::string& name);
    ~FMTV_Wheel() {}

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

/// @} vehicle_模型s_fmtv

}  // namespace fmtv
}  // end namespace vehicle
}  // end namespace motion

#endif
