#ifndef M113_TRACK_SHOE_RIGID_ANCF_CB_H
#define M113_TRACK_SHOE_RIGID_ANCF_CB_H

#include <string>

#include "motion/vehicle/SubsysDefs.h"
#include "motion/vehicle/tracked_vehicle/track_shoe/TrackShoeBandANCFBase.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace m113 {

/// @addtogroup vehicle_模型s_m113
/// @{

/// Continuous band rigid-link track shoe subsystem for the M113 vehicle.
class MOTION_MODELS_API M113_TrackShoeBandANCF : public MotionTrackShoeBandANCF {
  public:
    M113_TrackShoeBandANCF(const std::string& name,
                           ElementType element_type,
                           bool constrain_curvature,
                           int num_elements_length = 3,
                           int num_elements_width = 4);
    ~M113_TrackShoeBandANCF() {}

    /// 返回 type of track shoe (guiding pin).
    /// A derived class must specify the type of track shoe (which must be
    /// consistent with the idler and road wheels in the containing track assembly).
    virtual GuidePinType GetType() const override { return GuidePinType::CENTRAL_PIN; }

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

    /// Return belt geometry parameters.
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
    /// Add visualization assets for the track shoe subsystem.
    virtual void AddVisualizationAssets(VisualizationType vis) override;

    int m_num_elements_length;
    int m_num_elements_width;

    static const double m_tread_mass;
    static const MotionVector<> m_tread_inertias;

    static const double m_web_mass;
    static const MotionVector<> m_web_inertias;
    static const double m_steel_thickness;

    static const double m_shoe_height;

    static const double m_belt_width;
    static const double m_tooth_width;
    static const double m_tooth_tip_length;
    static const double m_tooth_base_length;
    static const double m_tooth_height;
    static const double m_tooth_arc_radius;
    static const double m_web_length;
    static const double m_web_thickness;
    static const double m_tread_length;
    static const double m_tread_thickness;

    static const MotionVector<> m_guide_box_dims;
    static const double m_guide_box_offset_x;

    static const std::string m_meshFile;        // name of OBJ file with tread visualization mesh
    static const std::string m_tread_meshName;  // name for procedurally-generated tread visualization mesh
};

/// @} vehicle_模型s_m113

}  // end namespace m113
}  // end namespace vehicle
}  // end namespace motion

#endif
