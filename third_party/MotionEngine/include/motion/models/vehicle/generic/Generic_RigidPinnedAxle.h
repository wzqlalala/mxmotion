#ifndef GENERIC_RIGID_PINNED_AXLE_H
#define GENERIC_RIGID_PINNED_AXLE_H

#include "motion/vehicle/wheeled_vehicle/suspension/RigidPinnedAxleBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace generic {

/// @addtogroup vehicle_模型s_generic
/// @{

/// Rigid pinned axle suspension for a generic vehicle (spindles attached to a rigid axle).
class MOTION_MODELS_API Generic_RigidPinnedAxle : public MotionRigidPinnedAxle {
  public:
    Generic_RigidPinnedAxle(const std::string& name) : MotionRigidPinnedAxle(name) {}

    ~Generic_RigidPinnedAxle() {}

    virtual const MotionVector<> getLocation(PointId which) override;

    virtual const MotionVector<> getAxleTubeCOM() const override { return m_axleTubeCOM; }
    virtual const MotionVector<> getAxlePinLocation() const override { return m_axlePinLoc; }

    virtual double getSpindleMass() const override { return m_spindleMass; }
    virtual double getAxleTubeMass() const override { return m_axleTubeMass; }

    virtual double getSpindleRadius() const override { return m_spindleRadius; }
    virtual double getSpindleWidth() const override { return m_spindleWidth; }
    virtual double getAxleTubeRadius() const override { return m_axleTubeRadius; }

    virtual const MotionVector<>& getSpindleInertia() const override { return m_spindleInertia; }
    virtual const MotionVector<>& getAxleTubeInertia() const override { return m_axleTubeInertia; }

    virtual double getAxleInertia() const override { return m_axleInertia; }

  private:
    static const double m_spindleMass;
    static const double m_axleTubeMass;

    static const double m_spindleRadius;
    static const double m_spindleWidth;
    static const double m_axleTubeRadius;

    static const MotionVector<> m_spindleInertia;
    static const MotionVector<> m_axleTubeInertia;

    static const MotionVector<> m_axleTubeCOM;
    static const MotionVector<> m_axlePinLoc;

    static const double m_axleInertia;
};

/// @} vehicle_模型s_generic

}  // end namespace generic
}  // end namespace vehicle
}  // end namespace motion

#endif
