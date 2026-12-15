#ifndef SPROCKET_DOUBLE_PIN_H
#define SPROCKET_DOUBLE_PIN_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/tracked_vehicle/sprocket/SprocketDoublePinBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked_sprocket
/// @{

/// Tracked vehicle double-pin sprocket model constructed with data from file (JSON format).
class MOTION_VEHICLE_API SprocketDoublePin : public MotionSprocketDoublePin {
  public:
    SprocketDoublePin(const std::string& filename);
    SprocketDoublePin(const rapidjson::Document& d);
    ~SprocketDoublePin() {}

    /// 获取 number of teeth of the gear.
    virtual int GetNumTeeth() const override { return m_num_teeth; }

    /// 获取 radius of the gear.
    /// This quantity is used during the automatic track assembly.
    virtual double GetAssemblyRadius() const override { return m_gear_RA; }

    /// 获取 addendum radius.
    /// This quantity is an average radius for sprocket-track engagement used to estimate longitudinal slip.
    virtual double GetAddendumRadius() const override { return m_gear_RT; }

    /// 返回 mass of the gear body.
    virtual double GetGearMass() const override { return m_gear_mass; }
    /// 返回 moments of inertia of the gear body.
    virtual const MotionVector<>& GetGearInertia() override { return m_gear_inertia; }
    /// 返回 inertia of the axle shaft.
    virtual double GetAxleInertia() const override { return m_axle_inertia; }
    /// 返回 distance between the two gear profiles.
    virtual double GetSeparation() const override { return m_separation; }

    /// 返回 radius of the addendum circle.
    virtual double GetOuterRadius() const override { return m_gear_RT; }
    /// 返回 radius of the (concave) tooth circular arc.
    virtual double GetArcRadius() const override { return m_gear_R; }
    /// Return height of arc center.
    virtual double GetArcCenterHeight() const override { return m_gear_C; }
    /// Return offset of arc center.
    virtual double GetArcCenterOffset() const override { return m_gear_W; }

    /// 返回 allowed backlash (play) before lateral contact with track shoes is enabled (to prevent detracking).
    virtual double GetLateralBacklash() const override { return m_lateral_backlash; }

  private:
    virtual void Create(const rapidjson::Document& d) override;

    /// Create the contact material consistent with the specified contact method.
    virtual void CreateContactMaterial(MotionContactMethod contact_method) override;

    /// Add visualization of the sprocket.
    virtual void AddVisualizationAssets(VisualizationType vis) override;

    int m_num_teeth;

    double m_gear_mass;
    MotionVector<> m_gear_inertia;
    double m_axle_inertia;
    double m_separation;

    double m_gear_RT;
    double m_gear_R;
    double m_gear_RA;
    double m_gear_C;
    double m_gear_W;

    double m_lateral_backlash;

    bool m_has_mesh;
    std::string m_meshFile;

    MotionContactMaterialData m_mat_info;
};

/// @} vehicle_tracked_sprocket

}  // end namespace vehicle
}  // end namespace motion

#endif
