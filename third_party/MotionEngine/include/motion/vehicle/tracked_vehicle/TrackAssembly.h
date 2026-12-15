#ifndef MOTION_TRACK_ASSEMBLY_H
#define MOTION_TRACK_ASSEMBLY_H

#include "motion/vehicle/ApiVehicle.h"

#include "motion/vehicle/tracked_vehicle/Sprocket.h"
#include "motion/vehicle/tracked_vehicle/Idler.h"
#include "motion/vehicle/tracked_vehicle/TrackBrake.h"
#include "motion/vehicle/tracked_vehicle/TrackSuspension.h"
#include "motion/vehicle/tracked_vehicle/TrackWheel.h"
#include "motion/vehicle/tracked_vehicle/TrackShoe.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked
/// @{

/// Definition of a track assembly.
/// A track assembly consists of a sprocket, an idler (with tensioner mechanism), a set of
/// rollers, a set of 悬架s (road-wheel assemblies), and a collection of track shoes.
class MOTION_VEHICLE_API MotionTrackAssembly : public MotionPart {
  public:
    virtual ~MotionTrackAssembly() {}

    /// 返回 vehicle side for this track assembly.
    VehicleSide GetVehicleSide() const { return m_side; }

    /// Get the number of 悬架s.
    size_t GetNumTrackSuspensions() const { return m_suspensions.size(); }

    /// 获取 number of rollers.
    size_t GetNumRollers() const { return m_rollers.size(); }

    /// 获取 number of track shoes.
    virtual size_t GetNumTrackShoes() const = 0;

    /// 获取一个 handle to the sprocket.
    virtual std::shared_ptr<MotionSprocket> GetSprocket() const = 0;

    /// 获取一个 handle to the idler subsystem.
    std::shared_ptr<MotionIdler> GetIdler() const { return m_idler; }

    /// 获取一个 handle to the idelr wheel subsystem.
    std::shared_ptr<MotionTrackWheel> GetIdlerWheel() const { return m_idler->GetIdlerWheel(); }

    /// 获取一个 handle to the 制动器 subsystem.
    std::shared_ptr<MotionTrackBrake> GetBrake() const { return m_brake; }

    /// Get the list of 悬架 subsystems.
    const MotionTrackSuspensionList& GetTrackSuspensions() const { return m_suspensions; }

    /// 获取一个 handle to the specified 悬架 subsystem.
    std::shared_ptr<MotionTrackSuspension> GetTrackSuspension(size_t id) const { return m_suspensions[id]; }

    /// 获取一个 handle to the specified roller subsystem.
    std::shared_ptr<MotionTrackWheel> GetRoller(size_t id) const { return m_rollers[id]; }

    /// 获取一个 handle to the specified road wheel subsystem.
    std::shared_ptr<MotionTrackWheel> GetRoadWheel(size_t id) const { return m_suspensions[id]->GetRoadWheel(); }

    /// 获取一个 handle to the specified track shoe subsystem.
    virtual std::shared_ptr<MotionTrackShoe> GetTrackShoe(size_t id) const = 0;

    /// 获取 global location of the specified track shoe.
    /// The returned location is that of the shoe body in the track shoe subsystem.
    const MotionVector<>& GetTrackShoePos(size_t id) const { return GetTrackShoe(id)->m_shoe->GetPos(); }

    /// 获取 orientation of the specified track shoe.
    /// The track shoe body orientation is returned as a quaternion representing a
    /// rotation with respect to the global reference frame. This is the orientation of
    /// the shoe body in the track shoe subsystem.
    const MotionQuaternion<>& GetTrackShoeRot(size_t id) const { return GetTrackShoe(id)->m_shoe->GetRot(); }

    /// 获取 linear velocity of the specified track shoe.
    /// 返回 linear velocity of the shoe body center, expressed in the global
    /// reference frame.
    const MotionVector<>& GetTrackShoeLinVel(size_t id) const { return GetTrackShoe(id)->m_shoe->GetPos_dt(); }

    /// 获取 angular velocity of the specified track shoe.
    /// 返回 angular velocity of the shoe body frame, expressed in the global
    /// reference frame.
    MotionVector<> GetTrackShoeAngVel(size_t id) const { return GetTrackShoe(id)->m_shoe->GetWvel_par(); }

    /// Get track tension at the specified track shoe.
    /// Return is the force due to the connections of this track shoe, expressed in the track shoe reference frame.
    MotionVector<> GetTrackShoeTension(size_t id) const { return GetTrackShoe(id)->GetTension(); }

    /// 获取 complete state for the specified track shoe.
    /// This includes the location, orientation, linear and angular velocities,
    /// all expressed in the global reference frame.
    BodyState GetTrackShoeState(size_t id) const;

    /// 获取 complete states for all track shoes.
    /// These include the locations, orientations, linear and angular velocities for
    /// all track shoes in this track assembly, all expressed in the global reference frame.
    /// It is assumed that the vector of body states was properly sized.
    void GetTrackShoeStates(BodyStates& states) const;

