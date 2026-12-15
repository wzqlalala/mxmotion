#ifndef MAN10T_ROTARY_ARM2_H
#define MAN10T_ROTARY_ARM2_H

#include "motion/vehicle/wheeled_vehicle/steering/RotaryArmBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace man {

/// @addtogroup vehicle_模型s_man
/// @{

/// RotaryArm steering subsystem for the uaz vehicle.
class MOTION_MODELS_API MAN_10t_RotaryArm2 : public MotionRotaryArm {
  public:
    MAN_10t_RotaryArm2(const std::string& name);
    ~MAN_10t_RotaryArm2() {}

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

/// @} vehicle_模型s_man

}  // namespace man
}  // end namespace vehicle
}  // end namespace motion

#endif
