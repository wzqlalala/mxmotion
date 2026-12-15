#ifndef UAZBUS_ROTARY_ARM_H
#define UAZBUS_ROTARY_ARM_H

#include "motion/vehicle/wheeled_vehicle/steering/RotaryArmBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace uaz {

/// @addtogroup vehicle_模型s_uaz
/// @{

/// RotaryArm steering subsystem for the uaz vehicle.
class MOTION_MODELS_API UAZBUS_RotaryArm : public MotionRotaryArm {
  public:
    UAZBUS_RotaryArm(const std::string& name);
    ~UAZBUS_RotaryArm() {}

    virtual double getPitmanArmMass() const override { return m_pitmanArmMass; }

    virtual double getPitmanArmRadius() const override { return m_pitmanArmRadius; }

    virtual const MotionVector<>& getPitmanArmInertiaMoments() const override { return m_pitmanArmInertiaMoments; }
    virtual const MotionVector<>& getPitmanArmInertiaProducts() const override { return m_pitmanArmInertiaProducts; }

    virtual double getMaxAngle() const override { return m_maxAngle; }

    virtual const MotionVector<> getLocation(PointId which) override;
    virtual const MotionVector<> getDirection(DirectionId which) override;

  private:
    static const double m_pitmanArmMass;

    static const double m_pitmanArmRadius;

    static const double m_maxAngle;

    static const MotionVector<> m_pitmanArmInertiaMoments;
    static const MotionVector<> m_pitmanArmInertiaProducts;
};

/// @} vehicle_模型s_uaz

}  // end namespace uaz
}  // end namespace vehicle
}  // end namespace motion

#endif
