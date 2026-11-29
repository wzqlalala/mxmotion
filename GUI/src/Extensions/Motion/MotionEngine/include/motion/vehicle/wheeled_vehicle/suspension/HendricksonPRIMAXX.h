#ifndef HENDRICKSON_PRIMAXX_H
#define HENDRICKSON_PRIMAXX_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/suspension/HendricksonPRIMAXXBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_悬架
/// @{

/// Hendrickson PRIMAXX 悬架 constructed with data from file.
class MOTION_VEHICLE_API HendricksonPRIMAXX : public MotionHendricksonPRIMAXX {
  public:
    HendricksonPRIMAXX(const std::string& filename);
    HendricksonPRIMAXX(const rapidjson::Document& d);
    ~HendricksonPRIMAXX();

    virtual bool UseTierodBodies() const override { return m_use_tierod_bodies; }

    virtual const MotionVector<> getAxlehousingCOM() const override { return m_axlehousingCOM; }
    virtual const MotionVector<> getTransversebeamCOM() const override { return m_transversebeamCOM; }

    virtual double getAxlehousingMass() const override { return m_axlehousingMass; }
    virtual double getKnuckleMass() const override { return m_knuckleMass; }
    virtual double getSpindleMass() const override { return m_spindleMass; }
    virtual double getTorquerodMass() const override { return m_torquerodMass; }
    virtual double getLowerbeamMass() const override { return m_lowerbeamMass; }
    virtual double getTransversebeamMass() const override { return m_transversebeamMass; }
    virtual double getTierodMass() const override { return m_tierodMass; }

    virtual double getAxlehousingRadius() const override { return m_axlehousingRadius; }
    virtual double getKnuckleRadius() const override { return m_knuckleRadius; }
    virtual double getSpindleRadius() const override { return m_spindleRadius; }
    virtual double getSpindleWidth() const override { return m_spindleWidth; }
    virtual double getTorquerodRadius() const override { return m_torquerodRadius; }
    virtual double getLowerbeamRadius() const override { return m_lowerbeamRadius; }
    virtual double getTransversebeamRadius() const override { return m_transversebeamRadius; }
    virtual double getTierodRadius() const override { return m_tierodRadius; }

    virtual const MotionVector<>& getAxlehousingInertia() const override { return m_axlehousingInertia; }
    virtual const MotionVector<>& getKnuckleInertia() const override { return m_knuckleInertia; }
    virtual const MotionVector<>& getSpindleInertia() const override { return m_spindleInertia; }
    virtual const MotionVector<>& getTorquerodInertia() const override { return m_torquerodInertia; }
    virtual const MotionVector<>& getLowerbeamInertia() const override { return m_lowerbeamInertia; }
    virtual const MotionVector<>& getTransversebeamInertia() const override { return m_transversebeamInertia; }
    virtual const MotionVector<> getTierodInertia() const override { return m_tierodInertia; }

    virtual double getAxleInertia() const override { return m_axleInertia; }

    virtual double getShockAHRestLength() const override { return m_shockAH_restLength; }
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> getShockAHForceCallback() const override {
        return m_shockAHForceCB;
    }

    virtual double getShockLBRestLength() const override { return m_shockLB_restLength; }
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> getShockLBForceCallback() const override {
        return m_shockLBForceCB;
    }

    virtual std::shared_ptr<MotionVehicleBushingData> getTierodBushingData() const override { return m_tierodBushingData; }

  private:
    virtual const MotionVector<> getLocation(PointId which) override { return m_points[which]; }
    virtual const MotionVector<> getDirection(DirectionId which) override { return m_dirs[which]; }

    virtual void Create(const rapidjson::Document& d) override;

    MotionVector<> m_points[NUM_POINTS];
    MotionVector<> m_dirs[NUM_DIRS];

    bool m_use_tierod_bodies;

    std::shared_ptr<MotionLinkTSDA::ForceFunctor> m_shockAHForceCB;
    std::shared_ptr<MotionLinkTSDA::ForceFunctor> m_shockLBForceCB;

    double m_axlehousingMass;
    double m_knuckleMass;
    double m_spindleMass;
    double m_torquerodMass;
    double m_lowerbeamMass;
    double m_transversebeamMass;
    double m_tierodMass;

    double m_axlehousingRadius;
    double m_knuckleRadius;
    double m_spindleRadius;
    double m_spindleWidth;
    double m_torquerodRadius;
    double m_lowerbeamRadius;
    double m_transversebeamRadius;
    double m_tierodRadius;

    MotionVector<> m_axlehousingCOM;
    MotionVector<> m_transversebeamCOM;

    MotionVector<> m_axlehousingInertia;
    MotionVector<> m_knuckleInertia;
    MotionVector<> m_spindleInertia;
    MotionVector<> m_torquerodInertia;
    MotionVector<> m_lowerbeamInertia;
    MotionVector<> m_transversebeamInertia;
    MotionVector<> m_tierodInertia;

    double m_axleInertia;

    std::shared_ptr<MotionVehicleBushingData> m_tierodBushingData;

    double m_shockAH_restLength;
    double m_shockLB_restLength;
};

/// @} vehicle_wheeled_悬架

}  // end namespace vehicle
}  // end namespace motion

#endif
