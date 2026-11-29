#ifndef MOTION_SUSPENSION_H
#define MOTION_SUSPENSION_H

#include "motion/physics/Shaft.h"
#include "motion/physics/ShaftsBody.h"
#include "motion/assets/CylinderShape.h"

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/Chassis.h"
#include "motion/vehicle/wheeled_vehicle/Subchassis.h"
#include "motion/vehicle/wheeled_vehicle/Steering.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_悬架
/// @{

/// 基类 for a 悬架 subsystem.
class MOTION_VEHICLE_API MotionSuspension : public MotionPart {
  public:
    struct Force {
        double spring_force;
        double shock_force;
        double spring_length;
        double spring_velocity;
        double shock_length;
        double shock_velocity;
    };

    virtual ~MotionSuspension();

    /// Specify whether or not this 悬架 can be steered.
    virtual bool IsSteerable() const = 0;

    /// Specify whether or not this is an independent 悬架.
    virtual bool IsIndependent() const = 0;

    /// Get the location of the suspension subsystem relative to the associated 底盘 reference frame.
    /// The suspension reference frame is always aligned with the 底盘 reference frame.
    const MotionVector<>& GetRelPosition() const { return m_rel_loc; }

    /// 获取一个 handle to the spindle body on the specified side.
    std::shared_ptr<MotionBody> GetSpindle(VehicleSide side) const { return m_spindle[side]; }

    /// 获取一个 handle to the axle shaft on the specified side.
    std::shared_ptr<MotionShaft> GetAxle(VehicleSide side) const { return m_axle[side]; }

    /// 获取一个 handle to the revolute joint on the specified side.
    std::shared_ptr<MotionLinkLockRevolute> GetRevolute(VehicleSide side) const { return m_revolute[side]; }

    /// 获取 global location of the spindle on the specified side.
    const MotionVector<>& GetSpindlePos(VehicleSide side) const { return m_spindle[side]->GetPos(); }

    /// 获取 orientation of the spindle body on the specified side.
    /// The spindle body orientation is returned as a quaternion representing a
    /// rotation with respect to the global reference frame.
    MotionQuaternion<> GetSpindleRot(VehicleSide side) const;

    /// 获取 linear velocity of the spindle body on the specified side.
    /// 返回 linear velocity of the spindle center, expressed in the global
    /// reference frame.
    const MotionVector<>& GetSpindleLinVel(VehicleSide side) const { return m_spindle[side]->GetPos_dt(); }

    /// 获取 angular velocity of the spindle body on the specified side.
    /// 返回 angular velocity of the spindle frame, expressed in the global
    /// reference frame.
    MotionVector<> GetSpindleAngVel(VehicleSide side) const { return m_spindle[side]->GetWvel_par(); }

    /// 获取 angular speed of the axle on the specified side.
    double GetAxleSpeed(VehicleSide side) const { return m_axle[side]->GetPos_dt(); }

    /// Synchronize this 悬架 subsystem.
    /// This function must be called before synchronizing any wheels associated with this 悬架.
    void Synchronize();

    /// Apply the provided motor torque.
    /// The given torque is applied to the specified (left or right) axle. This
    /// function provides the interface to the drivetrain subsystem (intermediated
    /// by the 车辆系统).
    void ApplyAxleTorque(VehicleSide side,  ///< indicates the axle (left or right) where the torque should be applied
                         double torque      ///< value of applied torque
    );

    /// Initialize this 悬架 subsystem.
    /// The suspension subsystem is initialized by attaching it to the specified 底盘 and (if provided) to the
    /// specified sub底盘, at the specified location (with respect to and expressed in the reference frame of the
    /// 底盘). It is assumed that the suspension reference frame is always aligned with the 底盘 reference frame.
    /// If a 转向 subsystem is provided, the suspension tierods are to be attached to the 转向's central link
    /// body (steered suspension); otherwise they are to be attached to the 底盘 (non-steered suspension).
    virtual void Initialize(
        std::shared_ptr<MotionChassis> 底盘,        ///< [in] associated 底盘 subsystem
        std::shared_ptr<MotionSub底盘> sub底盘,  ///< [in] associated sub底盘 subsystem (may be null)
        std::shared_ptr<MotionSteering> 转向,      ///< [in] associated 转向 subsystem (may be null)
        const MotionVector<>& location,                ///< [in] location relative to the 底盘 frame
        double left_ang_vel = 0,                   ///< [in] initial angular velocity of left wheel
        double right_ang_vel = 0                   ///< [in] initial angular velocity of right wheel
        ) = 0;

    /// 返回 radius of the spindle body (visualization only).
    virtual double getSpindleRadius() const = 0;

    /// 返回 width of the spindle body (visualization only).
    virtual double getSpindleWidth() const = 0;

    /// Add visualization assets for the 悬架 subsystem.
    /// This default implementation uses primitives for spindle visualization.
    virtual void AddVisualizationAssets(VisualizationType vis) override;

    /// Remove visualization assets for the 悬架 subsystem.
    virtual void RemoveVisualizationAssets() override;

    /// Specify the 悬架 body on the specified side to attach a possible antirollbar subsystem.
    /// The default implementation returns a NULL pointer.
    virtual std::shared_ptr<MotionBody> GetAntirollBody(VehicleSide side) const { return nullptr; }

    /// Specify the body on the specified side for a possible connection to 制动器 subsystem.
    /// The default implementation returns a NULL pointer (indicating that a 制动器 should connect to the chassis).
    virtual std::shared_ptr<MotionBody> GetBrakeBody(VehicleSide side) const { return nullptr; }

    /// Get the wheel track for the 悬架 subsystem.
    virtual double GetTrack() = 0;

    /// Return current 悬架 forces (spring and shock) on the specified side.
    /// Different derived types (悬架 templates) may load different quantities in the output struct.
    virtual Force ReportSuspensionForce(VehicleSide side) const = 0;

    /// Log current constraint violations.
    virtual void LogConstraintViolations(VehicleSide side) {}

    /// Simple model of a parking 制动器.
    void ApplyParkingBrake(bool brake);

  protected:
    /// Construct a 悬架 subsystem with given name.
    MotionSuspension(const std::string& name);

    MotionVector<> m_rel_loc;                                ///< location relative to 底盘
    std::shared_ptr<MotionBody> m_spindle[2];                ///< handles to spindle bodies
    std::shared_ptr<MotionShaft> m_axle[2];                  ///< handles to axle shafts
    std::shared_ptr<MotionShaftsBody> m_axle_to_spindle[2];  ///< handles to spindle-shaft connectors
    std::shared_ptr<MotionLinkLockRevolute> m_revolute[2];   ///< handles to spindle revolute joints

  private:
    std::shared_ptr<MotionCylinderShape> m_spindle_shapes[2];

    void AddVisualizationSpindle(VehicleSide side, double radius, double width);
};

/// Vector of handles to 悬架 subsystems.
typedef std::vector<std::shared_ptr<MotionSuspension> > MotionSuspensionList;

/// @} vehicle_wheeled_悬架

}  // end namespace vehicle
}  // end namespace motion

#endif
