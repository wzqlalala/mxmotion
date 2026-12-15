#ifndef FEDA_PAC02_TIRE_H
#define FEDA_PAC02_TIRE_H

#include "motion/assets/TriangleMeshShape.h"

#include "motion/vehicle/wheeled_vehicle/tire/Pac02TireBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace feda {

/// @addtogroup vehicle_模型s_feda
/// @{

/// PAC02 tire 模型 for the FEDA vehicle.
class MOTION_MODELS_API FEDA_Pac02Tire : public MotionPac02Tire {
  public:
    FEDA_Pac02Tire(const std::string& name, unsigned int pressure_level = 2);
    ~FEDA_Pac02Tire() {}

    virtual double GetNormalStiffnessForce(double depth) const override;
    virtual double GetNormalDampingForce(double depth, double velocity) const override {
        return m_PacCoeff.Kz * velocity;
    }

    virtual double GetTireMass() const override { return m_mass; }
    virtual MotionVector<> GetTireInertia() const override { return m_inertia; }

    virtual double GetVisualizationWidth() const override { return m_PacCoeff.width; }

    virtual void SetPac02Params() override;

    virtual void AddVisualizationAssets(VisualizationType vis) override;
    virtual void RemoveVisualizationAssets() override final;

    void SetPressureLevel(unsigned int p_level) { m_tire_inflation_pressure_level = p_level; }

  private:
    static const double m_mass;
    static const MotionVector<> m_inertia;
    MotionFunction_Recorder m_vert_map;
    bool m_use_vert_map;
    MotionFunction_Recorder m_bott_map;
    bool m_use_bott_map;
    unsigned int m_tire_inflation_pressure_level;

    static const std::string m_meshFile_left;
    static const std::string m_meshFile_right;
    std::shared_ptr<MotionTriangleMeshShape> m_trimesh_shape;

    void SetParametersLevel1();
    void SetParametersLevel2();
    void SetParametersLevel3();
    void SetParametersLevel4();
};

/// @} vehicle_模型s_hmmwv

}  // namespace feda
}  // end namespace vehicle
}  // end namespace motion

#endif
