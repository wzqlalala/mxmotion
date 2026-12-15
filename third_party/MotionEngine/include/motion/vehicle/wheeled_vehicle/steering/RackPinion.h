#ifndef RACK_PINION_H
#define RACK_PINION_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/steering/RackPinionBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_转向
/// @{

/// Rack-pinion 转向 model constructed with data from file (JSON format).
class MOTION_VEHICLE_API RackPinion : public MotionRackPinion {
  public:
    RackPinion(const std::string& filename);
    RackPinion(const rapidjson::Document& d);
    ~RackPinion() {}

    virtual double GetSteeringLinkMass() const override { return m_steeringLinkMass; }
    virtual MotionVector<> GetSteeringLinkInertia() const override { return m_steeringLinkInertia; }
    virtual double GetSteeringLinkCOM() const override { return m_steeringLinkCOM; }
    virtual double GetSteeringLinkRadius() const override { return m_steeringLinkRadius; }
    virtual double GetSteeringLinkLength() const override { return m_steeringLinkLength; }

    virtual double GetPinionRadius() const override { return m_pinionRadius; }

    virtual double GetMaxAngle() const override { return m_maxAngle; }

  private:
    virtual void Create(const rapidjson::Document& d) override;

    double m_steeringLinkMass;
    MotionVector<> m_steeringLinkInertia;
    double m_steeringLinkCOM;
    double m_steeringLinkRadius;
    double m_steeringLinkLength;

    double m_pinionRadius;
    double m_maxAngle;
};

/// @} vehicle_wheeled_转向

}  // end namespace vehicle
}  // end namespace motion

#endif
