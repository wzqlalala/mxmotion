#ifndef TRACK_SHOE_SINGLE_PIN_H
#define TRACK_SHOE_SINGLE_PIN_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/tracked_vehicle/track_shoe/TrackShoeSinglePinBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked_shoe
/// @{

/// Single-pin track shoe with central guide constructed with data from file (JSON format).
class MOTION_VEHICLE_API TrackShoeSinglePin : public MotionTrackShoeSinglePin {
  public:
    TrackShoeSinglePin(const std::string& filename);
    TrackShoeSinglePin(const rapidjson::Document& d);
    ~TrackShoeSinglePin() {}

    virtual GuidePinType GetType() const final override { return GuidePinType::CENTRAL_PIN; }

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
    virtual void Create(const rapidjson::Document& d) override;

    double m_shoe_height;
    double m_shoe_pitch;
    double m_shoe_mass;
    MotionVector<> m_shoe_inertia;

    double m_cyl_radius;
    double m_front_cyl_loc;
    double m_rear_cyl_loc;

    MotionVector<> m_pin_center;

    MotionVehicleGeometry m_ground_geometry;
};

/// @} vehicle_tracked_shoe

}  // end namespace vehicle
}  // end namespace motion

#endif
