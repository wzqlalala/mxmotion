#ifndef MOTION_HENDRICKSON_PRIMAXX_H
#define MOTION_HENDRICKSON_PRIMAXX_H

#include <vector>

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/Suspension.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_悬架
/// @{

/// 基类 for a Hendrickson PRIMAXX EX 悬架.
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
class MOTION_VEHICLE_API MotionHendricksonPRIMAXX : public MotionSuspension {
  public:
    virtual ~MotionHendricksonPRIMAXX();

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "HendricksonPRIMAXX"; }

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

    /// Return current 悬架 forces (spring and shock) on the specified side.
    /// For this particular 悬架, the return struct contains information about the LB force element in its
    /// "spring" members and information about the AH force element in its "shock" members.
    virtual MotionSuspension::Force ReportSuspensionForce(VehicleSide side) const override;

    /// There could be a spring (coil or air) and damper element between 底盘 and lower beam
    /// and a second spring and damper element between 底盘 and housing

    /// Spring (coil or air) and damper element between 底盘 and lower beam (LB)
    /// 获取 force in the air spring (coil or spring) and a damper element

    /// 获取 force in the spring-damper element.
    double GetShockLBForce(VehicleSide side) const { return m_shockLB[side]->GetForce(); }

    /// 获取 current length of the spring-damper element.
    double GetShockLBLength(VehicleSide side) const { return m_shockLB[side]->GetLength(); }

    /// 获取 current deformation velocity of the spring-damper element.
    double GetShockLBVelocity(VehicleSide side) const { return m_shockLB[side]->GetVelocity(); }

    /// Spring (coil or air) and damper element between 底盘 and axle housing (AH)
    /// 获取 force in the air spring (coil or spring) and a damper element

    /// 获取 force in the spring-damper element.
    double GetShockAHForce(VehicleSide side) const { return m_shockAH[side]->GetForce(); }

    /// 获取 current length of the spring-damper element.
    double GetShockAHLength(VehicleSide side) const { return m_shockAH[side]->GetLength(); }

    /// 获取 current deformation velocity of the spring-damper element.
    double GetShockAHVelocity(VehicleSide side) const { return m_shockAH[side]->GetVelocity(); }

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
        SPINDLE,       ///< spindle location
        KNUCKLE_L,     ///< lower knuckle point
        KNUCKLE_U,     ///< upper knuckle point
        TIEROD_C,      ///< tierod, 底盘
        TIEROD_K,      ///< tierod, knuckle
        TORQUEROD_C,   ///< torquerod, 底盘
        TORQUEROD_AH,  ///< torquerod, axle housing (AH)
        LOWERBEAM_C,   ///< lowerbeam, 底盘
        LOWERBEAM_AH,  ///< lowerbeam, axle housing (AH)
        LOWERBEAM_TB,  ///< lowerbeam, transverse beam
        SHOCKAH_C,     ///< shock at axle housing (AH), chasis
        SHOCKAH_AH,    ///< shock at axle housing (AH), axle housing
        SHOCKLB_C,     ///< shock at lower beam (LB), chasis
        SHOCKLB_LB,    ///< shock at lower beam (LB), lower beam
        KNUCKLE_CM,    ///< knuckle, center of mass
        TORQUEROD_CM,  ///< torquerod, center of mass
        LOWERBEAM_CM,  ///< lowerbeam, center of mass
        NUM_POINTS
    };

    /// Identifiers for the various vectors.
    enum DirectionId {
        UNIV_AXIS_LOWERBEAM_BEAM,     ///< universal joint (lowerbeam, beam side)
        UNIV_AXIS_LOWERBEAM_CHASSIS,  ///< universal joint (lowerbeam, 底盘 side)
        UNIV_AXIS_TORQUEROD_ROD,      ///< universal joint (torquerod, rod side)
        UNIV_AXIS_TORQUEROD_CHASSIS,  ///< universal joint (torquerod, chasis side)
        NUM_DIRS
    };

    MotionHendricksonPRIMAXX(const std::string& name  ///< [in] name of the subsystem
    );

    virtual void InitializeInertiaProperties() override;
    virtual void UpdateInertiaProperties() override;

    /// Indicate whether or not tirod bodies are modelled (default: false).
    /// If false, tierods are modelled using distance constraints.
    /// If true, rigid tierod bodies are created (in which case a derived class must provide the mass and inertia) and
    /// connected either with kinematic joints or bushings (depending on whether or not bushing data is defined).
    virtual bool UseTierodBodies() const { return false; }

    /// 返回 location of the specified hardpoint.
    /// The returned location must be expressed in the 悬架 reference frame.
    virtual const MotionVector<> getLocation(PointId which) = 0;

    ///// 返回 vector of the specified direction.
    virtual const MotionVector<> getDirection(DirectionId which) = 0;

    /// 返回 center of mass of the axle tube.
    virtual const MotionVector<> getAxlehousingCOM() const = 0;

    /// 返回 center of mass of the transverse beam.
    virtual const MotionVector<> getTransversebeamCOM() const = 0;

    /// 返回 mass of the spindle body.
    virtual double getSpindleMass() const = 0;
    /// 返回 mass of the knuckle body.
    virtual double getKnuckleMass() const = 0;
    /// 返回 mass of the torque rod body.
    virtual double getTorquerodMass() const = 0;
    /// 返回 mass of the lower beam body.
    virtual double getLowerbeamMass() const = 0;
    /// 返回 mass of the transverse beam body.
    virtual double getTransversebeamMass() const = 0;
    /// 返回 mass of the axle housing body.
    virtual double getAxlehousingMass() const = 0;
    /// 返回 mass of the tierod body.
    virtual double getTierodMass() const { return 0; }

    /// 返回 moments of inertia of the spindle body.
    virtual const MotionVector<>& getSpindleInertia() const = 0;
    /// 返回 moments of inertia of the knuckle body.
    virtual const MotionVector<>& getKnuckleInertia() const = 0;
    /// 返回 moments of inertia of the torque rod body.
    virtual const MotionVector<>& getTorquerodInertia() const = 0;
    /// 返回 moments of inertia of the lower beam body.
    virtual const MotionVector<>& getLowerbeamInertia() const = 0;
    /// 返回 moments of inertia of the transverse beam body.
    virtual const MotionVector<>& getTransversebeamInertia() const = 0;
    /// 返回 moments of inertia of the axle housing body.
    virtual const MotionVector<>& getAxlehousingInertia() const = 0;
    /// 返回 moments of inertia of the tierod body.
    virtual const MotionVector<> getTierodInertia() const { return MotionVector<>(0); }

    /// 返回 inertia of the axle shaft.
    virtual double getAxleInertia() const = 0;

    /// 返回 radius of the knuckle body (visualization only).
    virtual double getKnuckleRadius() const = 0;
    /// 返回 radius of the torque rod body (visualization only).
    virtual double getTorquerodRadius() const = 0;
    /// 返回 radius of the lower beam body (visualization only).
    virtual double getLowerbeamRadius() const = 0;
    /// 返回 radius of the transverse beam body (visualization only).
    virtual double getTransversebeamRadius() const = 0;
    /// 返回 radius of the axle housing body (visualization only).
    virtual double getAxlehousingRadius() const = 0;
    /// 返回 radius of the tierod body (visualization only).
    virtual double getTierodRadius() const { return 0; }

    // Lower beam spring and damper

    /// 返回 free (rest) length of the spring element.
    virtual double getShockLBRestLength() const = 0;
    /// 返回 functor object for shock force.
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> getShockLBForceCallback() const = 0;

    // Axle housing spring and damper

    /// 返回 free (rest) length of the spring element.
    virtual double getShockAHRestLength() const = 0;
    /// 返回 functor object for shock force.
    virtual std::shared_ptr<MotionLinkTSDA::ForceFunctor> getShockAHForceCallback() const = 0;

    /// Return stiffness and damping data for the tierod bushings.
    /// Used only if tierod bodies are defined (see UseTierodBody).
    /// Returning nullptr (default) results in using kinematic joints (spherical + universal).
    virtual std::shared_ptr<MotionVehicleBushingData> getTierodBushingData() const { return nullptr; }

    std::shared_ptr<MotionBody> m_knuckle[2];      ///< the knuckle bodies (left/right)
    std::shared_ptr<MotionBody> m_torquerod[2];    ///< torquerod bodies (left/right)
    std::shared_ptr<MotionBody> m_lowerbeam[2];    ///< lowerbeam bodies (left/right)
    std::shared_ptr<MotionBody> m_transversebeam;  ///< transversebeam body
    std::shared_ptr<MotionBody> m_axlehousing;     ///< axlehousing body
    std::shared_ptr<MotionBody> m_tierod[2];       ///< tierod bodies, if used (left/right)

    std::shared_ptr<MotionLinkLockRevolute> m_revoluteKingpin[2];      ///< knuckle-axle housing joints (left/right)
    std::shared_ptr<MotionLinkLockSpherical> m_sphericalTorquerod[2];  ///< torquerod-axle housing joints (left/right)
    std::shared_ptr<MotionLinkLockRevolute> m_revoluteTorquerod[2];    ///< torquerod-chasis joints (left/right)
    std::shared_ptr<MotionLinkLockSpherical> m_sphericalLowerbeam[2];  ///< lowerbeam-axle housing joints (left/right)
    std::shared_ptr<MotionLinkLockRevolute> m_revoluteLowerbeam[2];    ///< lowerbeam chasis joints (left/right)
    std::shared_ptr<MotionLinkLockSpherical> m_sphericalTB[2];         ///< transversebeam-lower beam joints (left/right)

    std::shared_ptr<MotionLinkDistance> m_distTierod[2];       ///< tierod distance constraints (left/right)
    std::shared_ptr<MotionVehicleJoint> m_sphericalTierod[2];  ///< tierod-upright spherical joints (left/right)
    std::shared_ptr<MotionVehicleJoint> m_universalTierod[2];  ///< tierod-底盘 universal joints (left/right)

    std::shared_ptr<MotionLinkTSDA> m_shockLB[2];  ///< spring links (left/right)
    std::shared_ptr<MotionLinkTSDA> m_shockAH[2];  ///< spring links (left/right)

  private:
    // Hardpoint absolute locations and directions
    std::vector<MotionVector<>> m_pointsL;
    std::vector<MotionVector<>> m_pointsR;

    std::vector<MotionVector<>> m_dirsL;
    std::vector<MotionVector<>> m_dirsR;

    // Points for link visualization
    MotionVector<> m_outerL;
    MotionVector<> m_outerR;

    void InitializeSide(VehicleSide side,
                        std::shared_ptr<MotionChassis> chassis,
                        std::shared_ptr<MotionBody> tierod_body,
                        const std::vector<MotionVector<>>& points,
                        const std::vector<MotionVector<>>& dirs,
                        double ang_vel);

    static void AddVisualizationLink(std::shared_ptr<MotionBody> body,
                                     const MotionVector<> pt_1,
                                     const MotionVector<> pt_2,
                                     double radius,
                                     const MotionColor& color);
    static void AddVisualizationLowerBeam(std::shared_ptr<MotionBody> body,
                                          const MotionVector<> pt_C,
                                          const MotionVector<> pt_AH,
                                          const MotionVector<> pt_TB,
                                          double radius,
                                          const MotionColor& color);
    static void AddVisualizationKnuckle(std::shared_ptr<MotionBody> knuckle,
                                        const MotionVector<> pt_U,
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
