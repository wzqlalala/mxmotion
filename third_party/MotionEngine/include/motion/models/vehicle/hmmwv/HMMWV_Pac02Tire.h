#ifndef HMMWV_PAC02_TIRE_H
#define HMMWV_PAC02_TIRE_H

#include "motion/vehicle/wheeled_vehicle/tire/Pac02TireBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace hmmwv {

/// @addtogroup vehicle_模型s_hmmwv
/// @{

/// PAC89 tire 模型 for the HMMWV vehicle.
class MOTION_MODELS_API HMMWV_Pac02Tire : public MotionPac02Tire {
  public:
    HMMWV_Pac02Tire(const std::string& name);
    ~HMMWV_Pac02Tire() {}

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

  private:
    static const double m_mass;
    static const MotionVector<> m_inertia;

    MotionFunction_Recorder m_vert_map;
    bool m_use_vert_map;

    MotionFunction_Recorder m_bott_map;
    bool m_use_bott_map;

    static const std::string m_meshFile_left;
    static const std::string m_meshFile_right;
    std::shared_ptr<MotionTriangleMeshShape> m_trimesh_shape;
};

/// @} vehicle_模型s_hmmwv

}  // end namespace hmmwv
}  // end namespace vehicle
}  // end namespace motion

#endif
