#ifndef RIGID_SUSPENSION_H
#define RIGID_SUSPENSION_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/suspension/RigidSuspensionBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_悬架
/// @{

/// Rigid 悬架 constructed with data from file.
class MOTION_VEHICLE_API RigidSuspension : public MotionRigidSuspension {
  public:
    RigidSuspension(const std::string& filename);
    RigidSuspension(const rapidjson::Document& d);
    ~RigidSuspension() {}

    virtual double getSpindleMass() const override { return m_spindleMass; }

    virtual double getSpindleRadius() const override { return m_spindleRadius; }
    virtual double getSpindleWidth() const override { return m_spindleWidth; }

    virtual const MotionVector<>& getSpindleInertia() const override { return m_spindleInertia; }

    virtual double getAxleInertia() const override { return m_axleInertia; }

  private:
    virtual const MotionVector<> getLocation(PointId which) override { return m_points[which]; }

    virtual void Create(const rapidjson::Document& d) override;

    MotionVector<> m_points[NUM_POINTS];

    double m_spindleMass;

    double m_spindleRadius;
    double m_spindleWidth;

    MotionVector<> m_spindleInertia;

    double m_axleInertia;
};

/// @} vehicle_wheeled_悬架

}  // end namespace vehicle
}  // end namespace motion

#endif
