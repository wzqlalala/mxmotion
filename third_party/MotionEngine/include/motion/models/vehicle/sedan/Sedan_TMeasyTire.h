#ifndef SEDAN_TMEASY_TIRE_H
#define SEDAN_TMEASY_TIRE_H

#include "motion/vehicle/wheeled_vehicle/tire/TMeasyTireBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace sedan {

/// @addtogroup vehicle_模型s_sedan
/// @{

/// TMeasy tire 模型 for the Sedan vehicle.
class MOTION_MODELS_API Sedan_TMeasyTire : public MotionTMeasyTire {
  public:
    Sedan_TMeasyTire(const std::string& name);
    ~Sedan_TMeasyTire() {}

    virtual double GetVisualizationWidth() const override { return m_width; }

    virtual void SetTMeasyParams() override;
    virtual double GetTireMass() const override { return m_mass; }
    virtual MotionVector<> GetTireInertia() const override { return m_inertia; }

    virtual void AddVisualizationAssets(VisualizationType vis) override;
    virtual void RemoveVisualizationAssets() override final;

    void GenerateCharacteristicPlots(const std::string& dirname);

  private:
    static const double m_mass;
    static const MotionVector<> m_inertia;
    MotionFunction_Recorder m_stiffnessMap;

    static const std::string m_meshFile;
    std::shared_ptr<MotionTriangleMeshShape> m_trimesh_shape;
};

/// @} vehicle_模型s_sedan

}  // end namespace sedan
}  // end namespace vehicle
}  // end namespace motion

#endif
