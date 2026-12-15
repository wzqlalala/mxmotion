#ifndef MOTION_SAETOEBARLEAFSPRINGAXLE_H
#define MOTION_SAETOEBARLEAFSPRINGAXLE_H

#include <vector>

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/Suspension.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_悬架
/// @{
/// 基类 for a steerable leaf-spring solid axle 悬架.
/// Derived from MotionSuspension, but still an abstract base class.
///
/// This implementation follows the SAE Spring Design Handbook, which shows the use
/// of a kinematic leafspring model made of three links. The three 'links' are
/// front leaf / clamp / rear leaf / shackle. The clamp is considered as rigid
/// and part of the axle tube in the SAE book. In thismotion model we had to
/// split the clamp into two separate bodies clampA and clampB. Both are connected
/// via a rotational joint around Z. This was necessary because we need to mimic
/// the lateral compliance of the leafspring. The leaves (front and rear) are connected
/// to clampA rsp. clampB via rotational joints around Y. The frontleaf also connects
/// to the 底盘 with a spherical joint, while the rearleaf connects to the shackle
/// body with a sperical joint. The shackle body connects to the 底盘 via a
/// rotational joint around Y.
///
/// The vertical stiffnesses are simulated by the rotational springs of the frontleaf
/// and the rearleaf while the lateral stiffnesses are simulated by the rotational
/// joints of the clamp bodies.
///
/// For the stiffness parameters the user can take the desired translatoric vertical
/// stiffness devided by two (we have two leaves). The preload can be set as a
/// vertical force devided by two. The conversion to the rotary setup is made
/// automatically.
///
/// The SAE model allows to consider the correct axle movement due to wheel travel.
/// It is possible to consider the tie-up mode due to longitudinal forces (breaking).
/// It also possible to use different stiffnesses for the front leaf and the rear
/// leaf, many practical designs use this to avoid tie-up problems.
///
/// The 悬架 subsystem is modeled with respect to a right-handed frame,
/// with X pointing towards the front, Y to the left, and Z up (ISO standard).
/// The 悬架 reference frame is assumed to be always aligned with that of
/// the vehicle.  When attached to a 底盘, only an offset is provided.
/// The 悬架 subsystem is modeled with respect to a right-handed frame,
/// with X pointing towards the front, Y to the left, and Z up (ISO standard).
/// The 悬架 reference frame is assumed to be always aligned with that of
/// the vehicle.  When attached to a 底盘, only an offset is provided.
///
/// All point locations are assumed to be given for the left half of the
/// 悬架 and will be mirrored (reflecting the y coordinates) to construct
/// the right side.
class MOTION_VEHICLE_API MotionSAEToeBarLeafspringAxle : public MotionSuspension {
  public:
    MotionSAEToeBarLeafspringAxle(const std::string& name  ///< [in] name of the subsystem
    );

