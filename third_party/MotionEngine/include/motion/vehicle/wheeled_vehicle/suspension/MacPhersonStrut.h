#ifndef MACPHERSONSTRUT_H
#define MACPHERSONSTRUT_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/suspension/MacPhersonStrutBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_悬架
/// @{

/// MacPherson strut 悬架 constructed with data from file.
class MOTION_VEHICLE_API MacPhersonStrut : public MotionMacPhersonStrut {
  public:
    MacPhersonStrut(const std::string& filename);
    MacPhersonStrut(const rapidjson::Document& d);
    ~MacPhersonStrut();

    virtual bool UseTierodBodies() const override { return m_use_tierod_bodies; }

    virtual double getCamberAngle() const override { return m_camber_angle; }
    virtual double getToeAngle() const override { return m_toe_angle; }

    virtual double getSpindleMass() const override { return m_spindleMass; }
    virtual double getStrutMass() const override { return m_strutMass; }
    virtual double getLCAMass() const override { return m_LCAMass; }
    virtual double getUprightMass() const override { return m_uprightMass; }
    virtual double getTierodMass() const override { return m_tierodMass; }

    virtual double getSpindleRadius() const override { return m_spindleRadius; }
    virtual double getSpindleWidth() const override { return m_spindleWidth; }
    virtual double getStrutRadius() const override { return m_strutRadius; }
    virtual double getLCARadius() const override { return m_LCARadius; }
    virtual double getUprightRadius() const override { return m_uprightRadius; }
    virtual double getTierodRadius() const override { return m_tierodRadius; }

    virtual const MotionVector<>& getSpindleInertia() const override { return m_spindleInertia; }
    virtual const MotionVector<>& getStrutInertia() const override { return m_strutInertia; }
    virtual const MotionVector<>& getLCAInertia() const override { return m_LCAInertia; }
    virtual const MotionVector<>& getUprightInertia() const override { return m_uprightInertia; }
    virtual const MotionVector<> getTierodInertia() const override { return m_tierodInertia; }

    virtual double getAxleInertia() const override { return m_axleInertia; }

    virtual double getSpringRestLength() const override { return m_springRestLength; }
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> getSpringForceFunctor() const override { return m_springForceCB; }
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> getShockForceFunctor() const override { return m_shockForceCB; }

    virtual std::shared_ptr<MotionVehicleBushingData> getLCABushingData() const override { return m_LCABushingData; }
    virtual std::shared_ptr<MotionVehicleBushingData> getTierodBushingData() const override { return m_tierodBushingData; }

  private:
    virtual const MotionVector<> getLocation(PointId which) override { return m_points[which]; }

    virtual void Create(const rapidjson::Document& d) override;

    std::shared_ptr<MotionLinkTSDA::ForceFunctor> m_springForceCB;
    std::shared_ptr<MotionLinkTSDA::ForceFunctor> m_shockForceCB;

    MotionVector<> m_points[NUM_POINTS];

    bool m_use_tierod_bodies;

    double m_camber_angle;
    double m_toe_angle;

    double m_spindleMass;
    double m_strutMass;
    double m_LCAMass;
    double m_uprightMass;
    double m_tierodMass;

    double m_spindleRadius;
    double m_spindleWidth;
    double m_strutRadius;
    double m_LCARadius;
    double m_uprightRadius;
    double m_tierodRadius;

    MotionVector<> m_spindleInertia;
    MotionVector<> m_strutInertia;
    MotionVector<> m_LCAInertia;
    MotionVector<> m_uprightInertia;
    MotionVector<> m_tierodInertia;

    double m_axleInertia;

    std::shared_ptr<MotionVehicleBushingData> m_LCABushingData;
    std::shared_ptr<MotionVehicleBushingData> m_tierodBushingData;

    double m_springRestLength;
};

/// @} vehicle_wheeled_悬架

}  // end namespace vehicle
}  // end namespace motion

#endif
