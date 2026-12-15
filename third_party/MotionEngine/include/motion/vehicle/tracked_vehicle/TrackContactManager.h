#ifndef MOTION_TRACK_CONTACT_MANAGER
#define MOTION_TRACK_CONTACT_MANAGER

#include <list>

#include "motion/physics/ContactContainer.h"
#include "motion/physics/LoadContainer.h"
#include "motion/collision/CollisionSystem.h"
#include "motion/utils/UtilsInputOutput.h"

#include "motion/vehicle/SubsysDefs.h"
#include "motion/vehicle/Chassis.h"
#include "motion/vehicle/tracked_vehicle/Sprocket.h"
#include "motion/vehicle/tracked_vehicle/TrackShoe.h"
#include "motion/vehicle/tracked_vehicle/Idler.h"
#include "motion/vehicle/tracked_vehicle/TrackWheel.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked
/// @{

class MotionTrackedVehicle;
class MotionTrackTestRig;

// -----------------------------------------------------------------------------

/// Class for monitoring contacts of 履带式车辆 subsystems.
class MOTION_VEHICLE_API MotionTrackContactManager : public MotionContactContainer::ReportContactCallback {
  public:
    MotionTrackContactManager();

    void MonitorContacts(int flags) { m_flags |= flags; }
    void SetContactCollection(bool val) { m_collect = val; }
    void WriteContacts(const std::string& filename);

    void SetTrackShoeIndexLeft(size_t idx) { m_shoe_index_L = idx; }
    void SetTrackShoeIndexRight(size_t idx) { m_shoe_index_R = idx; }

    void SetRenderNormals(bool val) { m_render_normals = val; }
    void SetRenderForces(bool val, double scale) {
        m_render_forces = val;
        m_scale_forces = scale;
    }

    void Process(MotionTrackedVehicle* vehicle);
    void Process(MotionTrackTestRig* rig);

    bool InContact(TrackedCollisionFlag::Enum part) const;

    MotionVector<> GetSprocketResistiveTorque(VehicleSide side) const;

  private:
    /// Contact information data structure.
    struct ContactInfo {
        MotionVector<> m_point;
        MotionMatrix33<> m_csys;
        MotionVector<> m_force;
        MotionVector<> m_torque;
    };

    bool IsFlagSet(TrackedCollisionFlag::Enum val) { return (m_flags & static_cast<int>(val)) != 0; }

    /// Callback, used to report contact points already added to the container.
    /// If it returns false, the contact scanning will be stopped.
    virtual bool OnReportContact(const MotionVector<>& pA,
                                 const MotionVector<>& pB,
                                 const MotionMatrix33<>& plane_coord,
                                 const double& distance,
                                 const double& eff_radius,
                                 const MotionVector<>& react_forces,
                                 const MotionVector<>& react_torques,
                                 MotionContactable* modA,
                                 MotionContactable* modB) override;

    bool m_initialized;  ///< true if the contact manager was initialized
    int m_flags;         ///< contact bit flags
    bool m_collect;      ///< flag indicating whether or not data is collected

    bool m_render_normals;  ///< render contact normals
    bool m_render_forces;   ///< render contact forces
    double m_scale_forces;  ///< contact force rendering scale

    utils::CSV_writer m_csv;

    std::shared_ptr<MotionChassis> m_chassis;
    std::shared_ptr<MotionSprocket> m_sprocket_L;
    std::shared_ptr<MotionSprocket> m_sprocket_R;
    std::shared_ptr<MotionIdler> m_idler_L;
    std::shared_ptr<MotionIdler> m_idler_R;
    std::shared_ptr<MotionTrackShoe> m_shoe_L;
    std::shared_ptr<MotionTrackShoe> m_shoe_R;

    size_t m_shoe_index_L;  ///< index of monitored track shoe on left track
    size_t m_shoe_index_R;  ///< index of monitored track shoe on right track

    std::list<ContactInfo> m_底盘_contacts;     ///< list of contacts on 底盘
    std::list<ContactInfo> m_sprocket_L_contacts;  ///< list of contacts on left sprocket gear
    std::list<ContactInfo> m_sprocket_R_contacts;  ///< list of contacts on right sprocket gear
    std::list<ContactInfo> m_shoe_L_contacts;      ///< list of contacts on left track shoe
    std::list<ContactInfo> m_shoe_R_contacts;      ///< list of contacts on right track shoe
    std::list<ContactInfo> m_idler_L_contacts;     ///< list of contacts on left idler wheel
    std::list<ContactInfo> m_idler_R_contacts;     ///< list of contacts on right idler wheel

    friend class MotionTrackedVehicleVisualSystemIrrlicht;
    friend class MotionTrackTestRigVisualSystemIrrlicht;
};

// -----------------------------------------------------------------------------

// Class for monitoring collisions of 履带式车辆 subsystems.
// This private class is only used by MotionTrackedVehicle (do not export?)
class MOTION_VEHICLE_API MotionTrackCollisionManager : public collision::MotionCollisionSystem::NarrowphaseCallback {
    MotionTrackCollisionManager(MotionTrackedVehicle* vehicle);

