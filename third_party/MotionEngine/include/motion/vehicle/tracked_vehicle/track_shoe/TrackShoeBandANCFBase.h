#ifndef MOTION_TRACK_SHOE_BAND_ANCF_H
#define MOTION_TRACK_SHOE_BAND_ANCF_H

#include "motion/vehicle/tracked_vehicle/track_shoe/TrackShoeBand.h"

#include "motion/fea/ContactSurfaceMesh.h"
#include "motion/fea/ContactSurfaceNodeCloud.h"
#include "motion/fea/MaterialShellANCF.h"
#include "motion/fea/LinkDirFrame.h"
#include "motion/fea/LinkPointFrame.h"
#include "motion/fea/Mesh.h"
#include "motion/fea/NodeFEAbase.h"
#include "motion/assets/VisualShapeFEA.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked_shoe
/// @{

/// 基类 for a continuous band track shoe using an ANCFshell-based web.
/// (template definition)
class MOTION_VEHICLE_API MotionTrackShoeBandANCF : public MotionTrackShoeBand {
  public:
    enum class ElementType {
        ANCF_4,  ///< 4-node ANCF shell element
        ANCF_8   ///< 8-node ANCF shell element
    };

    MotionTrackShoeBandANCF(const std::string& name,                         ///< [in] name of the subsystem
                        ElementType element_type = ElementType::ANCF_4,  ///< [in] ANCF shell element type
                        bool constrain_curvature = false                 ///< [in] constrain curvature (ANCF_8 only)
    );

    virtual ~MotionTrackShoeBandANCF();

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "TrackShoeBandANCF"; }

    /// Get track tension at this track shoe.
    /// Return is the force due to the connections of this track shoe, expressed in the track shoe reference frame.
    virtual MotionVector<> GetTension() const override;

    /// Initialize this track shoe subsystem.
    /// The track shoe is created within the specified system and initialized at the specified location and orientation
    /// (expressed in the global frame). This version initializes the bodies of a CB rigid-link track shoe such that the
    /// center of the track shoe subsystem is at the specified location and all bodies have the specified orientation.
    virtual void Initialize(std::shared_ptr<MotionBodyAuxRef> 底盘,  ///< [in] 底盘 body
                            const MotionVector<>& location,             ///< [in] location relative to the 底盘 frame
                            const MotionQuaternion<>& rotation          ///< [in] orientation relative to the 底盘 frame
                            ) override;

    /// Add visualization assets for the track shoe subsystem.
    virtual void AddVisualizationAssets(VisualizationType vis) override;

    /// Remove visualization assets for the track shoe subsystem.
    virtual void RemoveVisualizationAssets() override final;

  protected:
    virtual void InitializeInertiaProperties() override;
    virtual void UpdateInertiaProperties() override;

    /// 获取 number of shell elements across the web length (from tread body to tread body).
    virtual int GetNumElementsLength() const = 0;

    /// 获取 number of shell elements across the web width (side to side).
    virtual int GetNumElementsWidth() const = 0;

    /// Get thickness of the inner steel layer.
    /// The rubber layer thicknesses are obtained from the total web thickness.
    virtual double GetSteelLayerThickness() const = 0;

  private:
    /// Connect this track shoe to the specified neighbor.
    /// This function must be called only after both track shoes have been initialized.
    virtual void Connect(std::shared_ptr<MotionTrackShoe> next,  ///< [in] neighbor track shoe
                         MotionTrackAssembly* assembly,          ///< [in] containing track assembly
                         MotionChassis* 底盘,                 ///< [in] associated 底盘
                         bool ccw                            ///< [in] track assembled in counter clockwise direction
                         ) override final;

    /// 设置 FEA mesh container to which this track shoe will add its nodes and elements.
    void SetWebMesh(std::shared_ptr<fea::MotionMesh> mesh);

    /// 设置 FEA layer material properties.
    void SetWebMeshProperties(std::shared_ptr<fea::MotionMaterialShellANCF> rubber_mat,
                              std::shared_ptr<fea::MotionMaterialShellANCF> steel_mat,
                              double angle_1,
                              double angle_2,
                              double angle_3,
                              double alpha);

    /// Initialize this track shoe system.
    /// This version specifies the locations and orientations of the tread body and of the web link bodies
    /// (relative to the 底盘 frame).
    void Initialize(std::shared_ptr<MotionBodyAuxRef> 底盘,          ///< [in] 底盘 body
                    const std::vector<MotionCoordsys<>>& component_pos  ///< [in] location & orientation of the shoe bodies
    );

    virtual void ExportComponentList(rapidjson::Document& jsonDocument) const override;

    virtual void Output(MotionVehicleOutput& database) const override;

    ElementType m_element_type;
    bool m_constrain_curvature;

    std::shared_ptr<fea::MotionMesh> m_web_mesh;  ///< FEA mesh (owned by containing track assembly)

    std::shared_ptr<fea::MotionMaterialShellANCF> m_rubber_mat;
    std::shared_ptr<fea::MotionMaterialShellANCF> m_steel_mat;
    double m_angle_1;
    double m_angle_2;
    double m_angle_3;
    double m_alpha;

    unsigned int m_starting_node_index;

    std::vector<std::shared_ptr<MotionLinkBase>> m_connections;  ///< constraints for connection to neighbor track shoe

    friend class MotionTrackAssemblyBandANCF;
};

/// Vector of continuous band ANCFshell-based track shoe subsystems.
typedef std::vector<std::shared_ptr<MotionTrackShoeBandANCF>> MotionTrackShoeBandANCFList;

/// @} vehicle_tracked_shoe

}  // end namespace vehicle
}  // end namespace motion

#endif
