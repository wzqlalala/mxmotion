#ifndef SOLIDAXLE_H
#define SOLIDAXLE_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/suspension/SolidAxleBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_悬架
/// @{

/// Solid axle 悬架 constructed with data from file.
class MOTION_VEHICLE_API SolidAxle : public MotionSolidAxle {
  public:
    SolidAxle(const std::string& filename);
    SolidAxle(const rapidjson::Document& d);
    ~SolidAxle();

    virtual double getCamberAngle() const override { return m_camber_angle; }
    virtual double getToeAngle() const override { return m_toe_angle; }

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
    virtual const MotionVector<> getLocation(PointId which) override { return m_points[which]; }

    virtual void Create(const rapidjson::Document& d) override;

    std::shared_ptr<MotionLinkTSDA::ForceFunctor> m_springForceCB;
    std::shared_ptr<MotionLinkTSDA::ForceFunctor> m_shockForceCB;

    MotionVector<> m_points[NUM_POINTS];

    double m_camber_angle;
    double m_toe_angle;

    double m_axleTubeMass;
    double m_spindleMass;
    double m_ULMass;
    double m_LLMass;
    double m_knuckleMass;
    double m_tierodMass;
    double m_draglinkMass;
    double m_bellCrankMass;

    double m_axleTubeRadius;
    double m_spindleRadius;
    double m_spindleWidth;
    double m_ULRadius;
    double m_LLRadius;
    double m_knuckleRadius;
    double m_tierodRadius;
    double m_draglinkRadius;
    double m_bellCrankRadius;

    MotionVector<> m_axleTubeCOM;

    MotionVector<> m_axleTubeInertia;
    MotionVector<> m_spindleInertia;
    MotionVector<> m_ULInertia;
    MotionVector<> m_LLInertia;
    MotionVector<> m_knuckleInertia;
    MotionVector<> m_tierodInertia;
    MotionVector<> m_draglinkInertia;
    MotionVector<> m_bellCrankInertia;

    double m_axleInertia;

    double m_springRestLength;
};

/// @} vehicle_wheeled_悬架

}  // end namespace vehicle
}  // end namespace motion

#endif
