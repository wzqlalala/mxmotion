#ifndef MOTION_MACPHERSONSTRUT_H
#define MOTION_MACPHERSONSTRUT_H

#include <vector>

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/Suspension.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_悬架
/// @{

/// 基类 for a MacPherson strut modeled with bodies and constraints.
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
class MOTION_VEHICLE_API MotionMacPhersonStrut : public MotionSuspension {
  public:
    virtual ~MotionMacPhersonStrut();

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "MacPhersonStrut"; }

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

    /// Global coordinates, LCA ball joint position
    MotionVector<> Get_LCA_sph_pos(VehicleSide side) { return m_sphericalLCA[side]->GetPos(); }

    /// Log current constraint violations.
    virtual void LogConstraintViolations(VehicleSide side) override;

    /// Specify the 悬架 body on the specified side to attach a possible antirollbar subsystem.
    /// 返回 corresponding lower control arm.
    virtual std::shared_ptr<MotionBody> GetAntirollBody(VehicleSide side) const override { return m_LCA[side]; }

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
        LCA_F,     ///< lower control arm, 底盘 front
        LCA_B,     ///< lower control arm, 底盘 back
        LCA_U,     ///< lower control arm, upright
        LCA_CM,    ///< lower control arm, center of mass
        SHOCK_C,   ///< shock, 底盘
        SHOCK_U,   ///< shock, upright
        SPRING_C,  ///< spring, 底盘
        SPRING_U,  ///< spring, upright
        TIEROD_C,  ///< tierod, 底盘
        TIEROD_U,  ///< tierod, upright
        NUM_POINTS
    };

    MotionMacPhersonStrut(const std::string& name  ///< [in] name of the subsystem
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

    /// 返回 camber angle, in radians (default: 0).
    virtual double getCamberAngle() const { return 0; }

    /// 返回 toe angle, in radians (default: 0).
    /// A positive value indicates toe-in, a negative value indicates toe-out.
    virtual double getToeAngle() const { return 0; }

    /// 返回 mass of the spindle body.
    virtual double getSpindleMass() const = 0;
    /// 返回 mass of the strut body.
    virtual double getStrutMass() const = 0;
    /// 返回 mass of the lower control body.
    virtual double getLCAMass() const = 0;
    /// 返回 mass of the upright body.
    virtual double getUprightMass() const = 0;
    /// 返回 mass of the tierod body.
    virtual double getTierodMass() const { return 0; }

    /// 返回 moments of inertia of the spindle body.
    virtual const MotionVector<>& getSpindleInertia() const = 0;
    /// 返回 moments of inertia of the strut body.
    virtual const MotionVector<>& getStrutInertia() const = 0;
    /// 返回 moments of inertia of the lower control arm body.
    virtual const MotionVector<>& getLCAInertia() const = 0;
    /// 返回 moments of inertia of the upright body.
    virtual const MotionVector<>& getUprightInertia() const = 0;
    /// 返回 moments of inertia of the tierod body.
    virtual const MotionVector<> getTierodInertia() const { return MotionVector<>(0); }

    /// 返回 inertia of the axle shaft.
    virtual double getAxleInertia() const = 0;

    /// 返回 radius of the strut body (visualization only).
    virtual double getStrutRadius() const = 0;
    /// 返回 radius of the lower control arm body (visualization only).
    virtual double getLCARadius() const = 0;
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

    /// Return stiffness and damping data for the LCA bushing.
    /// Returning nullptr (default) results in using a kinematic revolute joint.
    virtual std::shared_ptr<MotionVehicleBushingData> getLCABushingData() const { return nullptr; }
    /// Return stiffness and damping data for the tierod bushings.
    /// Used only if tierod bodies are defined (see UseTierodBody).
    /// Returning nullptr (default) results in using kinematic joints (spherical + universal).
    virtual std::shared_ptr<MotionVehicleBushingData> getTierodBushingData() const { return nullptr; }

    std::shared_ptr<MotionBody> m_upright[2];  ///< upright bodies (left/right)
    std::shared_ptr<MotionBody> m_strut[2];    ///< upper control arm bodies (left/right)
    std::shared_ptr<MotionBody> m_LCA[2];      ///< lower control arm bodies (left/right)
    std::shared_ptr<MotionBody> m_tierod[2];   ///< tierod bodies, if used (left/right)

    std::shared_ptr<MotionLinkLockCylindrical> m_cylindricalStrut[2];  ///< strut-LCA cylindrical joints (left/right)
    std::shared_ptr<MotionLinkUniversal> m_universalStrut[2];          ///< 底盘-strut universal joints (left/right)
    std::shared_ptr<MotionVehicleJoint> m_revoluteLCA[2];              ///< 底盘-LCA revolute joints (left/right)
    std::shared_ptr<MotionVehicleJoint> m_sphericalLCA[2];             ///< upright-LCA spherical joints (left/right)

    std::shared_ptr<MotionLinkDistance> m_distTierod[2];       ///< tierod distance constraints (left/right)
    std::shared_ptr<MotionVehicleJoint> m_sphericalTierod[2];  ///< tierod-upright spherical joints (left/right)
    std::shared_ptr<MotionVehicleJoint> m_universalTierod[2];  ///< tierod-底盘 universal joints (left/right)

    std::shared_ptr<MotionLinkTSDA> m_shock[2];   ///< spring links (left/right)
    std::shared_ptr<MotionLinkTSDA> m_spring[2];  ///< shock links (left/right)

  private:
    // Hardpoint absolute locations
    std::vector<MotionVector<>> m_pointsL;
    std::vector<MotionVector<>> m_pointsR;

    void InitializeSide(VehicleSide side,
                        std::shared_ptr<MotionChassis> chassis,
                        std::shared_ptr<MotionBody> tierod_body,
                        const std::vector<MotionVector<>>& points,
                        double ang_vel);

    static void AddVisualizationStrut(std::shared_ptr<MotionBody> strut,
                                       const MotionVector<> pt_c,
                                       const MotionVector<> pt_u,
                                       double radius);
    static void AddVisualizationControlArm(std::shared_ptr<MotionBody> arm,
                                           const MotionVector<> pt_F,
                                           const MotionVector<> pt_B,
                                           const MotionVector<> pt_U,
                                           double radius);
    static void AddVisualizationUpright(std::shared_ptr<MotionBody> upright,
                                        const MotionVector<> pt_C,
                                        const MotionVector<> pt_S,
                                        const MotionVector<> pt_L,
                                        const MotionVector<> pt_T,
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
