#ifndef RIGID_PINNED_AXLE_H
#define RIGID_PINNED_AXLE_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/suspension/RigidPinnedAxleBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_悬架
/// @{

/// Rigid 悬架 with pinned axle constructed with data from file.
class MOTION_VEHICLE_API RigidPinnedAxle : public MotionRigidPinnedAxle {
  public:
    RigidPinnedAxle(const std::string& filename);
    RigidPinnedAxle(const rapidjson::Document& d);
    ~RigidPinnedAxle() {}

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
    virtual const MotionVector<> getLocation(PointId which) override { return m_points[which]; }

    virtual void Create(const rapidjson::Document& d) override;

    MotionVector<> m_points[NUM_POINTS];

    double m_spindleMass;
    double m_axleTubeMass;

    double m_spindleRadius;
    double m_spindleWidth;
    double m_axleTubeRadius;

    MotionVector<> m_spindleInertia;
    MotionVector<> m_axleTubeInertia;

    MotionVector<> m_axleTubeCOM;
    MotionVector<> m_axlePinLoc;

    double m_axleInertia;
};

/// @} vehicle_wheeled_悬架

}  // end namespace vehicle
}  // end namespace motion

#endif
