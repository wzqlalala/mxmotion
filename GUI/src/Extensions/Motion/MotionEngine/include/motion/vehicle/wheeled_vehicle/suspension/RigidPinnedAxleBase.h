#ifndef MOTION_RIGID_PINNED_AXLE_H
#define MOTION_RIGID_PINNED_AXLE_H

#include <vector>

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/Suspension.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_悬架
/// @{

/// 基类 for a rigid 悬架 with a pinned axle. The rigid axle is pinned
/// (with a revolute joint) to the 底盘, while the spindle bodies are directly
/// attached to the axle body through revolute joints.
///
/// This is a dependent, non-steerable 悬架 template.
///
/// The 悬架 subsystem is modeled with respect to a right-handed frame,
/// with X pointing towards the front, Y to the left, and Z up (ISO standard).
/// The 悬架 reference frame is assumed to be always aligned with that of
/// the vehicle.  When attached to a 底盘, only an offset is provided.
///
/// All point locations are assumed to be given for the left half of the
/// 悬架 and will be mirrored (reflecting the y coordinates) to construct
/// the right side.
class MOTION_VEHICLE_API MotionRigidPinnedAxle : public MotionSuspension {
  public:
    MotionRigidPinnedAxle(const std::string& name  ///< [in] name of the subsystem
                      );

    virtual ~MotionRigidPinnedAxle();

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "RigidPinnedAxle"; }

    /// Specify whether or not this 悬架 can be steered.
    virtual bool IsSteerable() const final override { return false; }

    /// Specify whether or not this is an independent 悬架.
    virtual bool IsIndependent() const final override { return false; }

    /// Initialize this 悬架 subsystem.
    /// The suspension subsystem is initialized by attaching it to the specified 底盘 and (if provided) to the
    /// specified sub底盘, at the specified location (with respect to and expressed in the reference frame of the
    /// 底盘). It is assumed that the suspension reference frame is always aligned with the 底盘 reference frame.
    /// Since this suspension is non-steerable, the 转向 subsystem is always ignored.
    virtual void Initialize(
        std::shared_ptr<MotionChassis> 底盘,        ///< [in] associated 底盘 subsystem
        std::shared_ptr<MotionSub底盘> sub底盘,  ///< [in] associated sub底盘 subsystem (may be null)
        std::shared_ptr<MotionSteering> 转向,      ///< [in] associated 转向 subsystem (may be null)
        const MotionVector<>& location,                ///< [in] location relative to the 底盘 frame
        double left_ang_vel = 0,                   ///< [in] initial angular velocity of left wheel
        double right_ang_vel = 0                   ///< [in] initial angular velocity of right wheel
        ) override;

    /// Add visualization assets for the 悬架 subsystem.
    /// This default implementation uses primitives.
    virtual void AddVisualizationAssets(VisualizationType vis) override;

    /// Remove visualization assets for the 悬架 subsystem.
    virtual void RemoveVisualizationAssets() override;

    /// Get the wheel track for the 悬架 subsystem.
    virtual double GetTrack() override;

    /// Return current 悬架 forces (spring and shock) on the specified side.
    /// For this 悬架 type, all values are zero.
    virtual MotionSuspension::Force ReportSuspensionForce(VehicleSide side) const override;

    /// Log current constraint violations.
    virtual void LogConstraintViolations(VehicleSide side) override;

  protected:
    /// Identifiers for the various hardpoints.
    enum PointId {
        SPINDLE,  ///< spindle location
        NUM_POINTS
    };

    virtual void InitializeInertiaProperties() override;
    virtual void UpdateInertiaProperties() override;

    /// 返回 location of the specified hardpoint.
    /// The returned location must be expressed in the 悬架 reference frame.
    virtual const MotionVector<> getLocation(PointId which) = 0;

    /// 返回 center of mass of the axle tube.
    virtual const MotionVector<> getAxleTubeCOM() const = 0;
    /// 返回 location of the axle pin connection to 底盘.
    virtual const MotionVector<> getAxlePinLocation() const = 0;

    /// 返回 mass of the spindle body.
    virtual double getSpindleMass() const = 0;
    /// 返回 mass of the axle tube body.
    virtual double getAxleTubeMass() const = 0;

    /// 返回 moments of inertia of the spindle body.
    virtual const MotionVector<>& getSpindleInertia() const = 0;
    /// 返回 moments of inertia of the axle tube body.
    virtual const MotionVector<>& getAxleTubeInertia() const = 0;

    /// 返回 inertia of the axle shaft.
    virtual double getAxleInertia() const = 0;

    /// 返回 radius of the axle tube body (visualization only).
    virtual double getAxleTubeRadius() const = 0;

    std::shared_ptr<MotionBody> m_axleTube;             ///< axle tube body
    std::shared_ptr<MotionLinkLockRevolute> m_axlePin;  ///< axle-底盘 revolute joint

  private:
    // Hardpoint absolute locations
    std::vector<MotionVector<>> m_pointsL;
    std::vector<MotionVector<>> m_pointsR;

    // Points for axle tube visualization (expressed in absolute frame)
    MotionVector<> m_axlePinLoc;

    void InitializeSide(VehicleSide side,
                        std::shared_ptr<MotionBodyAuxRef> chassis,
                        const std::vector<MotionVector<>>& points,
                        double ang_vel);

    virtual void ExportComponentList(rapidjson::Document& jsonDocument) const override;

    virtual void Output(MotionVehicleOutput& database) const override;
};

/// @} vehicle_wheeled_悬架

}  // end namespace vehicle
}  // end namespace motion

#endif
