#ifndef MOTION_TRACK_SUSPENSION_H
#define MOTION_TRACK_SUSPENSION_H

#include "motion/physics/Body.h"
#include "motion/physics/BodyAuxRef.h"
#include "motion/physics/LinkLock.h"

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/Chassis.h"

#include "motion/vehicle/tracked_vehicle/TrackWheel.h"

namespace motion {
namespace vehicle {

class MotionTrackAssembly;

/// @addtogroup vehicle_tracked_悬架
/// @{

/// 基类 for a tracked vehicle 悬架 subsystem.
class MOTION_VEHICLE_API MotionTrackSuspension : public MotionPart {
  public:
    /// Output structure for spring-damper forces or torques.
    struct ForceTorque {
        double spring_ft;        ///< force (torque) in translational (rotational) spring
        double shock_ft;         ///< force (torque) in translational (rotational) damper
        double spring_displ;     ///< translational (rotational) spring displacement
        double spring_velocity;  ///< translational (rotational) spring displacement velocity
        double shock_displ;      ///< translational (rotational) damper displacement
        double shock_velocity;   ///< translational (rotational) damper displacement velocity
    };

    virtual ~MotionTrackSuspension() {}

    /// 返回 type of track shoe consistent with this road wheel.
    GuidePinType GetType() const { return m_type; }

    /// 返回一个 handle to the road wheel subsystem.
    std::shared_ptr<MotionTrackWheel> GetRoadWheel() const { return m_road_wheel; }

    /// 返回 body of the idler wheel.
    std::shared_ptr<MotionBody> GetWheelBody() const { return m_road_wheel->GetBody(); }

    /// 返回一个 handle to the carrier body (the body to which the road-wheel is attached).
    virtual std::shared_ptr<MotionBody> GetCarrierBody() const = 0;

    /// 返回 current pitch angle of the carrier body.
    /// This angle is measured in the x-z transversal plane, from the initial configuration,
    /// and follows the right-hand rule.
    virtual double GetCarrierAngle() const = 0;

    /// 获取一个 handle to the revolute joint of the road-wheel.
    std::shared_ptr<MotionLinkLockRevolute> GetWheelRevolute() const { return m_road_wheel->GetRevolute(); }

    /// 获取 radius of the road wheel.
    double GetWheelRadius() const { return m_road_wheel->GetRadius(); }

    /// Initialize this 悬架 subsystem.
    /// The 悬架 subsystem is initialized by attaching it to the specified
    /// 底盘 body at the specified location (with respect to and expressed in
    /// the reference frame of the 底盘). It is assumed that the suspension
    /// reference frame is always centered at the location of the road wheel and
    /// aligned with the 底盘 reference frame.
    /// 派生类es must call this base class implementation (which only
    /// initializes the road wheel).
    virtual void Initialize(std::shared_ptr<MotionChassis> 底盘,  ///< [in] associated 底盘 subsystem
                            const MotionVector<>& location,          ///< [in] location relative to the 底盘 frame
                            MotionTrackAssembly* track               ///< [in] containing track assembly
    );

    /// Return current 悬架 forces or torques, as appropriate (spring and shock).
    /// Different derived types (悬架 templates) may load different quantities in the output struct.
    virtual ForceTorque ReportSuspensionForce() const = 0;

    /// Enable/disable output for this subsystem.
    /// This function overrides the output setting for all components of this 悬架 assembly.
    virtual void SetOutput(bool state) override;

    /// Log current constraint violations.
    virtual void LogConstraintViolations() = 0;

  protected:
    MotionTrackSuspension(const std::string& name,  ///< [in] name of the subsystem
                      bool has_shock,           ///< [in] specify whether or not the 悬架 has a damper
                      bool lock_arm             ///< [in] if true, the 悬架 arm is locked
    );

    virtual void ExportComponentList(rapidjson::Document& jsonDocument) const override;

    GuidePinType m_type;  ///< type of the track shoe matching this road wheel
    bool m_has_shock;     ///< specifies whether or not the 悬架 has a damper
    bool m_lock_arm;      ///< specified whether the 悬架 arm is locked

    MotionVector<> m_rel_loc;                        ///< suspension subsystem location relative to 底盘
    std::shared_ptr<MotionTrackWheel> m_road_wheel;  ///< road-wheel subsystem
    MotionTrackAssembly* m_track;                    ///< containing track assembly

    friend class MotionTrackAssembly;
};

/// Vector of handles to track 悬架 subsystems.
typedef std::vector<std::shared_ptr<MotionTrackSuspension> > MotionTrackSuspensionList;

/// @} vehicle_tracked_悬架

}  // end namespace vehicle
}  // end namespace motion

#endif
