#ifndef PAC89_TIRE_H
#define PAC89_TIRE_H


#include "motion/vehicle/wheeled_vehicle/tire/Pac89TireBase.h"
#include "motion/vehicle/ApiVehicle.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_tire
/// @{

/// PAC89 轮胎模型 from JSON file.
class MOTION_VEHICLE_API Pac89Tire : public MotionPac89Tire {
  public:
    Pac89Tire(const std::string& filename);
    Pac89Tire(const rapidjson::Document& d);
    ~Pac89Tire() {}

    virtual double GetNormalStiffnessForce(double depth) const override {
        if (m_has_vert_table) {
            return m_vert_map.Get_y(depth);
        } else {
            return m_normalStiffness * depth;
        }
    }
    virtual double GetNormalDampingForce(double depth, double velocity) const override {
        return m_normalDamping * velocity;
    }

    virtual double GetTireMass() const override { return m_mass; }
    virtual MotionVector<> GetTireInertia() const override { return m_inertia; }

    virtual double GetVisualizationWidth() const override { return m_visualization_width; }

    virtual void SetPac89Params() override { m_measured_side = LEFT; }

    virtual void AddVisualizationAssets(VisualizationType vis) override;
    virtual void RemoveVisualizationAssets() override final;

  private:
    virtual void Create(const rapidjson::Document& d) override;

    double m_normalStiffness;
    double m_normalDamping;
    double m_mass;
    MotionVector<> m_inertia;
    bool m_has_mesh;
    bool m_has_vert_table;
    MotionFunction_Recorder m_vert_map;

    double m_visualization_width;
    std::string m_meshFile_left;
    std::string m_meshFile_right;
    std::shared_ptr<MotionTriangleMeshShape> m_trimesh_shape;
};

/// @} vehicle_wheeled_tire

}  // namespace vehicle
}  // end namespace motion

#endif