    virtual ~MotionSAEToeBarLeafspringAxle();

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "SAEToeBarLeafspringAxle"; }

    /// Specify whether or not this 悬架 can be steered.
    virtual bool IsSteerable() const final override { return true; }

    /// Specify whether or not this is an independent 悬架.
    virtual bool IsIndependent() const final override { return false; }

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

    /// 获取 current turning angle of the kingpin joint
    double GetKingpinAngleLeft() { return m_revoluteKingpin[0]->GetRelAngle(); }
    double GetKingpinAngleRight() { return m_revoluteKingpin[1]->GetRelAngle(); }

    /// Log current constraint violations.
    virtual void LogConstraintViolations(VehicleSide side) override;

    void LogHardpointLocations(const MotionVector<>& ref, bool inches = false);

  protected:
    /// Identifiers for the various hardpoints.
    enum PointId {
        SHOCK_A,       ///< shock, axle
        SHOCK_C,       ///< shock, 底盘
        KNUCKLE_L,     ///< lower knuckle point
        KNUCKLE_U,     ///< upper knuckle point
        KNUCKLE_DRL,   ///< knuckle to draglink
        SPRING_A,      ///< spring, axle
        SPRING_C,      ///< spring, 底盘
        TIEROD_K,      ///< tierod, knuckle
        SPINDLE,       ///< spindle location
        KNUCKLE_CM,    ///< knuckle, center of mass
        DRAGLINK_C,    ///< draglink, 底盘
        CLAMP_A,       ///< foremost point of the clamped part of the leafspring on the axle tube
        CLAMP_B,       ///< rearmost point of the clamped part of the leafspring on the axle tube
        FRONT_HANGER,  ///< connection point of the front leaf / shackle to the 底盘
        REAR_HANGER,   ///< connection point of the rear leaf / shackle to the 底盘
        SHACKLE,       ///< connection point of the shackle and the front/rear leaf
        NUM_POINTS
    };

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

    /// 返回 center of mass of the axle tube.
    virtual const MotionVector<> getAxleTubeCOM() const = 0;

    /// 返回 mass of the axle tube body.
    virtual double getAxleTubeMass() const = 0;
    /// 返回 mass of the spindle body.
    virtual double getSpindleMass() const = 0;
    /// 返回 mass of the knuckle body.
    virtual double getKnuckleMass() const = 0;
    /// 返回 mass of the tierod body.
    virtual double getTierodMass() const = 0;
    /// 返回 mass of the draglink body.
    virtual double getDraglinkMass() const = 0;

    /// 返回 mass of the frontleaf body.
    virtual double getFrontLeafMass() const = 0;
    /// 返回 mass of the rearleaf body.
    virtual double getRearLeafMass() const = 0;
    /// 返回 mass of the half clamp body.
    virtual double getClampMass() const = 0;
    /// 返回 mass of the shackle body.
    virtual double getShackleMass() const = 0;

    /// 返回 radius of the axle tube body (visualization only).
    virtual double getAxleTubeRadius() const = 0;
    /// 返回 radius of the knuckle body (visualization only).
    virtual double getKnuckleRadius() const = 0;
    /// 返回 radius of the tierod body (visualization only).
    virtual double getTierodRadius() const = 0;
    /// 返回 radius of the draglink body (visualization only).
    virtual double getDraglinkRadius() const = 0;

    /// 返回 moments of inertia of the axle tube body.
    virtual const MotionVector<>& getAxleTubeInertia() const = 0;
    /// 返回 moments of inertia of the spindle body.
    virtual const MotionVector<>& getSpindleInertia() const = 0;
    /// 返回 moments of inertia of the knuckle body.
    virtual const MotionVector<>& getKnuckleInertia() const = 0;
    /// 返回 moments of inertia of the tierod body.
    virtual const MotionVector<>& getTierodInertia() const = 0;
    /// 返回 moments of inertia of the draglink body.
    virtual const MotionVector<>& getDraglinkInertia() const = 0;

    /// 返回 moments of inertia of the frontleaf body.
    virtual const MotionVector<>& getFrontLeafInertia() const = 0;
    /// 返回 moments of inertia of the frontleaf body.
    virtual const MotionVector<>& getRearLeafInertia() const = 0;
    /// 返回 moments of inertia of the half leafclamp body.
    virtual const MotionVector<>& getClampInertia() const = 0;
    /// 返回 moments of inertia of the shackle body.
    virtual const MotionVector<>& getShackleInertia() const = 0;

    /// 返回 inertia of the axle shaft.
    virtual double getAxleInertia() const = 0;

    // double getDensity() { return 7850.0; }  // density of steel

    /// 返回 height of the leaf (for visualisation and calculation of mass properties)
    // virtual double getLeafHeight() const = 0;
    /// 返回 height of the leaf (for visualisation and calculation of mass properties)
    // virtual double getLeafWidth() const = 0;

    /// 返回 free (rest) length of the spring element.
    virtual double getSpringRestLength() const = 0;
    /// 返回 functor object for spring force.
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> getSpringForceFunctor() const = 0;
    /// 返回 functor object for shock force.
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> getShockForceFunctor() const = 0;

    virtual std::shared_ptr<MotionLinkRSDA::TorqueFunctor> getLatTorqueFunctorA() const = 0;
    virtual std::shared_ptr<MotionLinkRSDA::TorqueFunctor> getLatTorqueFunctorB() const = 0;

    virtual std::shared_ptr<MotionLinkRSDA::TorqueFunctor> getVertTorqueFunctorA() const = 0;
    virtual std::shared_ptr<MotionLinkRSDA::TorqueFunctor> getVertTorqueFunctorB() const = 0;

    /// Returns topolology flag for knuckle/draglink connection
    virtual bool isLeftKnuckleActuated() { return true; }

    /// Return stiffness and damping data for the shackle bushing.
    /// Returning nullptr (default) results in using a kinematic revolute joint.
    virtual std::shared_ptr<MotionVehicleBushingData> getShackleBushingData() const { return nullptr; }
    /// Return stiffness and damping data for the clamp bushing.
    /// Returning nullptr (default) results in using a kinematic revolute joint.
    virtual std::shared_ptr<MotionVehicleBushingData> getClampBushingData() const { return nullptr; }
    /// Return stiffness and damping data for the leafspring bushing.
    /// Returning nullptr (default) results in using a kinematic revolute joint.
    virtual std::shared_ptr<MotionVehicleBushingData> getLeafspringBushingData() const { return nullptr; }

    std::shared_ptr<MotionBody> m_axleTube;    ///< axle tube body
    std::shared_ptr<MotionBody> m_tierod;      ///< tierod body
    std::shared_ptr<MotionBody> m_draglink;    ///< draglink body
    std::shared_ptr<MotionBody> m_knuckle[2];  ///< knuckle bodies (L/R)

    std::shared_ptr<MotionLinkLockSpherical> m_sphericalTierod;        ///< knuckle-tierod spherical joint (left)
    std::shared_ptr<MotionLinkLockSpherical> m_sphericalDraglink;      ///< draglink-底盘 spherical joint (left)
    std::shared_ptr<MotionLinkUniversal> m_universalDraglink;          ///< draglink-bellCrank universal joint (left)
    std::shared_ptr<MotionLinkUniversal> m_universalTierod;            ///< knuckle-tierod universal joint (right)
    std::shared_ptr<MotionLinkLockRevolute> m_revoluteKingpin[2];      ///< knuckle-axle tube revolute joints (L/R)

    std::shared_ptr<MotionLinkTSDA> m_shock[2];   ///< spring links (L/R)
    std::shared_ptr<MotionLinkTSDA> m_spring[2];  ///< shock links (L/R)

    // Leafspring related elements
    std::shared_ptr<MotionBody> m_shackle[2];             ///< shackle bodies
    std::shared_ptr<MotionVehicleJoint> m_shackleRev[2];  ///< 底盘-shackle rotational joint

    std::shared_ptr<MotionBody> m_frontleaf[2];                  ///< frontleaf bodies
    std::shared_ptr<MotionLinkLockSpherical> m_frontleafSph[2];  ///< frontleaf-底盘 spherical joint
    std::shared_ptr<MotionVehicleJoint> m_frontleafRev[2];       ///< frontleaf-clampA rotational joint

    std::shared_ptr<MotionBody> m_rearleaf[2];                  ///< rearleaf bodies
    std::shared_ptr<MotionLinkLockSpherical> m_rearleafSph[2];  ///< rearleaf-底盘 spherical joint
    std::shared_ptr<MotionVehicleJoint> m_rearleafRev[2];       ///< rearleaf-clampB rotational joint

    std::shared_ptr<MotionBody> m_clampA[2];             ///< clampA bodies
    std::shared_ptr<MotionVehicleJoint> m_clampARev[2];  ///< clampA-axleTube rotational joint Z

    std::shared_ptr<MotionBody> m_clampB[2];             ///< clampB bodies
    std::shared_ptr<MotionVehicleJoint> m_clampBRev[2];  ///< clampB-axleTube rotational joint Z

    std::shared_ptr<MotionLinkRSDA> m_latRotSpringA[2];  ///< mimics lateral stiffness of frontleaf
    std::shared_ptr<MotionLinkRSDA> m_latRotSpringB[2];  ///< mimics lateral stiffness of rearleaf

    std::shared_ptr<MotionLinkRSDA> m_vertRotSpringA[2];  ///< mimics vertical stiffness of frontleaf
    std::shared_ptr<MotionLinkRSDA> m_vertRotSpringB[2];  ///< mimics vertical stiffness of rearleaf

  private:
    // Hardpoint absolute locations
    std::vector<MotionVector<>> m_pointsL;
    std::vector<MotionVector<>> m_pointsR;

    // Points for axle tube visualization
    MotionVector<> m_axleOuterL;
    MotionVector<> m_axleOuterR;

    // Points for tierod visualization
    MotionVector<> m_tierodOuterL;
    MotionVector<> m_tierodOuterR;

    // Left or right knuckle is actuated by draglink?
    bool m_left_knuckle_steers;

    void InitializeSide(VehicleSide side,
                        std::shared_ptr<MotionChassis> chassis,
                        const std::vector<MotionVector<>>& points,
                        double ang_vel);

    static void AddVisualizationLink(std::shared_ptr<MotionBody> body,
                                     const MotionVector<> pt_1,
                                     const MotionVector<> pt_2,
                                     double radius,
                                     const MotionColor& color);

    static void AddVisualizationKnuckle(std::shared_ptr<MotionBody> knuckle,
                                        const MotionVector<> pt_U,
                                        const MotionVector<> pt_L,
                                        const MotionVector<> pt_T,
                                        double radius);

    virtual void ExportComponentList(rapidjson::Document& jsonDocument) const override;

    virtual void Output(MotionVehicleOutput& database) const override;

    static const std::string m_pointNames[NUM_POINTS];
};

/// @} vehicle_wheeled_悬架

}  // end namespace vehicle
}  // end namespace motion

#endif
