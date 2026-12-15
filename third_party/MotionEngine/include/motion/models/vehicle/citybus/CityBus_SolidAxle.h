#ifndef CITYBUS_SOLIDAXLE_H
#define CITYBUS_SOLIDAXLE_H

#include "motion/vehicle/wheeled_vehicle/suspension/SolidAxleBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace citybus {

/// @addtogroup vehicle_模型s_citybus
/// @{

/// Solid-axle suspension subsystem for the city bus vehicle.
class MOTION_MODELS_API CityBus_SolidAxleFront : public MotionSolidAxle {
  public:
    CityBus_SolidAxleFront(const std::string& name);
    ~CityBus_SolidAxleFront();

    virtual double getAxleTubeMass() const override { return m_axleTubeMass; }
    virtual double getSpindleMass() const override { return m_spindleMass; }
    virtual double getULMass() const override { return m_ULMass; }
    virtual double getLLMass() const override { return m_LLMass; }
    virtual double getKnuckleMass() const override { return m_knuckleMass; }
    virtual double getTierodMass() const override { return m_tierodMass; }
    virtual double getDraglinkMass() const override { return m_draglinkMass; }
    virtual double getBellCrankMass() const override { return m_bellCrankMass; }

    virtual double getAxleTubeRadius() const override { return m_axleTubeRadius; }
    virtual double getSpindleRadius() const override { return m_spindleRadius; }
    virtual double getSpindleWidth() const override { return m_spindleWidth; }
    virtual double getULRadius() const override { return m_ULRadius; }
    virtual double getLLRadius() const override { return m_LLRadius; }
    virtual double getKnuckleRadius() const override { return m_knuckleRadius; }
    virtual double getTierodRadius() const override { return m_tierodRadius; }
    virtual double getDraglinkRadius() const override { return m_draglinkRadius; }
    virtual double getBellCrankRadius() const override { return m_bellCrankRadius; }

    virtual const MotionVector<>& getAxleTubeInertia() const override { return m_axleTubeInertia; }
    virtual const MotionVector<>& getSpindleInertia() const override { return m_spindleInertia; }
    virtual const MotionVector<>& getULInertia() const override { return m_ULInertia; }
    virtual const MotionVector<>& getLLInertia() const override { return m_LLInertia; }
    virtual const MotionVector<>& getKnuckleInertia() const override { return m_knuckleInertia; }
    virtual const MotionVector<>& getTierodInertia() const override { return m_tierodInertia; }
    virtual const MotionVector<>& getDraglinkInertia() const override { return m_draglinkInertia; }
    virtual const MotionVector<>& getBellCrankInertia() const override { return m_bellCrankInertia; }

    virtual double getAxleInertia() const override { return m_axleInertia; }

    virtual double getSpringRestLength() const override { return m_springRestLength; }
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> getSpringForceFunctor() const override { return m_springForceCB; }
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> getShockForceFunctor() const override { return m_shockForceCB; }

    virtual const MotionVector<> getAxleTubeCOM() const override { return m_axleTubeCOM; }

  private:
    virtual const MotionVector<> getLocation(PointId which) override;

    std::shared_ptr<MotionLinkTSDA::ForceFunctor> m_springForceCB;
    std::shared_ptr<MotionLinkTSDA::ForceFunctor> m_shockForceCB;

    static const double m_axleTubeMass;
    static const double m_spindleMass;
    static const double m_ULMass;
    static const double m_LLMass;
    static const double m_knuckleMass;
    static const double m_tierodMass;
    static const double m_draglinkMass;
    static const double m_bellCrankMass;

    static const double m_axleTubeRadius;
    static const double m_spindleRadius;
    static const double m_spindleWidth;
    static const double m_ULRadius;
    static const double m_LLRadius;
    static const double m_knuckleRadius;
    static const double m_tierodRadius;
    static const double m_draglinkRadius;
    static const double m_bellCrankRadius;

    static const MotionVector<> m_axleTubeCOM;

    static const MotionVector<> m_axleTubeInertia;
    static const MotionVector<> m_spindleInertia;
    static const MotionVector<> m_ULInertia;
    static const MotionVector<> m_LLInertia;
    static const MotionVector<> m_knuckleInertia;
    static const MotionVector<> m_tierodInertia;
    static const MotionVector<> m_draglinkInertia;
    static const MotionVector<> m_bellCrankInertia;

    static const double m_axleInertia;

