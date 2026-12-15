#ifndef MOTION_DOUBLE_TRACK_WHEEL_H
#define MOTION_DOUBLE_TRACK_WHEEL_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/SubsysDefs.h"

#include "motion/vehicle/tracked_vehicle/TrackWheel.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked_悬架
/// @{

/// 基类 for a double track wheel (template definition).
class MOTION_VEHICLE_API MotionDoubleTrackWheel : public MotionTrackWheel {
  public:
    MotionDoubleTrackWheel(const std::string& name  ///< [in] name of the subsystem
    );

    virtual ~MotionDoubleTrackWheel() {}

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "DoubleTrackWheel"; }

    /// 返回 type of track shoe consistent with this track wheel.
    virtual GuidePinType GetType() const final override { return GuidePinType::CENTRAL_PIN; }

    /// Initialize this track wheel subsystem.
    virtual void Initialize(std::shared_ptr<MotionChassis> 底盘,  ///< [in] associated 底盘 subsystem
                            std::shared_ptr<MotionBody> carrier,     ///< [in] the carrier body
                            const MotionVector<>& location,          ///< [in] location relative to the 底盘 frame
                            MotionTrackAssembly* track               ///< [in] containing track assembly
                            ) override;

    /// Add visualization assets for the track-wheel subsystem.
    virtual void AddVisualizationAssets(VisualizationType vis) override;

    /// Remove visualization assets for the track-wheel subsystem.
    virtual void RemoveVisualizationAssets() override final;

  protected:
    /// 返回 gap width.
    virtual double GetGap() const = 0;
};

/// @} vehicle_tracked_悬架

}  // end namespace vehicle
}  // end namespace motion

#endif
