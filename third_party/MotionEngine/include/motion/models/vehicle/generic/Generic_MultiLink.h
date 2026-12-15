#ifndef GENERIC_MULTILINK_H
#define GENERIC_MULTILINK_H

#include "motion/vehicle/wheeled_vehicle/suspension/MultiLinkBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace generic {

/// @addtogroup vehicle_模型s_generic
/// @{

/// Multi-link suspension for a generic vehicle.
class MOTION_MODELS_API Generic_MultiLink : public MotionMultiLink {
  public:
    Generic_MultiLink(const std::string& name);
    ~Generic_MultiLink();

    virtual double getCamberAngle() const override { return 0; }
    virtual double getToeAngle() const override { return 0; }

    virtual double getSpindleMass() const override { return m_spindleMass; }
    virtual double getUpperArmMass() const override { return m_upperArmMass; }
    virtual double getLateralMass() const override { return m_lateralMass; }
    virtual double getTrailingLinkMass() const override { return m_trailingLinkMass; }
    virtual double getUprightMass() const override { return m_uprightMass; }

    virtual double getSpindleRadius() const override { return m_spindleRadius; }
    virtual double getSpindleWidth() const override { return m_spindleWidth; }
    virtual double getUpperArmRadius() const override { return m_upperArmRadius; }
    virtual double getLateralRadius() const override { return m_lateralRadius; }
    virtual double getTrailingLinkRadius() const override { return m_trailingLinkRadius; }
    virtual double getUprightRadius() const override { return m_uprightRadius; }

    virtual const MotionVector<>& getSpindleInertia() const override { return m_spindleInertia; }
    virtual const MotionVector<>& getUpperArmInertia() const override { return m_upperArmInertia; }
    virtual const MotionVector<>& getLateralInertia() const override { return m_lateralInertia; }
    virtual const MotionVector<>& getTrailingLinkInertia() const override { return m_trailingLinkInertia; }
    virtual const MotionVector<>& getUprightInertia() const override { return m_uprightInertia; }

    virtual double getAxleInertia() const override { return m_axleInertia; }

    virtual double getSpringRestLength() const override { return m_springRestLength; }
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> getSpringForceFunctor() const override { return m_springForceCB; }
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> getShockForceFunctor() const override { return m_shockForceCB; }

  private:
    virtual const MotionVector<> getLocation(PointId which) override;
    virtual const MotionVector<> getDirection(DirectionId which) override;

    std::shared_ptr<MotionLinkTSDA::ForceFunctor> m_springForceCB;
    std::shared_ptr<MotionLinkTSDA::ForceFunctor> m_shockForceCB;

    static const double m_spindleMass;
    static const double m_upperArmMass;
    static const double m_lateralMass;
    static const double m_trailingLinkMass;
    static const double m_uprightMass;

    static const double m_spindleRadius;
    static const double m_spindleWidth;
    static const double m_upperArmRadius;
    static const double m_lateralRadius;
    static const double m_trailingLinkRadius;
    static const double m_uprightRadius;

    static const MotionVector<> m_spindleInertia;
    static const MotionVector<> m_upperArmInertia;
    static const MotionVector<> m_lateralInertia;
    static const MotionVector<> m_trailingLinkInertia;
    static const MotionVector<> m_uprightInertia;

    static const double m_axleInertia;

    static const double m_springCoefficient;
    static const double m_dampingCoefficient;
    static const double m_springRestLength;
};

/// @} vehicle_模型s_generic

}  // end namespace generic
}  // end namespace vehicle
}  // end namespace motion

#endif
