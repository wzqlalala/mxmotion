#ifndef KRAZ_TRACTOR_STEERING_H
#define KRAZ_TRACTOR_STEERING_H

#include "motion/vehicle/wheeled_vehicle/steering/RotaryArmBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace kraz {

/// @addtogroup vehicle_模型s_kraz
/// @{

/// RotaryArm steering subsystem for the Kraz tractor.
class MOTION_MODELS_API Kraz_tractor_Steering : public MotionRotaryArm {
  public:
    Kraz_tractor_Steering(const std::string& name);
    ~Kraz_tractor_Steering() {}

    virtual double getPitmanArmMass() const override { return m_pitmanArmMass; }

    virtual double getPitmanArmRadius() const override { return m_pitmanArmRadius; }

    virtual const MotionVector<>& getPitmanArmInertiaMoments() const override { return m_pitmanArmInertiaMoments; }
    virtual const MotionVector<>& getPitmanArmInertiaProducts() const override { return m_pitmanArmInertiaProducts; }

    virtual double getMaxAngle() const override { return m_maxAngle; }

    virtual const motion::MotionVector<> getLocation(PointId which) override;
    virtual const motion::MotionVector<> getDirection(DirectionId which) override;

  private:
    static const double m_pitmanArmMass;

    static const double m_pitmanArmRadius;

    static const double m_maxAngle;

    static const MotionVector<> m_pitmanArmInertiaMoments;
    static const MotionVector<> m_pitmanArmInertiaProducts;
};

/// @} vehicle_模型s_kraz

}  // end namespace kraz
}  // end namespace vehicle
}  // end namespace motion

#endif
