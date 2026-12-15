#ifndef MOTION_MULTILINK_H
#define MOTION_MULTILINK_H

#include <vector>

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/Suspension.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_悬架
/// @{

/// 基类 for a multi-link 悬架 modeled with bodies and constraints.
/// Derived from MotionSuspension, but still an abstract base class.
///
/// The 悬架 subsystem is modeled with respect to a right-handed frame,
/// with X pointing towards the front, Y to the left, and Z up (ISO standard).
/// The 悬架 reference frame is assumed to be always aligned with that of
/// the vehicle.  When attached to a 底盘, only an offset is provided.
///
/// All point locations are assumed to be given for the left half of the
/// 悬架 and will be mirrored (reflecting the y coordinates) to construct
/// the right side.
class MOTION_VEHICLE_API MotionMultiLink : public MotionSuspension {
  public:
    virtual ~MotionMultiLink();

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "MultiLink"; }

    /// Specify whether or not this 悬架 can be steered.
    virtual bool IsSteerable() const final override { return true; }

    /// Specify whether or not this is an independent 悬架.
    virtual bool IsIndependent() const final override { return true; }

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
        ) override;

    /// Add visualization assets for the 悬架 subsystem.
    /// This default implementation uses primitives.
    virtual void AddVisualizationAssets(VisualizationType vis) override;

    /// Remove visualization assets for the 悬架 subsystem.
    virtual void RemoveVisualizationAssets() override;

    /// Get the wheel track for the 悬架 subsystem.
    virtual double GetTrack() override;

    /// 获取一个 handle to the specified spring element.
    std::shared_ptr<MotionLinkTSDA> GetSpring(VehicleSide side) const { return m_spring[side]; }

    /// 获取一个 handle to the specified shock (damper) element.
    std::shared_ptr<MotionLinkTSDA> GetShock(VehicleSide side) const { return m_shock[side]; }

    /// Return current 悬架 forces (spring and shock) on the specified side.
    virtual MotionSuspension::Force ReportSuspensionForce(VehicleSide side) const override;

    /// 获取 force in the spring element.
    double GetSpringForce(VehicleSide side) const { return m_spring[side]->GetForce(); }

    /// 获取 current length of the spring element
    double GetSpringLength(VehicleSide side) const { return m_spring[side]->GetLength(); }

    /// 获取 current deformation of the spring element.
    double GetSpringDeformation(VehicleSide side) const { return m_spring[side]->GetDeformation(); }

    /// 获取 force in the shock (damper) element.
    double GetShockForce(VehicleSide side) const { return m_shock[side]->GetForce(); }

    /// 获取 current length of the shock (damper) element.
    double GetShockLength(VehicleSide side) const { return m_shock[side]->GetLength(); }

    /// 获取 current deformation velocity of the shock (damper) element.
    double GetShockVelocity(VehicleSide side) const { return m_shock[side]->GetVelocity(); }

    /// Specify the 悬架 body on the specified side to attach a possible antirollbar subsystem.
    /// 返回 corresponding trailing link.
    virtual std::shared_ptr<MotionBody> GetAntirollBody(VehicleSide side) const override { return m_trailingLink[side]; }

    /// Log current constraint violations.
    virtual void LogConstraintViolations(VehicleSide side) override;

    /// Log the locations of all hardpoints.
    /// The reported locations are expressed in the 悬架 reference frame.
    /// By default, these values are reported in SI units (meters), but can be
    /// optionally reported in inches.
    void LogHardpointLocations(const MotionVector<>& ref, bool inches = false);

  protected:
    /// Identifiers for the various hardpoints.
    enum PointId {
        SPINDLE,   ///< spindle location
        UPRIGHT,   ///< upright location
        UA_F,      ///< upper arm, 底盘 front
        UA_B,      ///< upper arm, 底盘 back
        UA_U,      ///< upper arm, upright
        UA_CM,     ///< upper arm, center of mass
        LAT_C,     ///< lateral, 底盘
        LAT_U,     ///< lateral, upright
        LAT_CM,    ///< lateral, center of mass
        TL_C,      ///< trailing link, 底盘
        TL_U,      ///< trailing link, upright
        TL_CM,     ///< trailing link, center of mass
        SHOCK_C,   ///< shock, 底盘
        SHOCK_L,   ///< shock, trailing link
        SPRING_C,  ///< spring, 底盘
        SPRING_L,  ///< spring, trailing link
        TIEROD_C,  ///< tierod, 底盘
        TIEROD_U,  ///< tierod, upright
        NUM_POINTS
    };

    /// Identifiers for the various vectors.
    enum DirectionId {
        UNIV_AXIS_LINK_TL,      ///< universal joint (trailing link, link side)
        UNIV_AXIS_CHASSIS_TL,   ///< universal joint (trailing link, 底盘 side)
        UNIV_AXIS_LINK_LAT,     ///< universal joint (lateral, link side)
        UNIV_AXIS_CHASSIS_LAT,  ///< universal joint (lateral, 底盘 side)
        NUM_DIRS
    };

    MotionMultiLink(const std::string& name  ///< [in] name of the subsystem
    );

    /// Indicate whether or not tirod bodies are modelled (default: false).
    /// If false, tierods are modelled using distance constraints.
    /// If true, rigid tierod bodies are created (in which case a derived class must provide the mass and inertia) and
    /// connected either with kinematic joints or bushings (depending on whether or not bushing data is defined).
    virtual bool UseTierodBodies() const { return false; }

    virtual void InitializeInertiaProperties() override;
    virtual void UpdateInertiaProperties() override;

    /// 返回 location of the specified hardpoint.
    /// The returned location must be expressed in the 悬架 reference frame.
    virtual const MotionVector<> getLocation(PointId which) = 0;

    /// 返回 vector of the specified direction.
    virtual const MotionVector<> getDirection(DirectionId which) = 0;

    /// 返回 camber angle, in radians (default: 0).
    virtual double getCamberAngle() const { return 0; }

    /// 返回 toe angle, in radians (default: 0).
    /// A positive value indicates toe-in, a negative value indicates toe-out.
    virtual double getToeAngle() const { return 0; }

    /// 返回 mass of the spindle body.
    virtual double getSpindleMass() const = 0;
    /// 返回 mass of the upper arm body.
    virtual double getUpperArmMass() const = 0;
    /// 返回 mass of the lateral body.
    virtual double getLateralMass() const = 0;
    /// 返回 mass of the trailing link body.
    virtual double getTrailingLinkMass() const = 0;
    /// 返回 mass of the upright body.
    virtual double getUprightMass() const = 0;
    /// 返回 mass of the tierod body.
    virtual double getTierodMass() const { return 0; }

    /// 返回 moments of inertia of the spindle body.
    virtual const MotionVector<>& getSpindleInertia() const = 0;
    /// 返回 moments of inertia of the upper arm body.
    virtual const MotionVector<>& getUpperArmInertia() const = 0;
    /// 返回 moments of inertia of the lateral body.
    virtual const MotionVector<>& getLateralInertia() const = 0;
    /// 返回 moments of inertia of the trailing link body.
    virtual const MotionVector<>& getTrailingLinkInertia() const = 0;
    /// 返回 moments of inertia of the upright body.
    virtual const MotionVector<>& getUprightInertia() const = 0;
    /// 返回 moments of inertia of the tierod body.
    virtual const MotionVector<> getTierodInertia() const { return MotionVector<>(0); }

    /// 返回 inertia of the axle shaft.
    virtual double getAxleInertia() const = 0;

    /// 返回 radius of the upper arm body (visualization only).
    virtual double getUpperArmRadius() const = 0;
    /// 返回 radius of the lateral body (visualization only).
    virtual double getLateralRadius() const = 0;
    /// 返回 radius of the trailing link body (visualization only).
    virtual double getTrailingLinkRadius() const = 0;
    /// 返回 radius of the upright body (visualization only).
    virtual double getUprightRadius() const = 0;
    /// 返回 radius of the tierod body (visualization only).
    virtual double getTierodRadius() const { return 0; }

    /// 返回 free (rest) length of the spring element.
    virtual double getSpringRestLength() const = 0;
    /// 返回 functor object for spring force.
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> getSpringForceFunctor() const = 0;
    /// 返回 functor object for shock force.
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> getShockForceFunctor() const = 0;

    /// Return stiffness and damping data for the tierod bushings.
    /// Used only if tierod bodies are defined (see UseTierodBody).
    /// Returning nullptr (default) results in using kinematic joints (spherical + universal).
    virtual std::shared_ptr<MotionVehicleBushingData> getTierodBushingData() const { return nullptr; }

    std::shared_ptr<MotionBody> m_upright[2];       ///< upright bodies (left/right)
    std::shared_ptr<MotionBody> m_upperArm[2];      ///< upper arm bodies (left/right)
    std::shared_ptr<MotionBody> m_lateral[2];       ///< lateral bodies (left/right)
    std::shared_ptr<MotionBody> m_trailingLink[2];  ///< trailing link bodies (left/right)
    std::shared_ptr<MotionBody> m_tierod[2];        ///< tierod bodies, if used (left/right)

    std::shared_ptr<MotionLinkLockRevolute> m_revoluteUA[2];                ///< 底盘-UA revolute (left/right)
    std::shared_ptr<MotionLinkLockSpherical> m_sphericalUA[2];              ///< upright-UA spherical (left/right)
    std::shared_ptr<MotionLinkUniversal> m_universalLateralChassis[2];      ///< 底盘-lateral universal (left/right)
    std::shared_ptr<MotionLinkLockSpherical> m_sphericalLateralUpright[2];  ///< upright-lateral spherical (left/right)
    std::shared_ptr<MotionLinkUniversal> m_universalTLChassis[2];      ///< 底盘-trailing link universal (left/right)
    std::shared_ptr<MotionLinkLockSpherical> m_sphericalTLUpright[2];  ///< upright-trailing link spherical (left/right)

    std::shared_ptr<MotionLinkDistance> m_distTierod[2];       ///< tierod distance constraints (left/right)
    std::shared_ptr<MotionVehicleJoint> m_sphericalTierod[2];  ///< tierod-upright spherical joints (left/right)
    std::shared_ptr<MotionVehicleJoint> m_universalTierod[2];  ///< tierod-底盘 universal joints (left/right)

    std::shared_ptr<MotionLinkTSDA> m_shock[2];   ///< spring links (left/right)
    std::shared_ptr<MotionLinkTSDA> m_spring[2];  ///< shock links (left/right)

  private:
    // Hardpoint absolute locations and directions
    std::vector<MotionVector<>> m_pointsL;
    std::vector<MotionVector<>> m_pointsR;

    std::vector<MotionVector<>> m_dirsL;
    std::vector<MotionVector<>> m_dirsR;

    void InitializeSide(VehicleSide side,
                        std::shared_ptr<MotionChassis> chassis,
                        std::shared_ptr<MotionBody> tierod_body,
                        const std::vector<MotionVector<>>& points,
                        const std::vector<MotionVector<>>& dirs,
                        double ang_vel);

    static void AddVisualizationUpperArm(std::shared_ptr<MotionBody> arm,
                                         const MotionVector<> pt_F,
                                         const MotionVector<> pt_B,
                                         const MotionVector<> pt_U,
                                         double radius);
    static void AddVisualizationLateral(std::shared_ptr<MotionBody> rod,
                                        const MotionVector<> pt_C,
                                        const MotionVector<> pt_U,
                                        double radius);
    static void AddVisualizationTrailingLink(std::shared_ptr<MotionBody> link,
                                             const MotionVector<> pt_C,
                                             const MotionVector<> pt_S,
                                             const MotionVector<> pt_U,
                                             double radius);
    static void AddVisualizationUpright(std::shared_ptr<MotionBody> upright,
                                        const MotionVector<> pt_UA,
                                        const MotionVector<> pt_TR,
                                        const MotionVector<> pt_TL,
                                        const MotionVector<> pt_T,
                                        const MotionVector<> pt_U,
                                        double radius);
    static void AddVisualizationTierod(std::shared_ptr<MotionBody> tierod,
                                       const MotionVector<> pt_C,
                                       const MotionVector<> pt_U,
                                       double radius);

    virtual void ExportComponentList(rapidjson::Document& jsonDocument) const override;

    virtual void Output(MotionVehicleOutput& database) const override;

    static const std::string m_pointNames[NUM_POINTS];
};

/// @} vehicle_wheeled_悬架

}  // end namespace vehicle
}  // end namespace motion

#endif
