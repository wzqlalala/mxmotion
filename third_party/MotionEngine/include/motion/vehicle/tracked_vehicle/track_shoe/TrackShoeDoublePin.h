#ifndef TRACK_SHOE_DOUBLE_PIN_H
#define TRACK_SHOE_DOUBLE_PIN_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/tracked_vehicle/track_shoe/TrackShoeDoublePinBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked_shoe
/// @{

/// Double-pin track shoe with central guide constructed with data from file (JSON format).
class MOTION_VEHICLE_API TrackShoeDoublePin : public MotionTrackShoeDoublePin {
  public:
    TrackShoeDoublePin(const std::string& filename);
    TrackShoeDoublePin(const rapidjson::Document& d);
    ~TrackShoeDoublePin() {}

    virtual GuidePinType GetType() const final override { return GuidePinType::CENTRAL_PIN; }

    /// 返回 height of the track shoe.
    virtual double GetHeight() const override { return m_shoe_height; }

    /// 返回 mass of the shoe body.
    virtual double GetShoeMass() const override { return m_shoe_mass; }
    /// 返回 moments of inertia of the shoe body.
    virtual const MotionVector<>& GetShoeInertia() const override { return m_shoe_inertia; }
    /// Return shoe length (distance between pins).
    virtual double GetShoeLength() const override { return m_shoe_length; }
    /// Return shoe width (separation between connectors).
    virtual double GetShoeWidth() const override { return m_shoe_width; }

    /// 返回 mass of a connector body.
    virtual double GetConnectorMass() const override { return m_connector_mass; }
    /// 返回 moments of inertia of a connector body.
    virtual const MotionVector<>& GetConnectorInertia() const override { return m_connector_inertia; }
    /// 返回 length of a connector body.
    virtual double GetConnectorLength() const override { return m_connector_length; }
    /// 返回 radius of a connector body.
    virtual double GetConnectorRadius() const override { return m_connector_radius; }
    /// 返回 width of a connector body (visualization only).
    virtual double GetConnectorWidth() const override { return m_connector_width; }

    /// 返回 location of the guiding pin center, expressed in the shoe reference frame.
    virtual MotionVector<> GetLateralContactPoint() const override { return m_pin_center; }

    /// Return contact geometry and material for interaction with terrain.
    virtual MotionVehicleGeometry GetGroundContactGeometry() const override { return m_ground_geometry; }

  private:
    virtual void Create(const rapidjson::Document& d) override;

    double m_shoe_mass;
    MotionVector<> m_shoe_inertia;
    double m_shoe_length;
    double m_shoe_width;
    double m_shoe_height;

    double m_connector_mass;
    MotionVector<> m_connector_inertia;
    double m_connector_radius;
    double m_connector_length;
    double m_connector_width;

    MotionVector<> m_pin_center;

    MotionVehicleGeometry m_ground_geometry;
};

/// @} vehicle_tracked_shoe

}  // end namespace vehicle
}  // end namespace motion

#endif
