#ifndef MOTION_TRANSLATIONAL_DAMPER_SUSPENSION_H
#define MOTION_TRANSLATIONAL_DAMPER_SUSPENSION_H

#include "motion/physics/LinkRSDA.h"
#include "motion/physics/LinkTSDA.h"
#include "motion/physics/LinkForce.h"

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/SubsysDefs.h"

#include "motion/vehicle/tracked_vehicle/TrackSuspension.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked_悬架
/// @{

/// 基类 for a torsion-bar 悬架 system using linear dampers (template definition).
class MOTION_VEHICLE_API MotionTranslationalDamperSuspension : public MotionTrackSuspension {
  public:
    MotionTranslationalDamperSuspension(const std::string& name,  ///< [in] name of the subsystem
                                    bool has_shock = true,  ///< [in] specify whether or not the 悬架 has a damper
                                    bool lock_arm = false   ///< [in] if true, the 悬架 arm is locked
    );

    virtual ~MotionTranslationalDamperSuspension();

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "TranslationalDamperSuspension"; }

    /// 获取一个 handle to the carrier body.
    virtual std::shared_ptr<MotionBody> GetCarrierBody() const override { return m_arm; }

    /// 返回 current pitch angle of the carrier body.
    /// This angle is measured in the x-z transversal plane, from the initial configuration,
    /// and follows the right-hand rule.
    virtual double GetCarrierAngle() const override;

    /// Initialize this 悬架 subsystem.
    /// The 悬架 subsystem is initialized by attaching it to the specified
    /// 底盘 body at the specified location (with respect to and expressed in
    /// the reference frame of the 底盘). It is assumed that the suspension
    /// reference frame is always centered at the location of the road wheel and
    /// aligned with the 底盘 reference frame.
    virtual void Initialize(std::shared_ptr<MotionChassis> 底盘,  ///< [in] associated 底盘 subsystem
                            const MotionVector<>& location,          ///< [in] location relative to the 底盘 frame
                            MotionTrackAssembly* track               ///< [in] containing track assembly
                            ) override;

    /// Return current 悬架 forces or torques, as appropriate (spring and shock).
    /// A MotionTranslationalDamperSuspension returns a torque for the spring and a force for the damper.
    virtual ForceTorque ReportSuspensionForce() const override;

    /// Add visualization assets for the 悬架 subsystem.
    virtual void AddVisualizationAssets(VisualizationType vis) override;

    /// Remove visualization assets for the 悬架 subsystem.
    virtual void RemoveVisualizationAssets() override final;

    /// Log current constraint violations.
    void LogConstraintViolations() override;

  protected:
    /// Identifiers for the various hardpoints.
    enum PointId {
        ARM,          ///< arm location
        ARM_WHEEL,    ///< arm, connection point to road wheel
        ARM_CHASSIS,  ///< arm, connection point to 底盘
        SHOCK_A,      ///< shock, arm location
        SHOCK_C,      ///< shock, 底盘 location
        NUM_POINTS
    };

    virtual void InitializeInertiaProperties() override;
    virtual void UpdateInertiaProperties() override;

    /// 返回 location of the specified hardpoint.
    /// The returned location must be expressed in the idler subsystem reference frame.
    virtual const MotionVector<> GetLocation(PointId which) = 0;

    /// 返回 mass of the arm body.
    virtual double GetArmMass() const = 0;
    /// 返回 moments of inertia of the arm body.
    virtual const MotionVector<>& GetArmInertia() const = 0;
    /// 返回一个 visualization radius for the arm body.
    virtual double GetArmVisRadius() const = 0;

    /// 返回 free (rest) angle of the spring element.
    virtual double GetSpringRestAngle() const = 0;
    /// 返回 functor object for the torsional spring torque.
    virtual std::shared_ptr<MotionLinkRSDA::TorqueFunctor> GetSpringTorqueFunctor() const = 0;
    /// 返回 functor object for the (optional) linear rotational damper.
    virtual std::shared_ptr<MotionLinkRSDA::TorqueFunctor> GetDamperTorqueFunctor() const { return nullptr; }
    /// 返回 functor object for the translational shock force.
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> GetShockForceFunctor() const = 0;

    /// Return stiffness and damping data for the arm bushing.
    /// Returning nullptr (default) results in using a kinematic revolute joint.
    virtual std::shared_ptr<MotionVehicleBushingData> getArmBushingData() const { return nullptr; }

    virtual void ExportComponentList(rapidjson::Document& jsonDocument) const override;

    virtual void Output(MotionVehicleOutput& database) const override;

    std::shared_ptr<MotionBody> m_arm;            ///< trailing arm body
    std::shared_ptr<MotionVehicleJoint> m_joint;  ///< joint arm-底盘
    std::shared_ptr<MotionLinkRSDA> m_spring;     ///< rotational spring
    std::shared_ptr<MotionLinkRSDA> m_damper;     ///< optional rotational damper
    std::shared_ptr<MotionLinkTSDA> m_shock;      ///< translational shock element

  private:
    // Points for arm visualization
    MotionVector<> m_pO;
    MotionVector<> m_pA;
    MotionVector<> m_pAC;
    MotionVector<> m_pAW;
    MotionVector<> m_pAS;
    MotionVector<> m_dY;
};

/// @} vehicle_tracked_悬架

}  // end namespace vehicle
}  // end namespace motion

#endif
