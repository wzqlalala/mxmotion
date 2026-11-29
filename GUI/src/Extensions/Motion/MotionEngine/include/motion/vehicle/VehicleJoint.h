#ifndef MOTION_VEHICLE_JOINT_H
#define MOTION_VEHICLE_JOINT_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/physics/Body.h"
#include "motion/physics/Link.h"
#include "motion/physics/LoadsBody.h"

#include "motion/third_party/variant/variant.hpp"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle
/// @{

/// Stiffness and damping data for a vehicle bushing specification.
/// Attention! The Motion bushing formulation is valid only for small relative rotations. As such, define a non-zero
/// rotational stiffness in a "DOF" direction only if the kinematics of the modeled mechanism prevent any large relative
/// rotations. For rotational stiffness in the presence of large rotations, use a MotionLinkRSDA element.
struct MotionVehicleBushingData {
    MotionVehicleBushingData()
        : K_lin(0), K_rot(0), D_lin(0), D_rot(0), K_lin_dof(0), K_rot_dof(0), D_lin_dof(0), D_rot_dof(0) {}

    double K_lin;  ///< translational stiffness in "constrained" directions
    double K_rot;  ///< rotational stiffness in "constrained" directions
    double D_lin;  ///< translational damping in "constrained" directions
    double D_rot;  ///< rotational damping in "constraint" directions

    double K_lin_dof;  ///< translational stiffness in "DOF" directions
    double K_rot_dof;  ///< rotational stiffness in "DOF" directions
    double D_lin_dof;  ///< translational damping in "DOF" directions
    double D_rot_dof;  ///< rotational damping in "DOF" directions
};

/// Wrapper class for a joint in a 车辆系统 which can be either a kinematic joint or a bushing.
class MOTION_VEHICLE_API MotionVehicleJoint {
  public:
    /// Supported types of vehicle joint.
    /// For a kinematic joint, the wrapped element will be a MotionLink of the appropriate type. For a bushing, the
    /// stiffness and damping in the appropriate directions (as defined by the DOFs of the joint type) are set to a
    /// different value (typically 0).
    enum class Type { LOCK, SPHERICAL, REVOLUTE, UNIVERSAL, POINTLINE, POINTPLANE };

    typedef std::shared_ptr<MotionLink> Link;
    typedef std::shared_ptr<MotionLoadBodyBodyBushingGeneric> Bushing;

    /// Construct a vehicle joint wrapper of the specified type, with the given name, connecting the specified bodies at
    /// the given position (expressed in the absolute reference frame).  If no bushing data is provided (default), a
    /// kinematic joint is created; otherwise, this function creates a bushing. Note that the constructed element is not
    /// included in the simulation; for that, pass the joint to the MotionChassis::AddJoint function which adds the joint to
    /// its appropriate container (the containing Motion system for a kinematic joint or a load container managed by the
    /// 底盘 subsystem for a bushing).
    MotionVehicleJoint(Type type,
                   const std::string& name,
                   std::shared_ptr<MotionBody> body1,
                   std::shared_ptr<MotionBody> body2,
                   MotionCoordsys<> pos,
                   std::shared_ptr<MotionVehicleBushingData> bushing_data = nullptr);

    ~MotionVehicleJoint();

    /// 获取 current absolute position of the joint. This is the current absolute location of the underling marker on
    /// the 2nd connected body.
    MotionVector<> GetPos() const;

    /// 获取 current constraint violation. This will return an empty vector for a bushing element.
    MotionVectorDynamic<> GetConstraintViolation() const;

    /// 获取 force in the vehicle joint.
    /// If this is a kinematic joint, the returned force represent the constraint force.
    /// For a bushing this is the force applied by the bushing element.
    /// The returned force is assumed applied to the second body (body2) and expressed in the body2 frame.
    MotionVector<> GetForce() const;

    /// Return true if wrapping a kinematic joint and false if wrapping a bushing.
    bool IsKinematic() const;

    /// 获取 underlying kinematic joint. 
    /// A null pointer is returned if the vehicle joint is in fact a bushing.
    Link GetAsLink() const;

    /// 获取 underlying bushing.
    /// A null pointer is returned if the vehicle joint is in fact a kinematic joint.
    Bushing GetAsBushing() const;

  private:
    void CreateLink(Type type, std::shared_ptr<MotionBody> body1, std::shared_ptr<MotionBody> body2, MotionCoordsys<> pos);
    void CreateBushing(Type type,
                       std::shared_ptr<MotionBody> body1,
                       std::shared_ptr<MotionBody> body2,
                       MotionCoordsys<> pos,
                       std::shared_ptr<MotionVehicleBushingData> bd);

    mpark::variant<Link, Bushing> m_joint;

    friend class MotionChassis;
};

/// @} vehicle

}  // namespace vehicle
}  // namespace motion

#endif