    /// Empty the list of wheel-track shoe collisions
    void Reset();

    /// Callback used to process collision pairs found by the narrow-phase collision step.
    /// Return true to generate a contact for this pair of overlapping bodies.
    virtual bool OnNarrowphase(collision::MotionCollisionInfo& contactinfo) override;

    bool m_idler_shoe;                                            ///< process collisions with idler bodies
    bool m_wheel_shoe;                                            ///< process collisions with road-wheel bodies
    bool m_ground_shoe;                                           ///< process collisions with ground bodies
    std::vector<collision::MotionCollisionInfo> m_collisions_idler;   ///< current list of idler-track shoe collisions
    std::vector<collision::MotionCollisionInfo> m_collisions_wheel;   ///< current list of wheel-track shoe collisions
    std::vector<collision::MotionCollisionInfo> m_collisions_ground;  ///< current list of ground-track shoe collisions

    friend class MotionTrackedVehicle;
    friend class MotionTrackCustomContact;
};

/// Callback interface for user-defined custom contact between road wheels and track shoes.
class MOTION_VEHICLE_API MotionTrackCustomContact : public MotionLoadContainer {
  public:
    virtual ~MotionTrackCustomContact() {}

    /// Indicate if overriding contact forces with idlers.
    /// If returning true, the derived class must provide an override of ComputeIdlerContactForce.
    virtual bool OverridesIdlerContact() const { return false; }

    /// Indicate if overriding contact forces with road wheels.
    /// If returning true, the derived class must provide an override of ComputeWheelContactForce.
    virtual bool OverridesWheelContact() const { return false; }

    /// Indicate if overriding contact forces with ground.
    /// If returning true, the derived class must provide an override of ComputeGroundContactForce.
    virtual bool OverridesGroundContact() const { return false; }

    /// For the given collision between an idler and a track shoe, 计算 contact force on the track shoe at the
    /// contact point. The first contactable in 'cinfo' is the idler body and the second contactable is the track shoe
    /// body. The return force is assumed to be expressed in the absolute reference frame.
    virtual void ComputeIdlerContactForce(
        const collision::MotionCollisionInfo& cinfo,  ///< [in] geometric information for the collision pair
        std::shared_ptr<MotionBody> idlerBody,        ///< [in] idler body in collision
        std::shared_ptr<MotionBody> shoeBody,         ///< [in] track shoe body in collision
        MotionVector<>& forceShoe                     ///< [out] force on track shoe at contact point, in abs. frame
    ) {
        std::cout << "ERROR: Idler-shoe custom contact force calculation not implemented!" << std::endl;
        throw(MotionException("Idler-shoe custom contact force calculation not implemented."));
    }

    /// For the given collision between a road-wheel and a track shoe, 计算 contact force on the track shoe at
    /// the contact point. The first contactable in 'cinfo' is the road-wheel body and the second contactable is the
    /// track shoe body. The return force is assumed to be expressed in the absolute reference frame.
    virtual void ComputeWheelContactForce(
        const collision::MotionCollisionInfo& cinfo,  ///< [in] geometric information for the collision pair
        std::shared_ptr<MotionBody> wheelBody,        ///< [in] road-wheel body in collision
        std::shared_ptr<MotionBody> shoeBody,         ///< [in] track shoe body in collision
        MotionVector<>& forceShoe                     ///< [out] force on track shoe at contact point, in abs. frame
    ) {
        std::cout << "ERROR: Wheel-shoe custom contact force calculation not implemented!" << std::endl;
        throw(MotionException("Wheel-shoe custom contact force calculation not implemented."));
    }

    /// For the given collision between ground and a track shoe, 计算 contact force on the track shoe at
    /// the contact point. The first contactable in 'cinfo' is the ground body and the second contactable is the
    /// track shoe body. The return force is assumed to be expressed in the absolute reference frame.
    virtual void ComputeGroundContactForce(
        const collision::MotionCollisionInfo& cinfo,  ///< [in] geometric information for the collision pair
        std::shared_ptr<MotionBody> groundBody,       ///< [in] ground body in collision
        std::shared_ptr<MotionBody> shoeBody,         ///< [in] track shoe body in collision
        MotionVector<>& forceShoe                     ///< [out] force on track shoe at contact point, in abs. frame
    ) {
        std::cout << "ERROR: Ground-shoe custom contact force calculation not implemented!" << std::endl;
        throw(MotionException("Ground-shoe custom contact force calculation not implemented."));
    }

  private:
    virtual void Setup() override;
    virtual void Update(double mytime, bool update_assets = true) override;
    void ApplyForces();

    MotionTrackCollisionManager* m_collision_manager;

    friend class MotionTrackedVehicle;
};

/// @} vehicle_tracked

}  // end namespace vehicle
}  // end namespace motion

#endif
