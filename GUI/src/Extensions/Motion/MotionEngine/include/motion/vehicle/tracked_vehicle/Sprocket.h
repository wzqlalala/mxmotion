#ifndef MOTION_SPROCKET_H
#define MOTION_SPROCKET_H

#include "motion/physics/Shaft.h"
#include "motion/physics/ShaftsBody.h"
#include "motion/geometry/LinePath.h"
#include "motion/geometry/LineSegment.h"
#include "motion/geometry/LineArc.h"
#include "motion/geometry/TriangleMeshConnected.h"

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/Chassis.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked_sprocket
/// @{

// Forward declaration
class MotionTrackAssembly;

/// 基类 for a 履带式车辆 sprocket.
/// A sprocket is responsible for contact processing with the track shoes of the containing track assembly.
class MOTION_VEHICLE_API MotionSprocket : public MotionPart {
  public:
    virtual ~MotionSprocket();

    /// 获取 number of teeth of the gear.
    virtual int GetNumTeeth() const = 0;

    /// 获取 track assembly radius.
    /// This quantity is used during the automatic track assembly. It represents a
    /// safe distance from the sprocket gear center at which the track shoes can be
    /// instantiated.
    virtual double GetAssemblyRadius() const = 0;

    /// 获取 addendum radius.
    /// This quantity is an average radius for sprocket-track engagement used to estimate longitudinal slip.
    virtual double GetAddendumRadius() const = 0;

    /// 获取一个 handle to the gear body.
    std::shared_ptr<MotionBody> GetGearBody() const { return m_gear; }

    /// 获取一个 handle to the axle shaft.
    std::shared_ptr<MotionShaft> GetAxle() const { return m_axle; }

    /// 获取一个 handle to the revolute joint.
    std::shared_ptr<MotionLinkLockRevolute> GetRevolute() const { return m_revolute; }

    /// 获取 angular speed of the axle.
    double GetAxleSpeed() const { return m_axle->GetPos_dt(); }

    /// Turn on/off collision flag for the gear wheel.
    void SetCollide(bool val) { m_gear->SetCollide(val); }

    /// 获取 sprocket contact material.
    std::shared_ptr<MotionMaterialSurface> GetContactMaterial() const { return m_material; }

    /// Disable lateral contact for preventing detracking (default: enabled).
    void DisableLateralContact() { m_lateral_contact = false; }

    /// Initialize this sprocket subsystem.
    /// The sprocket subsystem is initialized by attaching it to the specified 底盘 body at the specified location
    /// (with respect to and expressed in the reference frame of the 底盘).
    virtual void Initialize(std::shared_ptr<MotionChassis> 底盘,  ///< [in] associated 底盘
                            const MotionVector<>& location,          ///< [in] location relative to the 底盘 frame
                            MotionTrackAssembly* track               ///< [in] pointer to containing track assembly
    );

    /// Apply the provided torque to the sprocket's axle (for debugging and testing).
    /// Note that this torque is added to any torque applied by the 传动系统. As such, this function should be called
    /// only after a call to the vehicle Synchronize function. A positive value corresponds to forward motion.
    void ApplyAxleTorque(double torque);

    /// 工具函数 function to create a sprocket visualization mesh.
    std::shared_ptr<geometry::MotionTriangleMeshConnected> CreateVisualizationMesh(
        double radius,                    ///< inner radius
        double width,                     ///< gear width
        double delta,                     ///< arclength between points
        MotionColor color = MotionColor(1, 1, 1)  ///< mesh color
    ) const;

    /// Add visualization assets for the sprocket subsystem.
    virtual void AddVisualizationAssets(VisualizationType vis) override;

    /// Remove visualization assets for the sprocket subsystem.
    virtual void RemoveVisualizationAssets() override;

    /// Log current constraint violations.
    void LogConstraintViolations();

  protected:
    /// Construct a sprocket subsystem with given name.
    MotionSprocket(const std::string& name);

    virtual void InitializeInertiaProperties() override;
    virtual void UpdateInertiaProperties() override;

    /// 返回 mass of the gear body.
    virtual double GetGearMass() const = 0;

    /// 返回 moments of inertia of the gear body.
    virtual const MotionVector<>& GetGearInertia() = 0;

    /// 返回 inertia of the axle shaft.
    virtual double GetAxleInertia() const = 0;

    /// 返回 distance between the two gear profiles.
    virtual double GetSeparation() const = 0;

    /// 返回 allowed backlash (play) before lateral contact with track shoes is enabled (to prevent detracking).
    virtual double GetLateralBacklash() const = 0;

    /// 返回 2D gear profile.
    /// The gear profile, a MotionLinePath geometric object, is made up of an arbitrary number
    /// of sub-paths of type MotionLineArc or MotionLineSegment sub-lines. These must be added in
    /// clockwise order, and the end of sub-path i must be coincident with beginning of
    /// sub-path i+1.
    virtual std::shared_ptr<geometry::MotionLinePath> GetProfile() const = 0;

    /// Create the contact material consistent with the specified contact method.
    virtual void CreateContactMaterial(MotionContactMethod contact_method) = 0;

    /// 返回 custom collision callback object.
    virtual std::shared_ptr<MotionSystem::CustomCollisionCallback> GetCollisionCallback(
        MotionTrackAssembly* track  ///< [in] pointer to containing track assembly
        ) = 0;

    /// Export this subsystem's component list to the specified JSON object.
    virtual void ExportComponentList(rapidjson::Document& jsonDocument) const override;

    /// Output data for this subsystem's component list to the specified database.
    virtual void Output(MotionVehicleOutput& database) const override;

    MotionVector<> m_rel_loc;                             ///< sprocket subsystem location relative to 底盘
    std::shared_ptr<MotionBody> m_gear;                   ///< sprocket gear body
    std::shared_ptr<MotionShaft> m_axle;                  ///< gear shafts
    std::shared_ptr<MotionShaftsBody> m_axle_to_spindle;  ///< gear-shaft connector
    std::shared_ptr<MotionLinkLockRevolute> m_revolute;   ///< sprocket revolute joint
    std::shared_ptr<MotionMaterialSurface> m_material;    ///< contact material;

    std::shared_ptr<MotionSystem::CustomCollisionCallback> m_callback;  ///< cached collision callback

    bool m_lateral_contact;  ///< if 'true', enable lateral conatact to prevent detracking

    friend class MotionTrackAssembly;
};

/// Vector of handles to sprocket subsystems.
typedef std::vector<std::shared_ptr<MotionSprocket> > MotionSprocketList;

/// @} vehicle_tracked_sprocket

}  // end namespace vehicle
}  // end namespace motion

#endif