    static const double m_springCoefficient;
    static const double m_dampingCoefficient;
    static const double m_springRestLength;
};

/// Solid-axle rear suspension subsystem for the city bus vehicle.
class MOTION_MODELS_API CityBus_SolidAxleRear : public MotionSolidAxle {
  public:
    CityBus_SolidAxleRear(const std::string& name);
    ~CityBus_SolidAxleRear();

    virtual double getAxleTubeMass() const override { return m_axleTubeMass; }
    virtual double getSpindleMass() const override { return m_spindleMass; }
    virtual double getULMass() const override { return m_ULMass; }
    virtual double getLLMass() const override { return m_LLMass; }
    virtual double getKnuckleMass() const override { return m_knuckleMass; }
    virtual double getTierodMass() const override { return m_tierodMass; }
    virtual double getDraglinkMass() const override { return m_draglinkMass; }
    virtual double getBellCrankMass() const override { return m_bellCrankMass; }

    virtual double getAxleTubeRadius() const override { return m_axleTubeRadius; }
    virtual double getSpindleRadius() const override { return m_spindleRadius; }
    virtual double getSpindleWidth() const override { return m_spindleWidth; }
    virtual double getULRadius() const override { return m_ULRadius; }
    virtual double getLLRadius() const override { return m_LLRadius; }
    virtual double getKnuckleRadius() const override { return m_knuckleRadius; }
    virtual double getTierodRadius() const override { return m_tierodRadius; }
    virtual double getDraglinkRadius() const override { return m_draglinkRadius; }
    virtual double getBellCrankRadius() const override { return m_bellCrankRadius; }

    virtual const MotionVector<>& getAxleTubeInertia() const override { return m_axleTubeInertia; }
    virtual const MotionVector<>& getSpindleInertia() const override { return m_spindleInertia; }
    virtual const MotionVector<>& getULInertia() const override { return m_ULInertia; }
    virtual const MotionVector<>& getLLInertia() const override { return m_LLInertia; }
    virtual const MotionVector<>& getKnuckleInertia() const override { return m_knuckleInertia; }
    virtual const MotionVector<>& getTierodInertia() const override { return m_tierodInertia; }
    virtual const MotionVector<>& getDraglinkInertia() const override { return m_draglinkInertia; }
    virtual const MotionVector<>& getBellCrankInertia() const override { return m_bellCrankInertia; }

    virtual double getAxleInertia() const override { return m_axleInertia; }

    virtual double getSpringRestLength() const override { return m_springRestLength; }
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> getSpringForceFunctor() const override { return m_springForceCB; }
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> getShockForceFunctor() const override { return m_shockForceCB; }

    virtual const MotionVector<> getAxleTubeCOM() const override { return m_axleTubeCOM; }

  private:
    virtual const MotionVector<> getLocation(PointId which) override;

    std::shared_ptr<MotionLinkTSDA::ForceFunctor> m_springForceCB;
    std::shared_ptr<MotionLinkTSDA::ForceFunctor> m_shockForceCB;

    static const double m_axleTubeMass;
    static const double m_spindleMass;
    static const double m_ULMass;
    static const double m_LLMass;
    static const double m_knuckleMass;
    static const double m_tierodMass;
    static const double m_draglinkMass;
    static const double m_bellCrankMass;

    static const double m_axleTubeRadius;
    static const double m_spindleRadius;
    static const double m_spindleWidth;
    static const double m_ULRadius;
    static const double m_LLRadius;
    static const double m_knuckleRadius;
    static const double m_tierodRadius;
    static const double m_draglinkRadius;
    static const double m_bellCrankRadius;

    static const MotionVector<> m_axleTubeCOM;

    static const MotionVector<> m_axleTubeInertia;
    static const MotionVector<> m_spindleInertia;
    static const MotionVector<> m_ULInertia;
    static const MotionVector<> m_LLInertia;
    static const MotionVector<> m_knuckleInertia;
    static const MotionVector<> m_tierodInertia;
    static const MotionVector<> m_draglinkInertia;
    static const MotionVector<> m_bellCrankInertia;

    static const double m_axleInertia;

    static const double m_springCoefficient;
    static const double m_dampingCoefficient;
    static const double m_springRestLength;

    static const double m_twin_tire_dist;
};

/// @} vehicle_模型s_citybus

}  // end namespace citybus
}  // end namespace vehicle
}  // end namespace motion

#endif
