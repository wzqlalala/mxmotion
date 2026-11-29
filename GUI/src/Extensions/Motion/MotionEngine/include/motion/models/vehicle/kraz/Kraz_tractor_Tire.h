#ifndef KRAZ_TRACTOR_TIRE_H
#define KRAZ_TRACTOR_TIRE_H

#include "motion/vehicle/wheeled_vehicle/tire/TMeasyTireBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace kraz {

/// @addtogroup vehicle_模型s_kraz
/// @{

/// TMeasy tire 模型 for the Kraz tractor.
class MOTION_MODELS_API Kraz_tractor_Tire : public MotionTMeasyTire {
  public:
    Kraz_tractor_Tire(const std::string& name);
    ~Kraz_tractor_Tire() {}

    virtual double GetVisualizationWidth() const override { return m_width; }

    virtual void SetTMeasyParams() override;
    virtual double GetTireMass() const override { return m_mass; }
    virtual motion::MotionVector<> GetTireInertia() const override { return m_inertia; }

    virtual void AddVisualizationAssets(VisualizationType vis) override;
    virtual void RemoveVisualizationAssets() override final;

    void GenerateCharacteristicPlots(const std::string& dirname);

  private:
    static const double m_mass;
    static const motion::MotionVector<> m_inertia;
    MotionFunction_Recorder m_stiffnessMap;

    static const std::string m_meshFile;
    std::shared_ptr<motion::MotionTriangleMeshShape> m_trimesh_shape;
};

/// @} vehicle_模型s_kraz

}  // end namespace kraz
}  // end namespace vehicle
}  // end namespace motion

#endif
