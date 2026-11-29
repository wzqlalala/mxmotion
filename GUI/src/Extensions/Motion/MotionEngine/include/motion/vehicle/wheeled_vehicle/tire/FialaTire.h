#ifndef FIALA_TIRE_H
#define FIALA_TIRE_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/tire/FialaTireBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_tire
/// @{

/// Fiala tire constructed with data from file (JSON format).
class MOTION_VEHICLE_API FialaTire : public MotionFialaTire {
  public:
    FialaTire(const std::string& filename);
    FialaTire(const rapidjson::Document& d);
    ~FialaTire();

    virtual double GetNormalStiffnessForce(double depth) const override;
    virtual double GetNormalDampingForce(double depth, double velocity) const override;

    virtual void SetFialaParams() override {}
    virtual double GetTireMass() const override { return m_mass; }
    virtual MotionVector<> GetTireInertia() const override { return m_inertia; }

    virtual double GetVisualizationWidth() const override { return m_visualization_width; }

    virtual void AddVisualizationAssets(VisualizationType vis) override;
    virtual void RemoveVisualizationAssets() override final;

  private:
    virtual void Create(const rapidjson::Document& d) override;

    bool m_has_vert_table;
    MotionFunction_Recorder m_vert_map;
    double m_max_depth;
    double m_max_val;
    double m_slope;

    double m_normalStiffness;
    double m_normalDamping;

    double m_mass;
    MotionVector<> m_inertia;

    bool m_has_mesh;
    std::string m_meshFile_left;
    std::string m_meshFile_right;
    std::shared_ptr<MotionTriangleMeshShape> m_trimesh_shape;

    double m_visualization_width;
};

/// @} vehicle_wheeled_tire

}  // end namespace vehicle
}  // end namespace motion

#endif
