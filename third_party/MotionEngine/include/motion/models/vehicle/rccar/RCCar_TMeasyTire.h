#ifndef RCCAR_TMEASY_TIRE_H
#define RCCAR_TMEASY_TIRE_H

#include "motion/vehicle/wheeled_vehicle/tire/TMeasyTireBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace rccar {

/// @addtogroup vehicle_模型s_rccar
/// @{

/// TMeasy tire 模型 for the RCCAR.
class MOTION_MODELS_API RCCar_TMeasyTire : public MotionTMeasyTire {
  public:
    RCCar_TMeasyTire(const std::string& name);
    ~RCCar_TMeasyTire() {}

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

    static const std::string m_meshFile_left;
    static const std::string m_meshFile_right;
    std::shared_ptr<MotionTriangleMeshShape> m_trimesh_shape;
};

/// @} vehicle_模型s_rccar

}  // end namespace rccar
}  // end namespace vehicle
}  // end namespace motion

#endif
