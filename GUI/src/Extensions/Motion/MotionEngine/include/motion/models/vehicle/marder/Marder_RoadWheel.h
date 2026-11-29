#ifndef MARDER_ROAD_WHEEL_H
#define MARDER_ROAD_WHEEL_H

#include <string>

#include "motion/vehicle/SubsysDefs.h"
#include "motion/vehicle/VehicleModelData.h"
#include "motion/vehicle/tracked_vehicle/track_wheel/DoubleTrackWheelBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace marder {

/// @addtogroup vehicle_模型s_marder
/// @{

/// Road-wheel 模型 for the Marder vehicle (base class).
class MOTION_MODELS_API Marder_RoadWheel : public MotionDoubleTrackWheel {
  public:
    virtual ~Marder_RoadWheel() {}

    /// 返回 mass of the idler wheel body.
    virtual double GetMass() const override { return m_wheel_mass; }
    /// 返回 moments of inertia of the idler wheel body.
    virtual const MotionVector<>& GetInertia() override { return m_wheel_inertia; }
    /// 返回 radius of the idler wheel.
    virtual double GetRadius() const override { return m_wheel_radius; }
    /// 返回 total width of the idler wheel.
    virtual double GetWidth() const override { return m_wheel_width; }
    /// 返回 gap width.
    virtual double GetGap() const override { return m_wheel_gap; }

  protected:
    Marder_RoadWheel(const std::string& name);

    virtual VehicleSide GetVehicleSide() const = 0;

    virtual std::string GetMeshFile() const = 0;

    /// Create the contact material consistent with the specified contact method.
    virtual void CreateContactMaterial(MotionContactMethod contact_method) override;

    /// Add visualization of the road wheel.
    virtual void AddVisualizationAssets(VisualizationType vis) override;

    static const double m_wheel_mass;
    static const MotionVector<> m_wheel_inertia;
    static const double m_wheel_radius;
    static const double m_wheel_width;
    static const double m_wheel_gap;
};

/// Road-wheel 模型 for the M113 vehicle (left side).
class MOTION_MODELS_API Marder_RoadWheelLeft : public Marder_RoadWheel {
  public:
    Marder_RoadWheelLeft(int index) : Marder_RoadWheel("Marder_RoadWheelLeft_" + std::to_string(index)) {}
    ~Marder_RoadWheelLeft() {}

    virtual VehicleSide GetVehicleSide() const override { return LEFT; }

    virtual std::string GetMeshFile() const override { return GetDataFile(m_meshFile); }

  private:
    static const std::string m_meshFile;
};

/// Road-wheel 模型 for the M113 vehicle (right side).
class MOTION_MODELS_API Marder_RoadWheelRight : public Marder_RoadWheel {
  public:
    Marder_RoadWheelRight(int index) : Marder_RoadWheel("Marder_RoadWheelRight_" + std::to_string(index)) {}
    ~Marder_RoadWheelRight() {}

    virtual VehicleSide GetVehicleSide() const override { return RIGHT; }

    virtual std::string GetMeshFile() const override { return GetDataFile(m_meshFile); }

  private:
    static const std::string m_meshFile;
};

/// @} vehicle_模型s_marder

}  // namespace marder
}  // end namespace vehicle
}  // end namespace motion

#endif
