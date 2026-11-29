#ifndef MROLE_RIGID_TIRE_H
#define MROLE_RIGID_TIRE_H

#include "motion/vehicle/wheeled_vehicle/tire/RigidTireBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace mrole {

/// @addtogroup vehicle_模型s_mrole
/// @{

/// Rigid tire 模型 for the mrole vehicle.
class MOTION_MODELS_API mrole_RigidTire : public MotionRigidTire {
  public:
    mrole_RigidTire(const std::string& name, bool use_mesh = false);
    ~mrole_RigidTire() {}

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

    static const std::string m_meshFile_left;
    static const std::string m_meshFile_right;

    std::shared_ptr<MotionTriangleMeshShape> m_trimesh_shape;
};

/// @} vehicle_模型s_mrole

}  // namespace mrole
}  // end namespace vehicle
}  // end namespace motion

#endif
