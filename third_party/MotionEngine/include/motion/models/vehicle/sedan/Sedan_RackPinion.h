#ifndef SEDAN_RACKPINION_H
#define SEDAN_RACKPINION_H

#include "motion/vehicle/wheeled_vehicle/steering/RackPinionBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace sedan {

/// @addtogroup vehicle_模型s_sedan
/// @{

/// Rack-pinion steering subsystem for the Sedan vehicle.
class MOTION_MODELS_API Sedan_RackPinion : public MotionRackPinion {
  public:
    Sedan_RackPinion(const std::string& name);
    ~Sedan_RackPinion() {}

    virtual double GetSteeringLinkMass() const override { return m_steeringLinkMass; }
    virtual MotionVector<> GetSteeringLinkInertia() const override { return m_steeringLinkInertia; }
    virtual double GetSteeringLinkCOM() const override { return m_steeringLinkCOM; }
    virtual double GetSteeringLinkRadius() const override { return m_steeringLinkRadius; }
    virtual double GetSteeringLinkLength() const override { return m_steeringLinkLength; }

    virtual double GetPinionRadius() const override { return m_pinionRadius; }

    virtual double GetMaxAngle() const override { return m_maxAngle; }

  private:
    static const double m_steeringLinkMass;
    static const MotionVector<> m_steeringLinkInertia;
    static const double m_steeringLinkCOM;
    static const double m_steeringLinkRadius;
    static const double m_steeringLinkLength;

    static const double m_pinionRadius;

    static const double m_maxAngle;
};

/// @} vehicle_模型s_sedan

}  // end namespace sedan
}  // end namespace vehicle
}  // end namespace motion

#endif
