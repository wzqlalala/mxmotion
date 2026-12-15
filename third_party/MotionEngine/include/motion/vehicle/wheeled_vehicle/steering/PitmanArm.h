#ifndef PITMAN_ARM_H
#define PITMAN_ARM_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/steering/PitmanArmBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_转向
/// @{

/// Pitman arm 转向 model constructed with data from file (JSON format).
class MOTION_VEHICLE_API PitmanArm : public MotionPitmanArm {
  public:
    PitmanArm(const std::string& filename);
    PitmanArm(const rapidjson::Document& d);
    ~PitmanArm() {}

    virtual double getSteeringLinkMass() const override { return m_steeringLinkMass; }
    virtual double getPitmanArmMass() const override { return m_pitmanArmMass; }

    virtual double getSteeringLinkRadius() const override { return m_steeringLinkRadius; }
    virtual double getPitmanArmRadius() const override { return m_pitmanArmRadius; }

    virtual const MotionVector<>& getSteeringLinkInertiaMoments() const override { return m_steeringLinkInertiaMoments; }
    virtual const MotionVector<>& getSteeringLinkInertiaProducts() const override { return m_steeringLinkInertiaProducts; }
    virtual const MotionVector<>& getPitmanArmInertiaMoments() const override { return m_pitmanArmInertiaMoments; }
    virtual const MotionVector<>& getPitmanArmInertiaProducts() const override { return m_pitmanArmInertiaProducts; }

    virtual double getMaxAngle() const override { return m_maxAngle; }

    virtual const MotionVector<> getLocation(PointId which) override { return m_points[which]; }
    virtual const MotionVector<> getDirection(DirectionId which) override { return m_dirs[which]; }

  private:
    virtual void Create(const rapidjson::Document& d) override;

    MotionVector<> m_points[NUM_POINTS];
    MotionVector<> m_dirs[NUM_DIRS];

    double m_steeringLinkMass;
    double m_pitmanArmMass;

    double m_steeringLinkRadius;
    double m_pitmanArmRadius;

    double m_maxAngle;

    MotionVector<> m_steeringLinkInertiaMoments;
    MotionVector<> m_steeringLinkInertiaProducts;
    MotionVector<> m_pitmanArmInertiaMoments;
    MotionVector<> m_pitmanArmInertiaProducts;
};

/// @} vehicle_wheeled_转向

}  // end namespace vehicle
}  // end namespace motion

#endif
