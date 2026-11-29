#ifndef M113_IDLER_WHEEL_H
#define M113_IDLER_WHEEL_H

#include <string>

#include "motion/vehicle/SubsysDefs.h"
#include "motion/vehicle/VehicleModelData.h"
#include "motion/vehicle/tracked_vehicle/track_wheel/DoubleTrackWheelBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace m113 {

/// @addtogroup vehicle_模型s_m113
/// @{

/// Idler-wheel 模型 for the M113 vehicle (base class).
class MOTION_MODELS_API M113_IdlerWheel : public MotionDoubleTrackWheel {
  public:
    virtual ~M113_IdlerWheel() {}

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
    M113_IdlerWheel(const std::string& name);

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

/// Idler-wheel 模型 for the M113 vehicle (left side).
class MOTION_MODELS_API M113_IdlerWheelLeft : public M113_IdlerWheel {
  public:
    M113_IdlerWheelLeft() : M113_IdlerWheel("M113_IdlerWheelLeft") {}
    ~M113_IdlerWheelLeft() {}

    virtual VehicleSide GetVehicleSide() const override { return LEFT; }

    virtual std::string GetMeshFile() const override { return GetDataFile(m_meshFile); }

  private:
    static const std::string m_meshFile;
};

/// Idler-wheel 模型 for the M113 vehicle (right side).
class MOTION_MODELS_API M113_IdlerWheelRight : public M113_IdlerWheel {
  public:
    M113_IdlerWheelRight() : M113_IdlerWheel("M113_IdlerWheelRight") {}
    ~M113_IdlerWheelRight() {}

    virtual VehicleSide GetVehicleSide() const override { return RIGHT; }

    virtual std::string GetMeshFile() const override { return GetDataFile(m_meshFile); }

  private:
    static const std::string m_meshFile;
};

/// @} vehicle_模型s_m113

}  // end namespace m113
}  // end namespace vehicle
}  // end namespace motion

#endif
