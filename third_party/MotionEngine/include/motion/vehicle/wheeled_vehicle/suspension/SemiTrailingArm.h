#ifndef SEMITRAILINGARM_H
#define SEMITRAILINGARM_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/suspension/SemiTrailingArmBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_悬架
/// @{

/// Semi-trailing arm 悬架 constructed with data from file.
class MOTION_VEHICLE_API SemiTrailingArm : public MotionSemiTrailingArm {
  public:
    SemiTrailingArm(const std::string& filename);
    SemiTrailingArm(const rapidjson::Document& d);
    ~SemiTrailingArm();

    virtual double getCamberAngle() const override { return m_camber_angle; }
    virtual double getToeAngle() const override { return m_toe_angle; }

    virtual double getSpindleMass() const override { return m_spindleMass; }
    virtual double getArmMass() const override { return m_armMass; }

    virtual double getSpindleRadius() const override { return m_spindleRadius; }
    virtual double getSpindleWidth() const override { return m_spindleWidth; }
    virtual double getArmRadius() const override { return m_armRadius; }

    virtual const MotionVector<>& getSpindleInertia() const override { return m_spindleInertia; }
    virtual const MotionVector<>& getArmInertia() const override { return m_armInertia; }

    virtual double getAxleInertia() const override { return m_axleInertia; }

    virtual double getSpringRestLength() const override { return m_springRestLength; }
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> getSpringForceFunctor() const override { return m_springForceCB; }
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> getShockForceFunctor() const override { return m_shockForceCB; }

    virtual std::shared_ptr<MotionVehicleBushingData> getCABushingData() const override { return m_armBushingData; }

  private:
    virtual const MotionVector<> getLocation(PointId which) override { return m_points[which]; }

    virtual void Create(const rapidjson::Document& d) override;

    std::shared_ptr<MotionLinkTSDA::ForceFunctor> m_springForceCB;
    std::shared_ptr<MotionLinkTSDA::ForceFunctor> m_shockForceCB;

    MotionVector<> m_points[NUM_POINTS];

    double m_camber_angle;
    double m_toe_angle;

    double m_spindleMass;
    double m_armMass;

    double m_spindleRadius;
    double m_spindleWidth;
    double m_armRadius;

    MotionVector<> m_spindleInertia;
    MotionVector<> m_armInertia;

    double m_axleInertia;

    double m_springRestLength;

    std::shared_ptr<MotionVehicleBushingData> m_armBushingData;
};

/// @} vehicle_wheeled_悬架

}  // end namespace vehicle
}  // end namespace motion

#endif
