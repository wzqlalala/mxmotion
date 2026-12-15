#ifndef HMMWV_PITMAN_ARM_SHAFTS_H
#define HMMWV_PITMAN_ARM_SHAFTS_H

#include "motion/vehicle/wheeled_vehicle/steering/PitmanArmShafts.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace hmmwv {

/// @addtogroup vehicle_模型s_hmmwv
/// @{

/// Pitman-arm with compliant column steering subsystem for the HMMWV vehicle.
class MOTION_MODELS_API HMMWV_PitmanArmShafts : public MotionPitmanArmShafts {
  public:
    HMMWV_PitmanArmShafts(const std::string& name, bool rigid_connection);
    ~HMMWV_PitmanArmShafts() {}

    virtual double getSteeringLinkMass() const override { return m_steeringLinkMass; }
    virtual double getPitmanArmMass() const override { return m_pitmanArmMass; }

    virtual double getSteeringLinkRadius() const override { return m_steeringLinkRadius; }
    virtual double getPitmanArmRadius() const override { return m_pitmanArmRadius; }

    virtual const MotionVector<>& getSteeringLinkInertiaMoments() const override { return m_steeringLinkInertiaMoments; }
    virtual const MotionVector<>& getSteeringLinkInertiaProducts() const override { return m_steeringLinkInertiaProducts; }
    virtual const MotionVector<>& getPitmanArmInertiaMoments() const override { return m_pitmanArmInertiaMoments; }
    virtual const MotionVector<>& getPitmanArmInertiaProducts() const override { return m_pitmanArmInertiaProducts; }

    virtual double getMaxAngle() const override { return m_maxAngle; }
    virtual double getGearRatio() const override { return m_gearRatio; }
    virtual double getSteeringCompliance() const override { return m_steeringCompliance; }
    virtual double getSteeringColumnInertia() const override { return m_columnInertia; }

    virtual const MotionVector<> getLocation(PointId which) override;
    virtual const MotionVector<> getDirection(DirectionId which) override;

  private:
    static const double m_steeringLinkMass;
    static const double m_pitmanArmMass;

    static const double m_steeringLinkRadius;
    static const double m_pitmanArmRadius;

    static const double m_maxAngle;
    static const double m_gearRatio;
    static const double m_steeringCompliance;
    static const double m_columnInertia;

    static const MotionVector<> m_steeringLinkInertiaMoments;
    static const MotionVector<> m_steeringLinkInertiaProducts;
    static const MotionVector<> m_pitmanArmInertiaMoments;
    static const MotionVector<> m_pitmanArmInertiaProducts;
};

/// @} vehicle_模型s_hmmwv

}  // end namespace hmmwv
}  // end namespace vehicle
}  // end namespace motion

#endif
