#ifndef REISSNER_TIRE_H
#define REISSNER_TIRE_H

#include "motion/fea/ElementShellReissner4.h"
#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/tire/ReissnerTireBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_tire
/// @{

/// Tire with Reissner shells, constructed with data from file (JSON format).
class MOTION_VEHICLE_API ReissnerTire : public MotionReissnerTire {
  public:
    ReissnerTire(const std::string& filename);
    ReissnerTire(const rapidjson::Document& d);
    ~ReissnerTire() {}

    /// 获取 tire radius.
    virtual double GetRadius() const override { return m_tire_radius; }
    /// 获取 rim radius (inner tire radius).
    virtual double GetRimRadius() const override { return m_rim_radius; }
    /// 获取 tire width.
    virtual double GetWidth() const override { return m_rim_width; }
    /// 获取 default tire pressure.
    virtual double GetDefaultPressure() const override { return m_default_pressure; }

    /// Return list of nodes connected to the rim.
    virtual std::vector<std::shared_ptr<fea::MotionNodeFEAbase>> GetConnectedNodes() const override;

    /// Create the FEA nodes and elements.
    /// The wheel rotational axis is assumed to be the Y axis.
    virtual void CreateMesh(const MotionFrameMoving<>& wheel_frame,  ///< frame of associated wheel
                            VehicleSide side                     ///< left/right vehicle side
                            ) override;

  private:
    void ProcessJSON(const rapidjson::Document& d);
    virtual void CreateContactMaterial() override;

    double m_tire_radius;
    double m_rim_radius;
    double m_rim_width;

    int m_div_circumference;
    int m_div_width;

    double m_alpha;
    double m_default_pressure;

    std::vector<std::shared_ptr<fea::MotionMaterialShellReissner>> m_materials;

    double lugs_young;
    double lugs_poisson;
    double lugs_density;
    double lugs_damping;

    unsigned int m_num_elements_bead;
    unsigned int m_num_layers_bead;
    std::vector<double> m_layer_thickness_bead;
    std::vector<double> m_ply_angle_bead;
    std::vector<int> m_material_id_bead;

    unsigned int m_num_elements_sidewall;
    unsigned int m_num_layers_sidewall;
    std::vector<double> m_layer_thickness_sidewall;
    std::vector<double> m_ply_angle_sidewall;
    std::vector<int> m_material_id_sidewall;

    unsigned int m_num_elements_tread;
    unsigned int m_num_layers_tread;
    std::vector<double> m_layer_thickness_tread;
    std::vector<double> m_ply_angle_tread;
    std::vector<int> m_material_id_tread;

    unsigned int m_num_points;
    std::vector<double> m_profile_t;
    std::vector<double> m_profile_x;
    std::vector<double> m_profile_y;

    unsigned int m_num_lugs_copies;
    unsigned int m_num_lugs;
    std::vector<std::vector<double>> m_lugs_ua;
    std::vector<std::vector<double>> m_lugs_ub;
    std::vector<std::vector<double>> m_lugs_va;
    std::vector<std::vector<double>> m_lugs_vb;
    std::vector<std::vector<double>> m_lugs_ha;
    std::vector<std::vector<double>> m_lugs_hb;

    MotionContactMaterialData m_mat_info;
};

/// @} vehicle_wheeled_tire

}  // end namespace vehicle
}  // end namespace motion

#endif
