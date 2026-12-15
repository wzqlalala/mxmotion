#ifndef MOTION_DOUBLEWISHBONEREDUCED_H
#define MOTION_DOUBLEWISHBONEREDUCED_H

#include <vector>

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/Suspension.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_悬架
/// @{

/// 基类 for a double-A arm 悬架 modeled with distance constraints.
/// Derived from MotionSuspension, but still an abstract bas class.
///
/// The 悬架 subsystem is modeled with respect to a right-handed frame,
/// with X pointing towards the front, Y to the left, and Z up (ISO standard).
/// The 悬架 reference frame is assumed to be always aligned with that of
/// the vehicle.  When attached to a 底盘, only an offset is provided.
///
/// All point locations are assumed to be given for the left half of the
/// 悬架 and will be mirrored (reflecting the y coordinates) to construct
/// the right side.
class MOTION_VEHICLE_API MotionDoubleWishboneReduced : public MotionSuspension {
  public:
    MotionDoubleWishboneReduced(const std::string& name  ///< [in] name of the subsystem
                            );

    virtual ~MotionDoubleWishboneReduced();

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "DoubleWishboneReduced"; }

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

    /// 获取一个 handle to the specified shock (spring-damper) element.
    std::shared_ptr<MotionLinkTSDA> GetShock(VehicleSide side) const { return m_shock[side]; }

    /// Return current 悬架 forces (spring and shock) on the specified side.
    /// Since this 悬架 type has a combined spring-damper element, the same information is duplicated in the
    /// "spring" and "shock" members of the return struct.
    virtual MotionSuspension::Force ReportSuspensionForce(VehicleSide side) const override;

    /// Specify the 悬架 body on the specified side to attach a possible antirollbar subsystem.
    /// 返回 corresponding upright body.
    virtual std::shared_ptr<MotionBody> GetAntirollBody(VehicleSide side) const override { return m_upright[side]; }

    /// Log current constraint violations.
    virtual void LogConstraintViolations(VehicleSide side) override;

  protected:
    /// Identifiers for the various hardpoints.
    enum PointId {
        SPINDLE,   ///< spindle location
        UPRIGHT,   ///< upright location
        UCA_F,     ///< upper control arm, 底盘 front
        UCA_B,     ///< upper control arm, 底盘 back
        UCA_U,     ///< upper control arm, upright
        LCA_F,     ///< lower control arm, 底盘 front
        LCA_B,     ///< lower control arm, 底盘 back
        LCA_U,     ///< lower control arm, upright
        SHOCK_C,   ///< shock, 底盘
        SHOCK_U,   ///< shock, upright
        TIEROD_C,  ///< tierod, 底盘
        TIEROD_U,  ///< tierod, upright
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

    /// 返回 mass of the spindle body.
    virtual double getSpindleMass() const = 0;
    /// 返回 mass of the upright body.
    virtual double getUprightMass() const = 0;

    /// 返回 moments of inertia of the spindle body.
    virtual const MotionVector<>& getSpindleInertia() const = 0;
    /// 返回 moments of inertia of the upright body.
    virtual const MotionVector<>& getUprightInertia() const = 0;

    /// 返回 inertia of the axle shaft.
    virtual double getAxleInertia() const = 0;

    /// 返回 radius of the upright body (visualization only).
    virtual double getUprightRadius() const = 0;

    /// 返回 free (rest) length of the spring-damper element.
    virtual double getSpringRestLength() const = 0;
    /// 返回 functor object for shock force (spring-damper).
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> getShockForceFunctor() const = 0;

    std::shared_ptr<MotionBody> m_upright[2];  ///< handles to the upright bodies (left/right)

    std::shared_ptr<MotionLinkDistance> m_distUCA_F[2];   ///< handles to the front UCA distance constraints (left/right)
    std::shared_ptr<MotionLinkDistance> m_distUCA_B[2];   ///< handles to the back UCA distance constraints (left/right)
    std::shared_ptr<MotionLinkDistance> m_distLCA_F[2];   ///< handles to the front LCA distance constraints (left/right)
    std::shared_ptr<MotionLinkDistance> m_distLCA_B[2];   ///< handles to the back LCA distance constraints (left/right)
    std::shared_ptr<MotionLinkDistance> m_distTierod[2];  ///< handles to the tierod distance constraints (left/right)

    std::shared_ptr<MotionLinkTSDA> m_shock[2];  ///< handles to the spring-damper force elements (left/right)

  private:
    // Hardpoint absolute locations
    std::vector<MotionVector<>> m_pointsL;
    std::vector<MotionVector<>> m_pointsR;

    void InitializeSide(VehicleSide side,
                        std::shared_ptr<MotionBodyAuxRef> chassis,
                        std::shared_ptr<MotionBody> tierod_body,
                        const std::vector<MotionVector<>>& points,
                        double ang_vel);

    static void AddVisualizationUpright(std::shared_ptr<MotionBody> upright,
                                        const MotionVector<> pt_C,
                                        const MotionVector<> pt_U,
                                        const MotionVector<> pt_L,
                                        const MotionVector<> pt_T,
                                        double radius);

    virtual void ExportComponentList(rapidjson::Document& jsonDocument) const override;

    virtual void Output(MotionVehicleOutput& database) const override;
};

/// @} vehicle_wheeled_悬架

}  // end namespace vehicle
}  // end namespace motion

#endif
