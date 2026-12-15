#ifndef PACEJKA_TIRE_H
#define PACEJKA_TIRE_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/tire/PacejkaTireBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_tire
/// @{

/// Pacejka tire constructed with data from file (JSON format).
class MOTION_VEHICLE_API PacejkaTire : public MotionPacejkaTire {
  public:
    PacejkaTire(const std::string& filename);
    PacejkaTire(const rapidjson::Document& d);
    ~PacejkaTire() {}

    virtual double GetTireMass() const override { return m_mass; }
    virtual MotionVector<> GetTireInertia() const override { return m_inertia; }

    virtual void AddVisualizationAssets(VisualizationType vis) override;
    virtual void RemoveVisualizationAssets() override final;

  private:
    virtual void Create(const rapidjson::Document& d) override;

    double m_mass;
    MotionVector<> m_inertia;

    bool m_has_mesh;
    std::string m_meshFile_left;
    std::string m_meshFile_right;
    std::shared_ptr<MotionTriangleMeshShape> m_trimesh_shape;
};

/// @} vehicle_wheeled_tire

}  // end namespace vehicle
}  // end namespace motion

#endif
