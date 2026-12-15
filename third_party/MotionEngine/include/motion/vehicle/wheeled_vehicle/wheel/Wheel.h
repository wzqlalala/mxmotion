#ifndef WHEEL_H
#define WHEEL_H

#include "motion/assets/TriangleMeshShape.h"

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/SubsysDefs.h"
#include "motion/vehicle/wheeled_vehicle/Wheel.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_wheel
/// @{

/// Vehicle wheel constructed with data from file (JSON format).
class MOTION_VEHICLE_API Wheel : public MotionWheel {
  public:
    Wheel(const std::string& filename);
    Wheel(const rapidjson::Document& d);
    ~Wheel() {}

    virtual double GetWheelMass() const override { return m_mass; }
    virtual const MotionVector<>& GetWheelInertia() const override { return m_inertia; }
    virtual double GetRadius() const override { return m_radius; }
    virtual double GetWidth() const override { return m_width; }

    void SetRadius(double rad) { m_radius = rad; }
    void SetWidth(double width) { m_width = width; }

  private:
    virtual void Create(const rapidjson::Document& d) override;

    double m_mass;
    MotionVector<> m_inertia;

    double m_radius;
    double m_width;
};

/// @} vehicle_wheeled_wheel

}  // end namespace vehicle
}  // end namespace motion

#endif
