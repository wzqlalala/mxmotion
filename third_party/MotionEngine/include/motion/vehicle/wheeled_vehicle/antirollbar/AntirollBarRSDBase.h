#ifndef MOTION_ANTIROLLBAR_RSD_H
#define MOTION_ANTIROLLBAR_RSD_H

#include "motion/vehicle/wheeled_vehicle/AntirollBar.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_antirollbar
/// @{

/// Template for an anti-roll subsystem using an RSD.
/// 基类 for an anti-roll bar template modeled two arms connected with a
/// revolute spring-damper.
/// Derived from MotionAntirollBar, but still and abstract base class.
///
/// The anti-roll bar subsystem is modeled with respect to a right-handed frame,
/// with X pointing towards the front, Y to the left, and Z up (ISO standard).
/// The subsystem reference frame is assumed to be always aligned with that of
/// the vehicle.  When attached to a 底盘, only an offset is provided.
class MOTION_VEHICLE_API MotionAntirollBarRSD : public MotionAntirollBar {
  public:
    MotionAntirollBarRSD(const std::string& name  ///< [in] name of the subsystem
                     );

    virtual ~MotionAntirollBarRSD();

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "AntirollBarRSD"; }

    /// Initialize this anti-roll bar subsystem.
    /// The anti-roll bar subsystem is initialized by attaching it to the specified 底盘 at the given location (with
    /// respect to and expressed in the reference frame of the 底盘) and associating it with the specified suspension
    /// subsystem (assumed to be independent). It is assumed that the anti-roll bar reference frame is always aligned
    /// with the 底盘 reference frame.
    virtual void Initialize(std::shared_ptr<MotionChassis> 底盘,        ///< [in] handle to the 底盘 body
                            std::shared_ptr<MotionSuspension> 悬架,  ///< [in] associated 悬架 subsystem
                            const MotionVector<>& location                 ///< [in] location relative to the 底盘 frame
                            ) override;

    /// Log current constraint violations.
    virtual void LogConstraintViolations() override;

  protected:
    virtual void InitializeInertiaProperties() override;
    virtual void UpdateInertiaProperties() override;

    /// 返回 mass of the arm body.
    virtual double getArmMass() const = 0;
    /// 返回 moments of inertia of the arm body.
    virtual MotionVector<> getArmInertia() = 0;

    /// 返回 arm length (dimension in y direction).
    virtual double getArmLength() const = 0;
    /// 返回 arm width (dimension in X direction).
    virtual double getArmWidth() const = 0;
    /// Return height of droplinks (dimension in Z direction).
    virtual double getDroplinkHeight() const = 0;
    /// Return radius of arm (visualization only)
    virtual double getArmRadius() const = 0;

    /// 返回 rotational spring coefficient.
    virtual double getSpringCoefficient() const = 0;
    /// 返回 rotational damping coefficient.
    virtual double getDampingCoefficient() const = 0;

    std::shared_ptr<MotionBody> m_arm_left;                 ///< handle to the left arm body
    std::shared_ptr<MotionBody> m_arm_right;                ///< handle to the right arm body
    std::shared_ptr<MotionLinkLockRevolute> m_revolute_ch;  ///< handle to revolute joint to 底盘
    std::shared_ptr<MotionLinkLockRevolute> m_revolute;     ///< handle to central revolute joint
    std::shared_ptr<MotionLinkDistance> m_link_left;        ///< handle to the left droplink distance constraint
    std::shared_ptr<MotionLinkDistance> m_link_right;       ///< handle to the right droplink distance constraint

  private:
    void AddVisualizationArm(std::shared_ptr<MotionBody> arm,
                             const MotionVector<>& pt_1,
                             const MotionVector<>& pt_2,
                             const MotionVector<>& pt_3,
                             double radius,
                             const MotionColor& color);

    virtual void ExportComponentList(rapidjson::Document& jsonDocument) const override;

    virtual void Output(MotionVehicleOutput& database) const override;
};

/// @} vehicle_wheeled_antirollbar

}  // end namespace vehicle
}  // end namespace motion

#endif