    /// 获取 relative location of the sprocket subsystem.
    /// The track assembly reference frame is ISO, with origin at the sprocket center.
    virtual const MotionVector<> GetSprocketLocation() const = 0;

    /// 获取 relative location of the idler subsystem.
    /// The track assembly reference frame is ISO, with origin at the sprocket center.
    virtual const MotionVector<> GetIdlerLocation() const = 0;

    /// Get the relative location of the specified 悬架 subsystem.
    /// The track assembly reference frame is ISO, with origin at the sprocket center.
    virtual const MotionVector<> GetRoadWhelAssemblyLocation(int which) const = 0;

    /// 获取 relative location of the specified roller subsystem.
    /// The track assembly reference frame is ISO, with origin at the sprocket center.
    virtual const MotionVector<> GetRollerLocation(int which) const { return MotionVector<>(0, 0, 0); }

    /// Initialize this track assembly subsystem.
    /// The subsystem is initialized by attaching it to the specified 底盘
    /// at the specified location (with respect to and expressed in the reference
    /// frame of the 底盘). It is assumed that the track assembly reference frame
    /// is always aligned with the 底盘 reference frame.
    void Initialize(std::shared_ptr<MotionChassis> 底盘,  ///< [in] 底盘 subsystem
                    const MotionVector<>& location,          ///< [in] location relative to the 底盘 frame
                    bool create_shoes = true             ///< [in] control creation of the actual track
    );

    /// Return total assembled track length (sum of pitch over all track shoes).
    double ReportTrackLength() const;

    /// Return current 悬架 forces or torques, as appropriate (spring and shock) for the specified 悬架.
    /// Different 悬架 types will load different quantities in the output struct.
    MotionTrackSuspension::ForceTorque ReportSuspensionForce(size_t id) const;

    /// Set visualization type for the sprocket subsystem.
    void SetSprocketVisualizationType(VisualizationType vis);

    // Set visualization type for the idler subsystem.
    void SetIdlerVisualizationType(VisualizationType vis);

    /// Set visualization type for the 悬架 subsystems.
    void SetSuspensionVisualizationType(VisualizationType vis);

    /// Set visualization type for the idler-wheel subsystems.
    void SetIdlerWheelVisualizationType(VisualizationType vis);

    /// Set visualization type for the road-wheel subsystems.
    void SetRoadWheelVisualizationType(VisualizationType vis);

    /// Set visualization type for the roller subsystems.
    void SetRollerVisualizationType(VisualizationType vis);

    /// Set visualization type for the track shoe subsystems.
    void SetTrackShoeVisualizationType(VisualizationType vis);

    /// Set collision shape type for wheels.
    void SetWheelCollisionType(bool roadwheel_as_cylinder, bool idler_as_cylinder, bool roller_as_cylinder);

    /// Update the state of this track assembly at the current time.
    void Synchronize(double time,                      ///< [in] current time
                     double braking,                   ///< [in] braking driver input
                     const TerrainForces& shoe_forces  ///< [in] vector of tire force structures
    );

    /// Enable/disable output for this subsystem.
    /// This function overrides the output setting for all components of this track assembly.
    virtual void SetOutput(bool state) override;

    /// Log current constraint violations.
    void LogConstraintViolations();

    bool IsRoadwheelCylinder() const { return m_roadwheel_as_cylinder; }
    bool IsIdlerCylinder() const { return m_idler_as_cylinder; }
    bool IsRolerCylinder() const { return m_roller_as_cylinder; }

  protected:
    MotionTrackAssembly(const std::string& name,  ///< [in] name of the subsystem
                    VehicleSide side          ///< [in] assembly on left/right vehicle side
    );

    virtual void InitializeInertiaProperties() override;
    virtual void UpdateInertiaProperties() override;

    /// Assemble track shoes over wheels.
    /// Return true if the track shoes were initialized in a counter clockwise
    /// direction and false otherwise.
    virtual bool Assemble(std::shared_ptr<MotionBodyAuxRef> chassis) = 0;

    /// Remove all track shoes from assembly.
    virtual void RemoveTrackShoes() = 0;

    virtual void ExportComponentList(rapidjson::Document& jsonDocument) const override;

    virtual void Output(MotionVehicleOutput& database) const override;

    VehicleSide m_side;                     ///< assembly on left/right vehicle side
    MotionVector<> m_rel_loc;                   ///< assembly location relative to 底盘
    std::shared_ptr<MotionIdler> m_idler;       ///< idler (and tensioner) subsystem
    std::shared_ptr<MotionTrackBrake> m_制动器;  ///< sprocket 制动器
    MotionTrackSuspensionList m_悬架s;    ///< road-wheel assemblies
    MotionTrackWheelList m_rollers;             ///< roller subsystems

    bool m_roadwheel_as_cylinder;
    bool m_idler_as_cylinder;
    bool m_roller_as_cylinder;

    friend class MotionTrackedVehicle;
    friend class MotionTrackTestRig;
};

/// @} vehicle_tracked

}  // end namespace vehicle
}  // end namespace motion

#endif
