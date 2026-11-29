#ifndef MOTION_PITMANARM_SHAFTS_H
#define MOTION_PITMANARM_SHAFTS_H

#include "motion/physics/ShaftsBody.h"
#include "motion/physics/ShaftsGear.h"
#include "motion/physics/ShaftsMotorAngle.h"
#include "motion/physics/ShaftsTorsionSpring.h"

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/Steering.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_转向
/// @{

/// 基类 for a Pitman Arm 转向 subsystem with compliant 转向 column.
///
/// The 转向 subsystem is modeled with respect to a right-handed frame with
/// with X pointing towards the front, Y to the left, and Z up (ISO standard).
///
/// When attached to a 底盘, both an offset and a rotation (as a quaternion)
/// are provided.
class MOTION_VEHICLE_API MotionPitmanArmShafts : public MotionSteering {
  public:
    MotionPitmanArmShafts(
        const std::string& name,             ///< [in] name of the subsystem
        bool vehicle_frame_inertia = false,  ///< [in] inertia specified in vehicle-aligned centroidal frames?
        bool rigid_column = false            ///< [in] force a rigid 转向 column
    );

    virtual ~MotionPitmanArmShafts();

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "PitmanArmShafts"; }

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

    /// Return information on 转向 column shafts and couples (debugging).
    void GetShaftInformation(double time,
                             double& motor_input,
                             double& motor_input_der,
                             std::vector<double>& shaft_angles,
                             std::vector<double>& shaft_velocities,
                             std::vector<double>& constraint_violations,
                             MotionVector<>& arm_angular_vel) const;

  protected:
    /// Identifiers for the various hardpoints.
    enum PointId {
        STEERINGLINK,  ///< 转向 link location (com)
        PITMANARM,     ///< Pitman arm location (com)
        REV,           ///< location of joint between Pitman arm and 底盘
        UNIV,          ///< location of joint between Pitman arm and 转向 link
        REVSPH_R,      ///< location of revolute joint for the idler arm
        REVSPH_S,      ///< location of spherical joint for the idler arm
        TIEROD_PA,     ///< tierod connection point (Pitman arm side)
        TIEROD_IA,     ///< tierod connection point (idler arm side)
        NUM_POINTS
    };

    /// Identifiers for the various direction unit vectors.
    enum DirectionId {
        REV_AXIS,        ///< revolute joint
        UNIV_AXIS_ARM,   ///< universal joint (Pitman arm side)
        UNIV_AXIS_LINK,  ///< universal joint (转向 link side)
        REVSPH_AXIS,     ///< revolute joint for idler arm
        NUM_DIRS
    };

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

    /// 返回 mass of the 转向 link body.
    virtual double getSteeringLinkMass() const = 0;
    /// 返回 mass of the Pitman arm body.
    virtual double getPitmanArmMass() const = 0;

    /// 返回 moments of inertia of the 转向 link body.
    virtual const MotionVector<>& getSteeringLinkInertiaMoments() const = 0;
    /// 返回 products of inertia of the 转向 link body.
    virtual const MotionVector<>& getSteeringLinkInertiaProducts() const = 0;

    /// 返回 moments of inertia of the Pitman arm body.
    virtual const MotionVector<>& getPitmanArmInertiaMoments() const = 0;
    /// 返回 products of inertia of the Pitman arm body.
    virtual const MotionVector<>& getPitmanArmInertiaProducts() const = 0;

    /// 返回 radius of the 转向 link body (visualization only).
    virtual double getSteeringLinkRadius() const = 0;
    /// 返回 radius of the Pitman arm body (visualization only).
    virtual double getPitmanArmRadius() const = 0;

    /// 返回 maximum rotation angle of the 转向 wheel.
    virtual double getMaxAngle() const = 0;

    /// 返回 transmission ratio in the 转向 column.
    /// This value must be larger than 1.
    virtual double getGearRatio() const = 0;

    /// 返回 转向 column compliance (N.m/rad)
    virtual double getSteeringCompliance() const = 0;

    /// Return rotational inertia of 转向 column.
    virtual double getSteeringColumnInertia() const = 0;

    std::shared_ptr<MotionBody> m_arm;  ///< handle to the Pitman arm body

    std::shared_ptr<MotionLinkLockRevolute> m_revolute;     ///< handle to the 底盘-arm revolute joint
    std::shared_ptr<MotionLinkRevoluteSpherical> m_revsph;  ///< handle to the revolute-spherical joint (idler arm)
    std::shared_ptr<MotionLinkUniversal> m_universal;       ///< handle to the arm-link universal joint

    std::shared_ptr<MotionShaft> m_shaft_A;   ///< shaft connected to arm body
    std::shared_ptr<MotionShaft> m_shaft_C;   ///< shaft connected to 底盘
    std::shared_ptr<MotionShaft> m_shaft_A1;  ///< shaft for implementing gear ratio
    std::shared_ptr<MotionShaft> m_shaft_C1;  ///< shaft for implementing 转向 input

    std::shared_ptr<MotionShaftsBody> m_shaft_arm;          ///< connection of shaft_A to arm body
    std::shared_ptr<MotionShaftsBody> m_shaft_底盘;      ///< connection of shaft_C to 底盘 body
    std::shared_ptr<MotionShaftsGear> m_shaft_gear;         ///< reduction gear between shaft_A and shaft_A1
    std::shared_ptr<MotionShaftsMotorAngle> m_shaft_motor;  ///< 转向 input motor between shaft_C and shaft_C1

    std::shared_ptr<MotionShaftsGear> m_rigid_connection;            ///< rigid connection between shaft_A1 and shaft_C1
    std::shared_ptr<MotionShaftsTorsionSpring> m_spring_connection;  ///< compliant connection between shaft_A1 and shaft_C1

  private:
    virtual void ExportComponentList(rapidjson::Document& jsonDocument) const override;

    virtual void Output(MotionVehicleOutput& database) const override;

    bool m_rigid;  ///< true for a rigid 转向 column

    // Flag indicating that the inertia matrices for the upright and control arms
    // are provided in vehicle-aligned centroidal frames
    bool m_vehicle_frame_inertia;

    // Points for link visualization
    MotionVector<> m_pP;
    MotionVector<> m_pI;
    MotionVector<> m_pTP;
    MotionVector<> m_pTI;

    // Points for arm visualization
    MotionVector<> m_pC;
    MotionVector<> m_pL;
};

/// @} vehicle_wheeled_转向

}  // end namespace vehicle
}  // end namespace motion

#endif
