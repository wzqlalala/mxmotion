#ifndef HMMWV_PACEJKA_TIRE_H
#define HMMWV_PACEJKA_TIRE_H

#include "motion/vehicle/wheeled_vehicle/tire/PacejkaTireBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace hmmwv {

/// @addtogroup vehicle_模型s_hmmwv
/// @{

/// Pacejka 2002 tire 模型 for the HMMWV vehicle.
class MOTION_MODELS_API HMMWV_PacejkaTire : public MotionPacejkaTire {
  public:
    HMMWV_PacejkaTire(const std::string& name);
    ~HMMWV_PacejkaTire() {}

    virtual double GetTireMass() const override { return m_mass; }
    virtual MotionVector<> GetTireInertia() const override { return m_inertia; }

    virtual void AddVisualizationAssets(VisualizationType vis) override;
    virtual void RemoveVisualizationAssets() override final;

  private:
    static const double m_mass;
    static const MotionVector<> m_inertia;

    static const std::string m_pacTireFile;

    static const std::string m_meshFile_left;
    static const std::string m_meshFile_right;
    std::shared_ptr<MotionTriangleMeshShape> m_trimesh_shape;
};

/// @} vehicle_模型s_hmmwv

}  // end namespace hmmwv
}  // end namespace vehicle
}  // end namespace motion

#endif
