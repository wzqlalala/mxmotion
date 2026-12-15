#ifndef MARDER_TRACK_SHOE_SINGLE_PIN_H
#define MARDER_TRACK_SHOE_SINGLE_PIN_H

#include <string>

#include "motion/vehicle/SubsysDefs.h"
#include "motion/vehicle/tracked_vehicle/track_shoe/TrackShoeSinglePinBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace marder {

/// @addtogroup vehicle_模型s_marder
/// @{

/// Single-pin track shoe subsystem for the Marder vehicle.
class MOTION_MODELS_API Marder_TrackShoeSinglePin : public MotionTrackShoeSinglePin {
  public:
    Marder_TrackShoeSinglePin(const std::string& name);
    ~Marder_TrackShoeSinglePin() {}

    /// 返回 type of track shoe (guiding pin).
    /// A derived class must specify the type of track shoe (which must be
    /// consistent with the idler and road wheels in the containing track assembly).
    virtual GuidePinType GetType() const override { return GuidePinType::CENTRAL_PIN; }
    /// 返回 height of the track shoe.
    virtual double GetHeight() const override { return m_shoe_height; }
    /// 返回 pitch length of the track shoe.
    /// This quantity must agree with the pitch of the sprocket gear.
    virtual double GetPitch() const override { return m_shoe_pitch; }

    /// 返回 mass of the shoe body.
    virtual double GetShoeMass() const override { return m_shoe_mass; }
    /// 返回 moments of inertia of the shoe body.
    virtual const MotionVector<>& GetShoeInertia() const override { return m_shoe_inertia; }

    /// 返回 location of the front contact cylinder.
    virtual double GetFrontCylinderLoc() const override { return m_front_cyl_loc; }
    /// 返回 location of the rear contact cylinder.
    virtual double GetRearCylinderLoc() const override { return m_rear_cyl_loc; }
    /// 返回 radius of the contact cylinders.
    virtual double GetCylinderRadius() const override { return m_cyl_radius; }

    /// 返回 location of the guiding pin center, expressed in the shoe reference frame.
    virtual MotionVector<> GetLateralContactPoint() const override { return m_pin_center; }

    /// Return contact geometry and material for interaction with terrain.
    virtual MotionVehicleGeometry GetGroundContactGeometry() const override { return m_ground_geometry; }

  private:
    static const double m_shoe_height;
    static const double m_shoe_pitch;
    static const double m_shoe_mass;
    static const MotionVector<> m_shoe_inertia;

    static const double m_cyl_radius;
    static const double m_front_cyl_loc;
    static const double m_rear_cyl_loc;

    static const MotionVector<> m_pin_center;

    MotionVehicleGeometry m_ground_geometry;
};

/// @} vehicle_模型s_marder

}  // namespace marder
}  // end namespace vehicle
}  // end namespace motion

#endif
