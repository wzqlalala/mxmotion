#ifndef TRACK_SHOE_BAND_ANCF_H
#define TRACK_SHOE_BAND_ANCF_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/tracked_vehicle/track_shoe/TrackShoeBandANCFBase.h"

#include "motion/third_party/rapidjson/document.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked_shoe
/// @{

/// Band-ANCF track shoe with central guide constructed with data from file (JSON format).
class MOTION_VEHICLE_API TrackShoeBandANCF : public MotionTrackShoeBandANCF {
  public:
    TrackShoeBandANCF(const std::string& filename);
    TrackShoeBandANCF(const rapidjson::Document& d);
    ~TrackShoeBandANCF() {}

    virtual GuidePinType GetType() const final override { return GuidePinType::CENTRAL_PIN; }

    /// 返回 height of the track shoe.
    virtual double GetHeight() const override { return m_shoe_height; }

    /// 返回 mass of the tread body.
    virtual double GetTreadMass() const override { return m_tread_mass; }

    /// 返回 mass of the web.
    /// This will be equally distributed over the specified number of web segments.
    virtual double GetWebMass() const override { return m_web_mass; }

    /// 返回 moments of inertia of the tread body.
    virtual const MotionVector<>& GetTreadInertia() const override { return m_tread_inertias; }

    /// 返回 moments of inertia of the web.
    /// These will be distributed over the specified number of web segments.
    virtual const MotionVector<>& GetWebInertia() const override { return m_web_inertias; }

    /// 返回 dimensions of the contact box for the guiding pin.
    /// Note that this is for contact with wheels, idler, and ground only.
    /// This contact geometry does not affect contact with the sprocket.
    virtual const MotionVector<>& GetGuideBoxDimensions() const override { return m_guide_box_dims; }

    /// 返回 offset (in X direction) of the guiding pin.
    virtual double GetGuideBoxOffsetX() const override { return m_guide_box_offset_x; }

    /// Return belt geometry parameters
    virtual double GetBeltWidth() const override { return m_belt_width; }

    /// 返回 length of the flat tip of the tread tooth tip (in the X direction)
    virtual double GetToothTipLength() const override { return m_tooth_tip_length; }
    /// 返回 length of the base of the tread tooth (in the X direction) where the tooth circular profile ends
    virtual double GetToothBaseLength() const override { return m_tooth_base_length; }
    /// 返回 width of the one of the tooth profile sections of the tread tooth (in the Y direction)
    virtual double GetToothWidth() const override { return m_tooth_width; }
    /// 返回 height from the base to the tip of the tread tooth profile (in the Z direction)
    virtual double GetToothHeight() const override { return m_tooth_height; }
    /// 返回 radius of the tooth profile arc that connects the tooth tip and base lines
    virtual double GetToothArcRadius() const override { return m_tooth_arc_radius; }

    /// 返回 combined length of all of the web sections (in the X direction)
    virtual double GetWebLength() const override { return m_web_length; }
    /// 返回 thickness of the web section (in the Z direction)
    virtual double GetWebThickness() const override { return m_web_thickness; }

    /// 获取 number of shell elements across the web length (from tread body to tread body).
    virtual int GetNumElementsLength() const override { return m_num_elements_length; }

    /// 获取 number of shell elements across the web width (side to side).
    virtual int GetNumElementsWidth() const override { return m_num_elements_width; }

    /// Get thickness of the inner steel layer.
    /// The rubber layer thicknesses are obtained from the total web thickness.
    virtual double GetSteelLayerThickness() const override { return m_steel_thickness; }

    /// 返回 length of the tread below the web area (in the X direction, tread pad for ground contact)
    virtual double GetTreadLength() const override { return m_tread_length; }
    /// 返回 thickness of the tread below the web area (tread pad for ground contact)
    virtual double GetTreadThickness() const override { return m_tread_thickness; }

    /// Specify the name assigned to the procedurally-generated tread body visualization mesh.
    virtual const std::string& GetTreadVisualizationMeshName() const override { return m_tread_meshName; }

  private:
    virtual void Create(const rapidjson::Document& d) override;

    /// Add visualization assets for the idler subsystem.
    virtual void AddVisualizationAssets(VisualizationType vis) override;

    double m_tread_mass;
    MotionVector<> m_tread_inertias;

    double m_web_mass;
    MotionVector<> m_web_inertias;

    double m_shoe_height;

    double m_belt_width;
    double m_tooth_width;
    double m_tooth_tip_length;
    double m_tooth_base_length;
    double m_tooth_height;
    double m_tooth_arc_radius;
    double m_web_length;
    double m_web_thickness;
    double m_steel_thickness;
    double m_tread_length;
    double m_tread_thickness;

    MotionVector<> m_guide_box_dims;
    double m_guide_box_offset_x;

    int m_num_elements_length;
    int m_num_elements_width;

    bool m_has_mesh;               // OBJ file provided
    std::string m_meshFile;        // name of OBJ file with tread visualization mesh
    std::string m_tread_meshName;  // name for procedurally-generated tread visualization mesh
};

/// @} vehicle_tracked_shoe

}  // end namespace vehicle
}  // end namespace motion

#endif
