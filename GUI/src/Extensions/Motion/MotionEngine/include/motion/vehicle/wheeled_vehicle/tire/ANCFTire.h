#ifndef ANCF_TIRE_H
#define ANCF_TIRE_H

#include "motion/fea/ElementShellANCF_3423.h"
#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/tire/ANCFTireBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_tire
/// @{

/// ANCF tire constructed with data from file (JSON format).
class MOTION_VEHICLE_API ANCFTire : public MotionANCFTire {
  public:
    ANCFTire(const std::string& filename);
    ANCFTire(const rapidjson::Document& d);
    ~ANCFTire() {}

    /// 获取 tire radius.
    virtual double GetRadius() const override { return m_tire_radius; }
    /// 获取 rim radius (inner tire radius).
    virtual double GetRimRadius() const override { return m_rim_radius; }
    /// 获取 tire width.
    virtual double GetWidth() const override { return m_rim_width; }
    /// 获取 default tire pressure.
    virtual double GetDefaultPressure() const override { return m_default_pressure; }

    /// Return list of nodes connected to the rim.
    virtual std::vector<std::shared_ptr<fea::MotionNodeFEAbase>> GetConnectedNodes() const override { return m_rim_nodes; }

    /// Create the FEA nodes and elements.
    /// The wheel rotational axis is assumed to be the Y axis.
    virtual void CreateMesh(const MotionFrameMoving<>& wheel_frame,  ///< frame of associated wheel
                            VehicleSide side                     ///< left/right vehicle side
                            ) override;

  private:
    void ProcessJSON(const rapidjson::Document& d);
    virtual void CreateContactMaterial() override;

    bool m_ANCF8;

    double m_tire_radius;
    double m_rim_radius;
    double m_rim_width;

    int m_div_circumference;

    double m_alpha;
    double m_default_pressure;

    std::vector<std::shared_ptr<fea::MotionMaterialShellANCF>> m_materials;

    Section m_bead;
    Section m_sidewall;
    Section m_tread;

    std::vector<std::shared_ptr<fea::MotionNodeFEAbase>> m_rim_nodes;

    unsigned int m_num_points;
    std::vector<double> m_profile_t;
    std::vector<double> m_profile_x;
    std::vector<double> m_profile_y;

    MotionContactMaterialData m_mat_info;
};

/// @} vehicle_wheeled_tire

}  // end namespace vehicle
}  // end namespace motion

#endif
