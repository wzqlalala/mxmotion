#ifndef FEA_TIRE_H
#define FEA_TIRE_H

#include "motion/vehicle/wheeled_vehicle/tire/FEATireBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_tire
/// @{

/// Co-rotational FEA tire constructed with data from file (JSON format).
class MOTION_VEHICLE_API FEATire : public MotionFEATire {
  public:
    FEATire(const std::string& filename);
    FEATire(const rapidjson::Document& d);
    ~FEATire() {}

    /// 获取 tire radius.
    virtual double GetRadius() const override { return m_tire_radius; }
    /// 获取 rim radius (inner tire radius).
    virtual double GetRimRadius() const override { return m_rim_radius; }
    /// 获取 tire width.
    virtual double GetWidth() const override { return m_rim_width; }
    /// 获取 default tire pressure.
    virtual double GetDefaultPressure() const override { return m_default_pressure; }

    /// Return list of internal nodes.
    /// These nodes define the mesh surface over which pressure loads are applied.
    virtual std::vector<std::shared_ptr<fea::MotionNodeFEAbase>> GetInternalNodes() const override;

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

    double m_default_pressure;

    std::shared_ptr<fea::MotionContinuumElastic> m_material;
    std::string m_input_file;

    std::map<std::string, std::vector<std::shared_ptr<fea::MotionNodeFEAbase>>> m_node_sets;

    MotionContactMaterialData m_mat_info;
};

/// @} vehicle_wheeled_tire

}  // end namespace vehicle
}  // end namespace motion

#endif
