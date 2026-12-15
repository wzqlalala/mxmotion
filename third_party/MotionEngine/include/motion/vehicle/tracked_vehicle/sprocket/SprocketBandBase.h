#ifndef MOTION_SPROCKET_BAND_H
#define MOTION_SPROCKET_BAND_H

#include "motion/vehicle/ApiVehicle.h"

#include "motion/vehicle/tracked_vehicle/Sprocket.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked_sprocket
/// @{

/// 基类 for a sprocket template with gear profile composed of circular arcs
/// and a flat seat. This sprocket type is suitable for interaction with a continuous
/// band track.
class MOTION_VEHICLE_API MotionSprocketBand : public MotionSprocket {
  public:
    MotionSprocketBand(const std::string& name  ///< [in] name of the subsystem
    );

    virtual ~MotionSprocketBand() {}

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "SprocketBand"; }

    /// 返回 2D gear profile.
    /// The gear profile, a MotionLinePath geometric object, is made up of an arbitrary number
    /// of sub-paths of type MotionLineArc or MotionLineSegment sub-lines. These must be added in
    /// clockwise order, and the end of sub-path i must be coincident with beginning of
    /// sub-path i+1.
    virtual std::shared_ptr<geometry::MotionLinePath> GetProfile() const override;

    /// 返回 custom collision callback object.
    virtual std::shared_ptr<MotionSystem::CustomCollisionCallback> GetCollisionCallback(
        MotionTrackAssembly* track  ///< [in] pointer to containing track assembly
        ) override;

  protected:
    /// 返回 radius of the outer sprocket circle.
    virtual double GetOuterRadius() const = 0;

    /// 返回 base width of the sprocket profile
    /// length of the chord where the tooth profile meets the sprocket's outer radius
    virtual double GetBaseWidth() const = 0;

    /// 返回 width of the inner tip of the sprocket profile
    virtual double GetTipWidth() const = 0;

    /// 返回 depth of the sprocket profile
    /// measured as the distance from the center of the profile tip line to the
    /// center of the base width line
    virtual double GetToothDepth() const = 0;

    /// 返回 radius of the (concave) tooth circular arcs.
    virtual double GetArcRadius() const = 0;

    friend class SprocketBandContactCB;
};

/// @} vehicle_tracked_sprocket

}  // end namespace vehicle
}  // end namespace motion

#endif
