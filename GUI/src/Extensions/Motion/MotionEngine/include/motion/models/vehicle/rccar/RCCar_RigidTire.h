#ifndef RCCAR_RIGID_TIRE_H
#define RCCAR_RIGID_TIRE_H

#include "motion/assets/TriangleMeshShape.h"

#include "motion/vehicle/wheeled_vehicle/tire/RigidTireBase.h"

#include "motion/models/ApiModels.h"

using namespace motion::vehicle;
using namespace motion;

namespace motion {
namespace vehicle {
namespace rccar {

/// @addtogroup vehicle_模型s_rccar
/// @{

/// Rigid tire 模型 for the RCCar vehicle.
class MOTION_MODELS_API RCCar_RigidTire : public motion::vehicle::MotionRigidTire {
  public:
    RCCar_RigidTire(const std::string& name, bool use_mesh = false);
    ~RCCar_RigidTire() {}

    virtual double GetRadius() const override { return m_radius; }
    virtual double GetWidth() const override { return m_width; }
    virtual double GetTireMass() const override { return m_mass; }
    virtual MotionVector<> GetTireInertia() const override { return m_inertia; }

    virtual void AddVisualizationAssets(VisualizationType vis) override;
    virtual void RemoveVisualizationAssets() override final;

  private:
    virtual void CreateContactMaterial(MotionContactMethod contact_method) override;
    static const double m_radius;
    static const double m_width;
    static const double m_mass;
    static const MotionVector<> m_inertia;

    static const std::string m_meshName;
    //static const std::string m_meshFile;
    static const std::string m_meshFile_left;
    static const std::string m_meshFile_right;
    std::shared_ptr<MotionTriangleMeshShape> m_trimesh_shape;
};

/// @} vehicle_模型s_rccar

}  // end namespace rccar
}  // namespace vehicle
}  // namespace motion

#endif
