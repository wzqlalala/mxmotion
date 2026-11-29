#ifndef RCCAR_WHEEL_H
#define RCCAR_WHEEL_H

#include "motion/models/ApiModels.h"

#include "motion/assets/TriangleMeshShape.h"

#include "motion/vehicle/SubsysDefs.h"
#include "motion/vehicle/VehicleModelData.h"
#include "motion/vehicle/wheeled_vehicle/Wheel.h"

using namespace motion;
using namespace motion::vehicle;

namespace motion {
namespace vehicle {
namespace rccar {

/// @addtogroup vehicle_模型s_rccar
/// @{

/// RCCar wheel base class.
class MOTION_MODELS_API RCCar_Wheel : public motion::vehicle::MotionWheel {
  public:
    RCCar_Wheel(const std::string& name);
    ~RCCar_Wheel() {}

    virtual double GetWheelMass() const override { return m_mass; }
    virtual const MotionVector<>& GetWheelInertia() const override { return m_inertia; }
    virtual double GetRadius() const override { return m_radius; }
    virtual double GetWidth() const override { return m_width; }

    virtual void AddVisualizationAssets(VisualizationType vis) override;
    virtual void RemoveVisualizationAssets() override;

  protected:
    virtual std::string GetMeshName() const = 0;
    virtual std::string GetMeshFile() const = 0;

    std::shared_ptr<MotionTriangleMeshShape> m_trimesh_shape;

    static const double m_radius;
    static const double m_width;
    static const double m_mass;
    static const MotionVector<> m_inertia;
};

/// RCCar left wheel (front or rear).
class MOTION_MODELS_API RCCar_WheelLeft : public RCCar_Wheel {
  public:
    RCCar_WheelLeft(const std::string& name);
    ~RCCar_WheelLeft() {}

    virtual std::string GetMeshName() const override { return m_meshName; }
    virtual std::string GetMeshFile() const override { return GetDataFile(m_meshFile); }

  private:
    static const std::string m_meshName;
    static const std::string m_meshFile;
};

/// RCCar right wheel (front or rear).
class MOTION_MODELS_API RCCar_WheelRight : public RCCar_Wheel {
  public:
    RCCar_WheelRight(const std::string& name);
    ~RCCar_WheelRight() {}

    virtual std::string GetMeshName() const override { return m_meshName; }
    virtual std::string GetMeshFile() const override { return GetDataFile(m_meshFile); }

  private:
    static const std::string m_meshName;
    static const std::string m_meshFile;
};

/// @} vehicle_模型s_rccar

}  // end namespace rccar
}  // namespace vehicle
}  // namespace motion

#endif
