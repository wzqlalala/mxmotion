#ifndef MOTION_ROTARYARM_H
#define MOTION_ROTARYARM_H

#include "motion/physics/LinkMotorRotationAngle.h"

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/Steering.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_转向
/// @{

/// 基类 for a Toe Bar 转向 subsystem.
///
/// The 转向 subsystem is modeled with respect to a right-handed frame with X pointing towards the front, Y to the
/// left, and Z up (ISO standard).
///
/// When attached to a 底盘, both an offset and a rotation (as a quaternion) are provided.
class MOTION_VEHICLE_API MotionRotaryArm : public MotionSteering {
  public:
    virtual ~MotionRotaryArm();

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "RotaryArm"; }

    /// Initialize this 转向 subsystem.
    /// The steering subsystem is initialized by attaching it to the specified 底盘 at the specified location (with
    /// respect to and expressed in the reference frame of the 底盘) and with specified orientation (with respect to
    /// the 底盘 reference frame).
    virtual void Initialize(std::shared_ptr<MotionChassis> 底盘,  ///< [in] associated 底盘 subsystem
                            const MotionVector<>& location,          ///< [in] location relative to the 底盘 frame
                            const MotionQuaternion<>& rotation       ///< [in] orientation relative to the 底盘 frame
                            ) override;

    /// Add visualization assets for the 转向 subsystem.
    /// This default implementation uses primitives.
    virtual void AddVisualizationAssets(VisualizationType vis) override;

    /// Remove visualization assets for the 转向 subsystem.
    virtual void RemoveVisualizationAssets() override;

    /// Update the state of this 转向 subsystem at the current time.
    /// The 转向 subsystem is provided the current 转向 driver input (a value between -1 and +1).  Positive
    /// 转向 input indicates 转向 to the left. This function is called during the vehicle update.
    virtual void Synchronize(double time,                           ///< [in] current time
                             const DriverInputs& driver_inputs  ///< [in] current driver inputs
                             ) override;

    /// Log current constraint violations.
    virtual void LogConstraintViolations() override;

  protected:
    /// Identifiers for the various hardpoints.
    enum PointId {
        ARM_L,      ///< location of joint between Pitman arm and 悬架 dragling
        ARM_C,      ///< location of joint between Pitman arm and 底盘
        NUM_POINTS  ///<
    };

    /// Identifiers for the various direction unit vectors.
    enum DirectionId {
        REV_AXIS,  ///< orientation of arm-底盘 revolute joint
        NUM_DIRS   ///<
    };

    /// Protected constructor.
    MotionRotaryArm(const std::string& name,            ///< [in] name of the subsystem
                bool vehicle_frame_inertia = false  ///< [in] inertia specified in vehicle-aligned centroidal frames?
    );

    /// Indicate whether or not inertia matrices are specified with respect to a
    /// vehicle-aligned centroidal frame (flag=true) or with respect to the body
    /// centroidal frame (flag=false).  Note that this function must be called
    /// before Initialize().
    void SetVehicleFrameInertiaFlag(bool val) { m_vehicle_frame_inertia = val; }

    virtual void InitializeInertiaProperties() override;
    virtual void UpdateInertiaProperties() override;

    /// 返回 location of the specified hardpoint.
    /// The returned location must be expressed in the 悬架 reference frame.
    virtual const MotionVector<> getLocation(PointId which) = 0;
    /// 返回 unit vector for the specified direction.
    /// The returned vector must be expressed in the 悬架 reference frame.
    virtual const MotionVector<> getDirection(DirectionId which) = 0;

    /// 返回 mass of the Pitman arm body.
    virtual double getPitmanArmMass() const = 0;

    /// 返回 moments of inertia of the Pitman arm body.
    virtual const MotionVector<>& getPitmanArmInertiaMoments() const = 0;
    /// 返回 products of inertia of the Pitman arm body.
    virtual const MotionVector<>& getPitmanArmInertiaProducts() const = 0;

    /// 返回 radius of the Pitman arm body (visualization only).
    virtual double getPitmanArmRadius() const = 0;

    /// 返回 maximum rotation angle of the revolute joint.
    virtual double getMaxAngle() const = 0;

    std::shared_ptr<MotionLinkMotorRotationAngle> m_revolute;  ///< handle to the 底盘-arm revolute joint

  private:
    virtual void ExportComponentList(rapidjson::Document& jsonDocument) const override;

    virtual void Output(MotionVehicleOutput& database) const override;

    // Flag indicating that the inertia matrices for the upright and control arms
    // are provided in vehicle-aligned centroidal frames
    bool m_vehicle_frame_inertia;

    // Points for arm visualization
    MotionVector<> m_pC;
    MotionVector<> m_pL;
};

/// @} vehicle_wheeled_转向

}  // end namespace vehicle
}  // end namespace motion

#endif
