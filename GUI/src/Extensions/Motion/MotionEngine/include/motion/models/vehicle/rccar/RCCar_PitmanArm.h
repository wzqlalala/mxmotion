#ifndef RCCAR_PITMAN_ARM_H
#define RCCAR_PITMAN_ARM_H

#include "motion/vehicle/wheeled_vehicle/steering/PitmanArmBase.h"

#include "motion/models/ApiModels.h"

using namespace motion::vehicle;
using namespace motion;

namespace motion {
namespace vehicle {
namespace rccar {

/// @addtogroup vehicle_模型s_rccar
/// @{

/// Pitman-arm steering subsystem for the RCCar vehicle.
class MOTION_MODELS_API RCCar_PitmanArm : public motion::vehicle::MotionPitmanArm {
  public:
    RCCar_PitmanArm(const std::string& name);
    ~RCCar_PitmanArm() {}

    virtual double getSteeringLinkMass() const override { return m_steeringLinkMass; }
    virtual double getPitmanArmMass() const override { return m_pitmanArmMass; }

    virtual double getSteeringLinkRadius() const override { return m_steeringLinkRadius; }
    virtual double getPitmanArmRadius() const override { return m_pitmanArmRadius; }

    virtual const MotionVector<>& getSteeringLinkInertiaMoments() const override { return m_steeringLinkInertiaMoments; }
    virtual const MotionVector<>& getSteeringLinkInertiaProducts() const override { return m_steeringLinkInertiaProducts; }
    virtual const MotionVector<>& getPitmanArmInertiaMoments() const override { return m_pitmanArmInertiaMoments; }
    virtual const MotionVector<>& getPitmanArmInertiaProducts() const override { return m_pitmanArmInertiaProducts; }

    virtual double getMaxAngle() const override { return m_maxAngle; }

    virtual const MotionVector<> getLocation(PointId which) override;
    virtual const MotionVector<> getDirection(DirectionId which) override;

  private:
    static const double m_steeringLinkMass;
    static const double m_pitmanArmMass;

    static const double m_steeringLinkRadius;
    static const double m_pitmanArmRadius;

    static const double m_maxAngle;

    static const MotionVector<> m_steeringLinkInertiaMoments;
    static const MotionVector<> m_steeringLinkInertiaProducts;
    static const MotionVector<> m_pitmanArmInertiaMoments;
    static const MotionVector<> m_pitmanArmInertiaProducts;
};

/// @} vehicle_模型s_rccar

}  // end namespace rccar
}  // namespace vehicle
}  // namespace motion

#endif
