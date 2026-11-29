#ifndef MULTILINK_H
#define MULTILINK_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/suspension/MultiLinkBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_悬架
/// @{

/// Multi-link 悬架 constructed with data from file.
class MOTION_VEHICLE_API MultiLink : public MotionMultiLink {
  public:
    MultiLink(const std::string& filename);
    MultiLink(const rapidjson::Document& d);
    ~MultiLink();

    virtual bool UseTierodBodies() const override { return m_use_tierod_bodies; }

    virtual double getCamberAngle() const override { return m_camber_angle; }
    virtual double getToeAngle() const override { return m_toe_angle; }

    virtual double getSpindleMass() const override { return m_spindleMass; }
    virtual double getUpperArmMass() const override { return m_upperArmMass; }
    virtual double getLateralMass() const override { return m_lateralMass; }
    virtual double getTrailingLinkMass() const override { return m_trailingLinkMass; }
    virtual double getUprightMass() const override { return m_uprightMass; }
    virtual double getTierodMass() const override { return m_tierodMass; }

    virtual double getSpindleRadius() const override { return m_spindleRadius; }
    virtual double getSpindleWidth() const override { return m_spindleWidth; }
    virtual double getUpperArmRadius() const override { return m_upperArmRadius; }
    virtual double getLateralRadius() const override { return m_lateralRadius; }
    virtual double getTrailingLinkRadius() const override { return m_trailingLinkRadius; }
    virtual double getUprightRadius() const override { return m_uprightRadius; }
    virtual double getTierodRadius() const override { return m_tierodRadius; }

    virtual const MotionVector<>& getSpindleInertia() const override { return m_spindleInertia; }
    virtual const MotionVector<>& getUpperArmInertia() const override { return m_upperArmInertia; }
    virtual const MotionVector<>& getLateralInertia() const override { return m_lateralInertia; }
    virtual const MotionVector<>& getTrailingLinkInertia() const override { return m_trailingLinkInertia; }
    virtual const MotionVector<>& getUprightInertia() const override { return m_uprightInertia; }
    virtual const MotionVector<> getTierodInertia() const override { return m_tierodInertia; }

    virtual double getAxleInertia() const override { return m_axleInertia; }

    virtual double getSpringRestLength() const override { return m_springRestLength; }
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> getSpringForceFunctor() const override { return m_springForceCB; }
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> getShockForceFunctor() const override { return m_shockForceCB; }

    virtual std::shared_ptr<MotionVehicleBushingData> getTierodBushingData() const override { return m_tierodBushingData; }

  private:
    virtual const MotionVector<> getLocation(PointId which) override { return m_points[which]; }
    virtual const MotionVector<> getDirection(DirectionId which) override { return m_directions[which]; }

    virtual void Create(const rapidjson::Document& d) override;

    std::shared_ptr<MotionLinkTSDA::ForceFunctor> m_springForceCB;
    std::shared_ptr<MotionLinkTSDA::ForceFunctor> m_shockForceCB;

    MotionVector<> m_points[NUM_POINTS];
    MotionVector<> m_directions[NUM_DIRS];

    bool m_use_tierod_bodies;

    double m_camber_angle;
    double m_toe_angle;

    double m_spindleMass;
    double m_upperArmMass;
    double m_lateralMass;
    double m_trailingLinkMass;
    double m_uprightMass;
    double m_tierodMass;

    double m_spindleRadius;
    double m_spindleWidth;
    double m_upperArmRadius;
    double m_lateralRadius;
    double m_trailingLinkRadius;
    double m_uprightRadius;
    double m_tierodRadius;

    MotionVector<> m_spindleInertia;
    MotionVector<> m_upperArmInertia;
    MotionVector<> m_lateralInertia;
    MotionVector<> m_trailingLinkInertia;
    MotionVector<> m_uprightInertia;
    MotionVector<> m_tierodInertia;

    double m_axleInertia;

    std::shared_ptr<MotionVehicleBushingData> m_tierodBushingData;

    double m_springRestLength;
};

/// @} vehicle_wheeled_悬架

}  // end namespace vehicle
}  // end namespace motion

#endif
