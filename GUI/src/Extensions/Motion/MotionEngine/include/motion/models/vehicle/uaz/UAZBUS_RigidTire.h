#ifndef UAZBUS_RIGID_TIRE_H
#define UAZBUS_RIGID_TIRE_H

#include "motion/vehicle/wheeled_vehicle/tire/RigidTireBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace uaz {

/// @addtogroup vehicle_模型s_uaz
/// @{

/// Rigid tire 模型 for the UAZBUS vehicle.
class MOTION_MODELS_API UAZBUS_RigidTire : public MotionRigidTire {
  public:
    UAZBUS_RigidTire(const std::string& name, bool use_mesh = false);
    ~UAZBUS_RigidTire() {}

    virtual double GetRadius() const override { return m_radius; }
    virtual double GetWidth() const override { return m_width; }
    virtual double GetTireMass() const override { return m_mass; }
    virtual MotionVector<> GetTireInertia() const override { return m_inertia; }

  private:
    virtual void CreateContactMaterial(MotionContactMethod contact_method) override;
    virtual void AddVisualizationAssets(VisualizationType vis) override;
    virtual void RemoveVisualizationAssets() override final;

    static const double m_radius;
    static const double m_width;
    static const double m_mass;
    static const MotionVector<> m_inertia;

    static const std::string m_meshFile;
    std::shared_ptr<MotionTriangleMeshShape> m_trimesh_shape;
};

/// @} vehicle_模型s_uaz

}  // end namespace uaz
}  // end namespace vehicle
}  // end namespace motion

#endif
