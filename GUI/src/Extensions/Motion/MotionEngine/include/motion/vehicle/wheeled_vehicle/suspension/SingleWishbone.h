#ifndef SINGLE_WISHBONE_H
#define SINGLE_WISHBONE_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/suspension/SingleWishboneBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_悬架
/// @{

/// Single A-arm 悬架 constructed with data from file.
class MOTION_VEHICLE_API SingleWishbone : public MotionSingleWishbone {
  public:
    SingleWishbone(const std::string& filename);
    SingleWishbone(const rapidjson::Document& d);
    ~SingleWishbone();

    virtual bool UseTierodBodies() const override { return m_use_tierod_bodies; }

    virtual double getCamberAngle() const override { return m_camber_angle; }
    virtual double getToeAngle() const override { return m_toe_angle; }

    virtual double getSpindleMass() const override { return m_spindleMass; }
    virtual double getCAMass() const override { return m_CAMass; }
    virtual double getUprightMass() const override { return m_uprightMass; }
    virtual double getTierodMass() const override { return m_tierodMass; }

    virtual double getSpindleRadius() const override { return m_spindleRadius; }
    virtual double getSpindleWidth() const override { return m_spindleWidth; }
    virtual double getCARadius() const override { return m_CARadius; }
    virtual double getUprightRadius() const override { return m_uprightRadius; }
    virtual double getTierodRadius() const override { return m_tierodRadius; }

    virtual const MotionVector<>& getSpindleInertia() const override { return m_spindleInertia; }
    virtual const MotionVector<>& getCAInertiaMoments() const override { return m_CAInertiaMoments; }
    virtual const MotionVector<>& getCAInertiaProducts() const override { return m_CAInertiaProducts; }
    virtual const MotionVector<>& getUprightInertiaMoments() const override { return m_uprightInertiaMoments; }
    virtual const MotionVector<>& getUprightInertiaProducts() const override { return m_uprightInertiaProducts; }
    virtual const MotionVector<> getTierodInertia() const override { return m_tierodInertia; }

    virtual double getAxleInertia() const override { return m_axleInertia; }

    virtual double getSpringRestLength() const override { return m_springRestLength; }
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> getShockForceFunctor() const override { return m_shockForceCB; }

    virtual std::shared_ptr<MotionVehicleBushingData> getCABushingData() const override { return m_CABushingData; }
    virtual std::shared_ptr<MotionVehicleBushingData> getTierodBushingData() const override { return m_tierodBushingData; }

  private:
    virtual const MotionVector<> getLocation(PointId which) override { return m_points[which]; }

    virtual void Create(const rapidjson::Document& d) override;

    std::shared_ptr<MotionLinkTSDA::ForceFunctor> m_shockForceCB;

    MotionVector<> m_points[NUM_POINTS];

    bool m_use_tierod_bodies;

    double m_camber_angle;
    double m_toe_angle;

    double m_spindleMass;
    double m_CAMass;
    double m_uprightMass;
    double m_tierodMass;

    double m_spindleRadius;
    double m_spindleWidth;
    double m_CARadius;
    double m_uprightRadius;
    double m_tierodRadius;

    MotionVector<> m_spindleInertia;
    MotionVector<> m_CAInertiaMoments;
    MotionVector<> m_CAInertiaProducts;
    MotionVector<> m_uprightInertiaMoments;
    MotionVector<> m_uprightInertiaProducts;
    MotionVector<> m_tierodInertia;

    double m_axleInertia;

    std::shared_ptr<MotionVehicleBushingData> m_CABushingData;
    std::shared_ptr<MotionVehicleBushingData> m_tierodBushingData;

    double m_springRestLength;
};

/// @} vehicle_wheeled_悬架

}  // end namespace vehicle
}  // end namespace motion

#endif
