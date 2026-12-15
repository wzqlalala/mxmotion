#ifndef MROLE_TMEASY_TIRE_H
#define MROLE_TMEASY_TIRE_H

#include "motion/vehicle/wheeled_vehicle/tire/TMeasyTireBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace mrole {

/// @addtogroup vehicle_模型s_mrole
/// @{

/// TMeasy tire 模型 for the mrole, for ON ROAD operation
class MOTION_MODELS_API mrole_TMeasyTire : public MotionTMeasyTire {
  public:
    mrole_TMeasyTire(const std::string& name);
    ~mrole_TMeasyTire() {}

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

/// TMeasy tire 模型 for the mrole, for OFFROAD operation on deformable soils
class MOTION_MODELS_API mrole_TMeasyTireSoil : public MotionTMeasyTire {
  public:
    mrole_TMeasyTireSoil(const std::string& name);
    ~mrole_TMeasyTireSoil() {}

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

/// TMeasy tire 模型 for the mrole, for OFFROAD operation on deformable sand
class MOTION_MODELS_API mrole_TMeasyTireSand : public MotionTMeasyTire {
  public:
    mrole_TMeasyTireSand(const std::string& name);
    ~mrole_TMeasyTireSand() {}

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

/// @} vehicle_模型s_mrole

}  // namespace mrole
}  // end namespace vehicle
}  // end namespace motion

#endif
