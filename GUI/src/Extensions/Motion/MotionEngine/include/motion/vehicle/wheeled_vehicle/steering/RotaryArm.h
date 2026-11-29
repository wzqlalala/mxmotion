#ifndef ROTARY_ARM_H
#define ROTARY_ARM_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/steering/RotaryArmBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_转向
/// @{

/// RotaryArm-pinion 转向 model constructed with data from file (JSON format).
class MOTION_VEHICLE_API RotaryArm : public MotionRotaryArm {
  public:
    RotaryArm(const std::string& filename);
    RotaryArm(const rapidjson::Document& d);
    ~RotaryArm() {}

    virtual double getPitmanArmMass() const override { return m_pitmanArmMass; }

    virtual double getPitmanArmRadius() const override { return m_pitmanArmRadius; }

    virtual const MotionVector<>& getPitmanArmInertiaMoments() const override { return m_pitmanArmInertiaMoments; }
    virtual const MotionVector<>& getPitmanArmInertiaProducts() const override { return m_pitmanArmInertiaProducts; }

    virtual const MotionVector<> getLocation(PointId which) override { return m_points[which]; }
    virtual const MotionVector<> getDirection(DirectionId which) override { return m_dirs[which]; }

    virtual double getMaxAngle() const override { return m_maxAngle; }

  private:
    virtual void Create(const rapidjson::Document& d) override;

    double m_pitmanArmMass;

    double m_pitmanArmRadius;

    double m_maxAngle;

    MotionVector<> m_pitmanArmInertiaMoments;
    MotionVector<> m_pitmanArmInertiaProducts;

    MotionVector<> m_points[NUM_POINTS];
    MotionVector<> m_dirs[NUM_DIRS];
};

/// @} vehicle_wheeled_转向

}  // end namespace vehicle
}  // end namespace motion

#endif
