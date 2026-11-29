#ifndef MOTION_TRACK_SHOE_SEGMENTED_H
#define MOTION_TRACK_SHOE_SEGMENTED_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/SubsysDefs.h"

#include "motion/vehicle/tracked_vehicle/TrackShoe.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked_shoe
/// @{

/// 基类 for segmented track shoes.
/// These are track shoes modeled with one or more rigid bodies connected through joints and/or bushings.
class MOTION_VEHICLE_API MotionTrackShoeSegmented : public MotionTrackShoe {
  public:
    virtual ~MotionTrackShoeSegmented() {}

    /// 获取 contact material for the track shoe part interacting with the sprocket.
    std::shared_ptr<MotionMaterialSurface> GetSprocketContactMaterial() const { return m_shoe_sprk_material; }

  protected:
    MotionTrackShoeSegmented(const std::string& name);

    /// Initialize this track shoe subsystem.
    virtual void Initialize(std::shared_ptr<MotionBodyAuxRef> 底盘,  ///< [in] 底盘 body
                            const MotionVector<>& location,             ///< [in] location relative to the 底盘 frame
                            const MotionQuaternion<>& rotation          ///< [in] orientation relative to the 底盘 frame
                            ) override;

    /// Activate or deactivate the RSDA elements used to model track bending stiffness.
    virtual void EnableTrackBendingStiffness(bool val) = 0;

    /// Add visualization assets for the track shoe subsystem.
    virtual void AddVisualizationAssets(VisualizationType vis) override;

    /// Remove visualization assets for the track shoe subsystem.
    virtual void RemoveVisualizationAssets() override;

    MotionVehicleGeometry m_geometry;             ///< collection of visualization and collision shapes
    MotionContactMaterialData m_shoe_sprk_minfo;  ///< data for contact material for shoe shape contacting sprocket

  private:
    std::shared_ptr<MotionMaterialSurface> m_shoe_sprk_material;  ///< contact material for shoe shape contacting sprocket

    friend class MotionTrackAssemblySegmented;
};

/// @} vehicle_tracked_shoe

}  // end namespace vehicle
}  // end namespace motion

#endif
