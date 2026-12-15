#ifndef MOTION_SOLID_BELLCRANK_3LINK_AXLE_H
#define MOTION_SOLID_BELLCRANK_3LINK_AXLE_H

#include <vector>

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/Suspension.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_悬架
/// @{

/// 基类 for a coil-spring or air-spring solid axle 悬架, typically
/// combined with the rotary arm 转向.
///
/// The 悬架 subsystem is modeled with respect to a right-handed frame,
/// with X pointing towards the front, Y to the left, and Z up (ISO standard).
/// The 悬架 reference frame is assumed to be always aligned with that of
/// the vehicle.  When attached to a 底盘, only an offset is provided.
///
/// All point locations are assumed to be given for the left half of the
/// 悬架 and will be mirrored (reflecting the y coordinates) to construct
/// the right side.
class MOTION_VEHICLE_API MotionSolidBellcrankThreeLinkAxle : public MotionSuspension {
  public:
    MotionSolidBellcrankThreeLinkAxle(const std::string& name  ///< [in] name of the subsystem
    );

    virtual ~MotionSolidBellcrankThreeLinkAxle();

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "SolidBellcrankThreeLinkAxle"; }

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

    /// Log current constraint violations.
    virtual void LogConstraintViolations(VehicleSide side) override;

    void LogHardpointLocations(const MotionVector<>& ref, bool inches = false);

  protected:
    /// Identifiers for the various hardpoints.
    enum PointId {
        SHOCK_A,      ///< shock, axle
        SHOCK_C,      ///< shock, 底盘
        SPRING_A,     ///< spring, axle
        SPRING_C,     ///< spring, 底盘
        SPINDLE,      ///< spindle location
        TRIANGLE_A,   ///< triangle link location on the axle (single point y = 0)
        TRIANGLE_C,   ///< triangle link locationon the 底盘 (two points)
        LINK_A,       ///< longitudinal link location on the axle (two points)
        LINK_C,       ///< longitudinal link location on the 底盘 (two points)
        BELLCRANK_A,  ///< location of revolute joint of bellcrank/axle
        BELLCRANK_D,  ///< location of connection point bellcrank/draglink
        BELLCRANK_T,  ///< location of connection point bellcrank/knuckles
        DRAGLINK_S,   ///< location of connection point draglink/转向
        KNUCKLE_L,    ///< lower point kingpin axis
        KNUCKLE_U,    ///< upper point kingin axis
        KNUCKLE_T,    ///< location of knuckle/tierod connection
        KNUCKLE_CM,   ///< center of mass knuckle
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
    /// 返回 mass of the bellcrank body.
    virtual double getBellcrankMass() const = 0;
    /// 返回 mass of the bellcrank body.
    virtual double getDraglinkMass() const = 0;
    /// 返回 mass of the knuckle body.
    virtual double getKnuckleMass() const = 0;
    /// 返回 mass of the triangle body.
    virtual double getTriangleMass() const = 0;
    /// 返回 mass of the link body.
    virtual double getLinkMass() const = 0;
    /// 返回 mass of the tierod body.
    virtual double getTierodMass() const = 0;

    /// 返回 radius of the axle tube body (visualization only).
    virtual double getAxleTubeRadius() const = 0;

    /// 返回 moments of inertia of the axle tube body.
    virtual const MotionVector<>& getAxleTubeInertia() const = 0;
    /// 返回 moments of inertia of the spindle body.
    virtual const MotionVector<>& getSpindleInertia() const = 0;
    /// 返回 moments of inertia of the spindle body.
    virtual const MotionVector<>& getBellcrankInertia() const = 0;
    /// 返回 moments of inertia of the spindle body.
    virtual const MotionVector<>& getDraglinkInertia() const = 0;
    /// 返回 moments of inertia of the spindle body.
    virtual const MotionVector<>& getKnuckleInertia() const = 0;
    /// 返回 moments of inertia of the triangle body.
    virtual const MotionVector<>& getTriangleInertia() const = 0;
    /// 返回 moments of inertia of the link body.
    virtual const MotionVector<>& getLinkInertia() const = 0;
    /// 返回 moments of inertia of the tierod body.
    virtual const MotionVector<>& getTierodInertia() const = 0;

    /// 返回 inertia of the axle shaft.
    virtual double getAxleInertia() const = 0;

    /// 返回 free (rest) length of the spring element.
    virtual double getSpringRestLength() const = 0;
    /// 返回 functor object for spring force.
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> getSpringForceFunctor() const = 0;
    /// 返回 functor object for shock force.
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> getShockForceFunctor() const = 0;

    std::shared_ptr<MotionBody> m_axleTube;    ///< axle tube body
    std::shared_ptr<MotionBody> m_bellcrank;   ///< bellcrank body
    std::shared_ptr<MotionBody> m_knuckle[2];  ///< knuckle body
    std::shared_ptr<MotionBody> m_draglink;    ///< draglink body

    std::shared_ptr<MotionLinkLockRevolute> m_revBellcrank;        ///< rotation about z-axis
    std::shared_ptr<MotionLinkLockSpherical> m_sphericalDraglink;  ///< connection draglink/转向
    std::shared_ptr<MotionLinkUniversal> m_universalDraglink;      ///< connection draglink/bellcrank
    std::shared_ptr<MotionLinkLockRevolute> m_revKingpin[2];       ///< kingpin rotational axis joint

    std::shared_ptr<MotionBody> m_triangleBody;              ///< axle guide body with spherical link and rotary link
    std::shared_ptr<MotionLinkLockRevolute> m_triangleRev;   ///< triangle to 底盘 revolute joint
    std::shared_ptr<MotionLinkLockSpherical> m_triangleSph;  ///< triangle to axle tube spherical joint

    std::shared_ptr<MotionBody> m_linkBody[2];  ///< axle guide body with spherical link and universal link
    std::shared_ptr<MotionLinkUniversal> m_linkBodyToChassis[2];
    std::shared_ptr<MotionLinkLockSpherical> m_linkBodyToAxleTube[2];

    std::shared_ptr<MotionBody> m_tierodBody[2];                          ///< tierod bodies
    std::shared_ptr<MotionLinkLockSpherical> m_tierodBodyToKnuckle[2];    ///< tierod-knuckle connection
    std::shared_ptr<MotionLinkLockSpherical> m_tierodBodyToBellcrank[2];  ///< tierod-bellcranck connection

    std::shared_ptr<MotionLinkTSDA> m_shock[2];   ///< spring links (L/R)
    std::shared_ptr<MotionLinkTSDA> m_spring[2];  ///< shock links (L/R)

  private:
    // Hardpoint absolute locations
    std::vector<MotionVector<>> m_pointsL;
    std::vector<MotionVector<>> m_pointsR;

    // Points for axle tube visualization
    MotionVector<> m_axleOuterL;
    MotionVector<> m_axleOuterR;

    // Points for triangle visualization
    MotionVector<> m_triangle_sph_point;
    MotionVector<> m_triangle_left_point;
    MotionVector<> m_triangle_right_point;

    // Points for link visualization
    MotionVector<> m_link_axleL;
    MotionVector<> m_link_axleR;
    MotionVector<> m_link_chassisL;
    MotionVector<> m_link_chassisR;

    // Points for tierod visualization
    MotionVector<> m_tierodOuterL;
    MotionVector<> m_tierodOuterR;
    MotionVector<> m_tierodInnerL;
    MotionVector<> m_tierodInnerR;

    void InitializeSide(VehicleSide side,
                        std::shared_ptr<MotionBodyAuxRef> chassis,
                        std::shared_ptr<MotionBody> tierod_body,
                        const std::vector<MotionVector<>>& points,
                        double ang_vel);

    static void AddVisualizationLink(std::shared_ptr<MotionBody> body,
                                     const MotionVector<> pt_1,
                                     const MotionVector<> pt_2,
                                     double radius,
                                     const MotionColor& color);

    virtual void ExportComponentList(rapidjson::Document& jsonDocument) const override;

    virtual void Output(MotionVehicleOutput& database) const override;

    static const std::string m_pointNames[NUM_POINTS];
};

/// @} vehicle_wheeled_悬架

}  // end namespace vehicle
}  // end namespace motion

#endif
