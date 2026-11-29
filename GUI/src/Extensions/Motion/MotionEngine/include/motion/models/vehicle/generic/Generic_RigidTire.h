#ifndef GENERIC_RIGID_TIRE_H
#define GENERIC_RIGID_TIRE_H

#include "motion/vehicle/wheeled_vehicle/tire/RigidTireBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace generic {

/// @addtogroup vehicle_模型s_generic
/// @{

/// Rigid tire 模型 for the generic vehicle.
class MOTION_MODELS_API Generic_RigidTire : public MotionRigidTire {
  public:
    Generic_RigidTire(const std::string& name);

    ~Generic_RigidTire() {}

    virtual double GetRadius() const override { return m_radius; }
    virtual double GetWidth() const override { return m_width; }
    virtual double GetTireMass() const override { return m_mass; }
    virtual MotionVector<> GetTireInertia() const override { return m_inertia; }

  private:
    virtual void CreateContactMaterial(MotionContactMethod contact_method) override;

    static const double m_radius;
    static const double m_width;
    static const double m_mass;
    static const MotionVector<> m_inertia;
};

/// @} vehicle_模型s_generic

}  // end namespace generic
}  // end namespace vehicle
}  // end namespace motion

#endif
