#ifndef UAZBUS_TMEASY_TIRE_H
#define UAZBUS_TMEASY_TIRE_H

#include "motion/vehicle/wheeled_vehicle/tire/TMeasyTireBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace uaz {

/// @addtogroup vehicle_模型s_uaz
/// @{

/// TMeasy tire 模型 for the UAZBUS (front)
class MOTION_MODELS_API UAZBUS_TMeasyTireFront : public MotionTMeasyTire {
  public:
    UAZBUS_TMeasyTireFront(const std::string& name);
    ~UAZBUS_TMeasyTireFront() {}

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

/// TMeasy tire 模型 for the UAZBUS (front)
class MOTION_MODELS_API UAZBUS_TMeasyTireRear : public MotionTMeasyTire {
  public:
    UAZBUS_TMeasyTireRear(const std::string& name);
    ~UAZBUS_TMeasyTireRear() {}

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

/// @} vehicle_模型s_uaz

}  // end namespace uaz
}  // end namespace vehicle
}  // end namespace motion

#endif
