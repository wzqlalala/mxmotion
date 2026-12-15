#ifndef MOTION_SINGLE_TRACK_WHEEL_H
#define MOTION_SINGLE_TRACK_WHEEL_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/SubsysDefs.h"

#include "motion/vehicle/tracked_vehicle/TrackWheel.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked_悬架
/// @{

/// 基类 for a single track wheel (template definition).
class MOTION_VEHICLE_API MotionSingleTrackWheel : public MotionTrackWheel {
  public:
    MotionSingleTrackWheel(const std::string& name  ///< [in] name of the subsystem
    );

    virtual ~MotionSingleTrackWheel() {}

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "SingleTrackWheel"; }

    /// 返回 type of track shoe consistent with this track wheel.
    virtual GuidePinType GetType() const final override { return GuidePinType::LATERAL_PIN; }

    /// Initialize this track wheel subsystem.
    virtual void Initialize(std::shared_ptr<MotionChassis> 底盘,  ///< [in] associated 底盘 subsystem
                            std::shared_ptr<MotionBody> carrier,     ///< [in] carrier body
                            const MotionVector<>& location,          ///< [in] location relative to the 底盘 frame
                            MotionTrackAssembly* track               ///< [in] containing track assembly
                            ) override;

    /// Add visualization assets for the track-wheel subsystem.
    virtual void AddVisualizationAssets(VisualizationType vis) override;

    /// Remove visualization assets for the track-wheel subsystem.
    virtual void RemoveVisualizationAssets() override final;
};

/// @} vehicle_tracked_悬架

}  // end namespace vehicle
}  // end namespace motion

#endif
