#ifndef GENERIC_RIGID_SUSPENSION_H
#define GENERIC_RIGID_SUSPENSION_H

#include "motion/vehicle/wheeled_vehicle/suspension/RigidSuspensionBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace generic {

/// @addtogroup vehicle_模型s_generic
/// @{

/// Rigid suspension for a generic vehicle (spindles directly attached to chassis).
class MOTION_MODELS_API Generic_RigidSuspension : public MotionRigidSuspension {
  public:
    Generic_RigidSuspension(const std::string& name) : MotionRigidSuspension(name) {}

    ~Generic_RigidSuspension() {}

    virtual const MotionVector<> getLocation(PointId which) override;

    virtual double getSpindleMass() const override { return m_spindleMass; }

    virtual double getSpindleRadius() const override { return m_spindleRadius; }
    virtual double getSpindleWidth() const override { return m_spindleWidth; }

    virtual const MotionVector<>& getSpindleInertia() const override { return m_spindleInertia; }

    virtual double getAxleInertia() const override { return m_axleInertia; }

  private:
    static const double m_spindleMass;

    static const double m_spindleRadius;
    static const double m_spindleWidth;

    static const MotionVector<> m_spindleInertia;

    static const double m_axleInertia;
};

/// @} vehicle_模型s_generic

}  // end namespace generic
}  // end namespace vehicle
}  // end namespace motion

#endif
