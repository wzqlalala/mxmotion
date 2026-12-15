#ifndef M113_VEHICLE_H
#define M113_VEHICLE_H

#include "motion/vehicle/tracked_vehicle/TrackedVehicle.h"
#include "motion/vehicle/tracked_vehicle/track_shoe/TrackShoeBandANCFBase.h"

#include "motion/models/ApiModels.h"
#include "motion/models/vehicle/VehicleModelDefs.h"

namespace motion {
namespace vehicle {
namespace m113 {

/// @addtogroup vehicle_模型s_m113
/// @{

/// 基类 for an M113 tracked vehicle with segmented or band tracks.
class MOTION_MODELS_API M113_Vehicle : public MotionTrackedVehicle {
  public:
    virtual ~M113_Vehicle() {}

    /// Create the track shoes (default: true).
    void CreateTrack(bool val) { m_create_track = val; }

    /// Initialize the M113 vehicle at the specified location and orientation.
    virtual void Initialize(const MotionCoordsys<>& chassisPos, double chassisFwdVel = 0) override;

  protected:
    /// Construct the M113 vehicle within an automatically created Motion system.
    M113_Vehicle(bool fixed,
                 TrackShoeType shoe_type,
                 DoublePinTrackShoeType shoe_topology,
                 MotionTrackShoeBandANCF::ElementType element_type,
                 bool constrain_curvature,
                 int num_elements_length,
                 int num_elements_width,
                 DrivelineTypeTV driveline_type,
                 BrakeType brake_type,
                 bool use_track_bushings,
                 bool use_suspension_bushings,
                 bool use_track_RSDA,
                 MotionContactMethod contact_method,
                 CollisionType chassis_collision_type);

    /// Construct the M113 vehicle within the specified Motion system.
    M113_Vehicle(bool fixed,
                 TrackShoeType shoe_type,
                 DoublePinTrackShoeType shoe_topology,
                 MotionTrackShoeBandANCF::ElementType element_type,
                 bool constrain_curvature,
                 int num_elements_length,
                 int num_elements_width,
                 DrivelineTypeTV driveline_type,
                 BrakeType brake_type,
                 bool use_track_bushings,
                 bool use_suspension_bushings,
                 bool use_track_RSDA,
                 MotionSystem* system,
                 CollisionType chassis_collision_type);

  private:
    void Create(bool fixed,
                TrackShoeType shoe_type,
                DoublePinTrackShoeType shoe_topology,
                MotionTrackShoeBandANCF::ElementType element_type,
                bool constrain_curvature,
                int num_elements_length,
                int num_elements_width,
                DrivelineTypeTV driveline_type,
                BrakeType brake_type,
                bool use_track_bushings,
                bool use_suspension_bushings,
                bool use_track_RSDA,
                CollisionType chassis_collision_type);

    bool m_create_track;

    friend class M113;
};

/// M113 vehicle with segmented single-pin track shoes.
class MOTION_MODELS_API M113_Vehicle_SinglePin : public M113_Vehicle {
  public:
    /// Construct the M113 vehicle within an automatically created Motion system.
    M113_Vehicle_SinglePin(bool fixed,
                           DrivelineTypeTV driveline_type,
                           BrakeType brake_type,
                           bool use_track_bushings,
                           bool use_suspension_bushings,
                           bool use_track_RSDA,
                           MotionContactMethod contact_method = MotionContactMethod::NSC,
                           CollisionType chassis_collision_type = CollisionType::NONE);

    /// Construct the M113 vehicle within the specified Motion system.
    M113_Vehicle_SinglePin(bool fixed,
                           DrivelineTypeTV driveline_type,
                           BrakeType brake_type,
                           bool use_track_bushings,
                           bool use_suspension_bushings,
                           bool use_track_RSDA,
                           MotionSystem* system,
                           CollisionType chassis_collision_type = CollisionType::NONE);
};

/// M113 vehicle with segmented double-pin track shoes.
class MOTION_MODELS_API M113_Vehicle_DoublePin : public M113_Vehicle {
  public:
    /// Construct the M113 vehicle within an automatically created Motion system.
    M113_Vehicle_DoublePin(bool fixed,
                           DoublePinTrackShoeType shoe_topology,
                           DrivelineTypeTV driveline_type,
                           BrakeType brake_type,
                           bool use_track_bushings,
                           bool use_suspension_bushings,
                           bool use_track_RSDA,
                           MotionContactMethod contact_method = MotionContactMethod::NSC,
                           CollisionType chassis_collision_type = CollisionType::NONE);

    /// Construct the M113 vehicle within the specified Motion system.
    M113_Vehicle_DoublePin(bool fixed,
                           DoublePinTrackShoeType shoe_topology,
                           DrivelineTypeTV driveline_type,
                           BrakeType brake_type,
                           bool use_track_bushings,
                           bool use_suspension_bushings,
                           bool use_track_RSDA,
                           MotionSystem* system,
                           CollisionType chassis_collision_type = CollisionType::NONE);
};

/// M113 vehicle with bushings-based continuous tracks.
class MOTION_MODELS_API M113_Vehicle_BandBushing : public M113_Vehicle {
  public:
    /// Construct the M113 vehicle within an automatically created Motion system.
    M113_Vehicle_BandBushing(bool fixed,
                             DrivelineTypeTV driveline_type,
                             BrakeType brake_type,
                             bool use_suspension_bushings,
                             MotionContactMethod contact_method = MotionContactMethod::NSC,
                             CollisionType chassis_collision_type = CollisionType::NONE);

    /// Construct the M113 vehicle within the specified Motion system.
    M113_Vehicle_BandBushing(bool fixed,
                             DrivelineTypeTV driveline_type,
                             BrakeType brake_type,
                             bool use_suspension_bushings,
                             MotionSystem* system,
                             CollisionType chassis_collision_type = CollisionType::NONE);
};

/// M113 vehicle with ANCF-based continuous tracks.
class MOTION_MODELS_API M113_Vehicle_BandANCF : public M113_Vehicle {
  public:
    /// Construct the M113 vehicle within an automatically created Motion system.
    M113_Vehicle_BandANCF(bool fixed,
                          MotionTrackShoeBandANCF::ElementType element_type,
                          bool constrain_curvature,
                          int num_elements_length,
                          int num_elements_width,
                          DrivelineTypeTV driveline_type,
                          BrakeType brake_type,
                          bool use_suspension_bushings,
                          MotionContactMethod contact_method = MotionContactMethod::NSC,
                          CollisionType chassis_collision_type = CollisionType::NONE);

    /// Construct the M113 vehicle within the specified Motion system.
    M113_Vehicle_BandANCF(bool fixed,
                          MotionTrackShoeBandANCF::ElementType element_type,
                          bool constrain_curvature,
                          int num_elements_length,
                          int num_elements_width,
                          DrivelineTypeTV driveline_type,
                          BrakeType brake_type,
                          bool use_suspension_bushings,
                          MotionSystem* system,
                          CollisionType chassis_collision_type = CollisionType::NONE);
};

/// @} vehicle_模型s_m113

}  // end namespace m113
}  // end namespace vehicle
}  // end namespace motion

#endif
