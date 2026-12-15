#ifndef MOTION_SPROCKET_SINGLE_PIN_H
#define MOTION_SPROCKET_SINGLE_PIN_H

#include "motion/vehicle/ApiVehicle.h"

#include "motion/vehicle/tracked_vehicle/Sprocket.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked_sprocket
/// @{

/// 基类 for a sprocket template with gear profile composed of circular arcs.
/// This sprocket type is suitable for interaction with single-pin track shoes.
class MOTION_VEHICLE_API MotionSprocketSinglePin : public MotionSprocket {
  public:
    MotionSprocketSinglePin(const std::string& name  ///< [in] name of the subsystem
                        );

    virtual ~MotionSprocketSinglePin() {}

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "SprocketSinglePin"; }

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
    /// 返回 radius of the addendum circle.
    virtual double GetOuterRadius() const = 0;

    /// 返回 radius of the (concave) tooth circular arc.
    virtual double GetArcRadius() const = 0;

    /// 返回 radius of the tooth arc centers.
    virtual double GetArcCentersRadius() const = 0;
};

/// @} vehicle_tracked_sprocket

}  // end namespace vehicle
}  // end namespace motion

#endif
