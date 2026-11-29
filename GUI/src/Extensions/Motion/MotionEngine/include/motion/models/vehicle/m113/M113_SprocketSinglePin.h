#ifndef M113_SPROCKET_SINGLE_PIN_H
#define M113_SPROCKET_SINGLE_PIN_H

#include <string>

#include "motion/vehicle/SubsysDefs.h"
#include "motion/vehicle/VehicleModelData.h"
#include "motion/vehicle/tracked_vehicle/sprocket/SprocketSinglePinBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace m113 {

/// @addtogroup vehicle_模型s_m113
/// @{

/// M113 sprocket subsystem, suitable for interaction with single-pin track shoes (base class).
class MOTION_MODELS_API M113_SprocketSinglePin : public MotionSprocketSinglePin {
  public:
    virtual ~M113_SprocketSinglePin() {}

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
    /// 返回 radius of the tooth arc centers.
    virtual double GetArcCentersRadius() const override { return m_gear_RC; }

    /// 返回 allowed backlash (play) before lateral contact with track shoes is enabled (to prevent detracking).
    virtual double GetLateralBacklash() const override { return m_lateral_backlash; }

  protected:
    M113_SprocketSinglePin(const std::string& name);

    /// Create the contact material consistent with the specified contact method.
    virtual void CreateContactMaterial(MotionContactMethod contact_method) override;

    /// Add visualization of the sprocket.
    virtual void AddVisualizationAssets(VisualizationType vis) override;

    virtual std::string GetMeshFile() const = 0;

    static const int m_num_teeth;

    static const double m_gear_mass;
    static const MotionVector<> m_gear_inertia;
    static const double m_axle_inertia;
    static const double m_separation;

    // Gear profile data
    static const double m_gear_RT;
    static const double m_gear_RC;
    static const double m_gear_R;
    static const double m_gear_RA;

    static const double m_lateral_backlash;
};

/// M113 sprocket subsystem, suitable for interaction with single-pin track shoes (left side).
class MOTION_MODELS_API M113_SprocketSinglePinLeft : public M113_SprocketSinglePin {
  public:
    M113_SprocketSinglePinLeft() : M113_SprocketSinglePin("M113_SprocketLeft") {}
    ~M113_SprocketSinglePinLeft() {}

    virtual std::string GetMeshFile() const override { return GetDataFile(m_meshFile); }

  private:
    static const std::string m_meshFile;
};

/// M113 sprocket subsystem, suitable for interaction with single-pin track shoes (right side).
class MOTION_MODELS_API M113_SprocketSinglePinRight : public M113_SprocketSinglePin {
  public:
    M113_SprocketSinglePinRight() : M113_SprocketSinglePin("M113_SprocketRight") {}
    ~M113_SprocketSinglePinRight() {}

    virtual std::string GetMeshFile() const override { return GetDataFile(m_meshFile); }

  private:
    static const std::string m_meshFile;
};

/// @} vehicle_模型s_m113

}  // end namespace m113
}  // end namespace vehicle
}  // end namespace motion

#endif
