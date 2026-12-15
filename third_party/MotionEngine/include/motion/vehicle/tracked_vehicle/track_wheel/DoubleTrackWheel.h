#ifndef DOUBLE_TRACK_WHEEL_H
#define DOUBLE_TRACK_WHEEL_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/tracked_vehicle/track_wheel/DoubleTrackWheelBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked_悬架
/// @{

/// Double track-wheel model constructed with data from file (JSON format).
class MOTION_VEHICLE_API DoubleTrackWheel : public MotionDoubleTrackWheel {
  public:
    DoubleTrackWheel(const std::string& filename);
    DoubleTrackWheel(const rapidjson::Document& d);
    ~DoubleTrackWheel() {}

    virtual double GetRadius() const override { return m_wheel_radius; }
    virtual double GetWidth() const override { return m_wheel_width; }
    virtual double GetGap() const override { return m_wheel_gap; }

    virtual double GetMass() const override { return m_wheel_mass; }
    virtual const MotionVector<>& GetInertia() override { return m_wheel_inertia; }

  private:
    virtual void Create(const rapidjson::Document& d) override;
    virtual void CreateContactMaterial(MotionContactMethod contact_method) override;
    virtual void AddVisualizationAssets(VisualizationType vis) override;

    double m_wheel_radius;
    double m_wheel_width;
    double m_wheel_gap;

    double m_wheel_mass;
    MotionVector<> m_wheel_inertia;

    bool m_has_mesh;
    std::string m_meshFile;

    MotionContactMaterialData m_mat_info;
};

/// @} vehicle_tracked_悬架

}  // end namespace vehicle
}  // end namespace motion

#endif
