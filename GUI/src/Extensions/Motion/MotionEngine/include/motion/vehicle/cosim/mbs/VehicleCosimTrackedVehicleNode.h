#ifndef MOTION_VEHCOSIM_TRACKED_VEHICLE_NODE_H
#define MOTION_VEHCOSIM_TRACKED_VEHICLE_NODE_H

#include "motion/vehicle/Powertrain.h"
#include "motion/vehicle/Terrain.h"
#include "motion/vehicle/Driver.h"
#include "motion/vehicle/tracked_vehicle/TrackedVehicle.h"

#include "motion/vehicle/cosim/VehicleCosimTrackedMBSNode.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_cosim_mbs
/// @{

/// Tracked vehicle co-simulation node.
/// The 车辆系统 is co-simulated with track nodes and a terrain node.
class MOTION_VEHICLE_API MotionVehicleCosimTrackedVehicleNode : public MotionVehicleCosimTrackedMBSNode {
  public:
    /// Construct a tracked vehicle node using the provided vehicle and 动力总成 JSON specification files.
    MotionVehicleCosimTrackedVehicleNode(const std::string& vehicle_json,    ///< vehicle JSON specification file
                                     const std::string& 动力总成_json  ///< 动力总成 JSON specification file
    );

    /// Construct a tracked vehicle node using the provided vehicle and 动力总成 objects.
    /// Notes:
    /// - the provided 车辆系统 must be constructed with a null Motion system.
    /// - the vehicle and 动力总成 system should not be initialized.
    MotionVehicleCosimTrackedVehicleNode(std::shared_ptr<MotionTrackedVehicle> vehicle,  ///< 车辆系统
                                     std::shared_ptr<MotionPowertrain> 动力总成    ///< 动力总成 system
    );

    ~MotionVehicleCosimTrackedVehicleNode();

    /// Get the underlying 车辆系统.
    std::shared_ptr<MotionTrackedVehicle> GetVehicle() const { return m_vehicle; }

    /// Get the underlying 动力总成 system.
    std::shared_ptr<MotionPowertrain> GetPowertrain() const { return m_powertrain; }

    /// 设置 initial vehicle position, relative to the center of the terrain top-surface.
    void SetInitialLocation(const MotionVector<>& init_loc) { m_init_loc = init_loc; }

    /// 设置 initial vehicle yaw angle (in radians).
    void SetInitialYaw(double init_yaw) { m_init_yaw = init_yaw; }

    /// Attach a vehicle driver system.
    void SetDriver(std::shared_ptr<MotionDriver> driver) { m_driver = driver; }

    /// Fix vehicle 底盘 to ground.
    void SetChassisFixed(bool val) { m_chassis_fixed = val; }

  private:
    /// Initialize the vehicle MBS and any associated subsystems.
    virtual void InitializeMBS(const MotionVector2<>& terrain_size,  ///< terrain length x width
                               double terrain_height             ///< initial terrain height
                               ) override;

    /// Return terrain contact geometry and material information for one track shoe.
    virtual MotionVehicleGeometry GetTrackShoeContactGeometry() const override;

    /// Return mass of one track shoe.
    virtual double GetTrackShoeMass() const override;

    /// Output vehicle data.
    virtual void OnOutputData(int frame) override;

    /// Perform 车辆系统 synchronization before advancing the dynamics.
    virtual void PreAdvance() override;

    /// Process the provided track shoe force (received from the corresponding track node).
    virtual void ApplyTrackShoeForce(int track_id, int shoe_id, const TerrainForce& force) override;

    /// 返回 number of tracks in the 车辆系统.
    virtual int GetNumTracks() const override;

    /// 返回 number of track shoes in the specified track subsystem.
    virtual size_t GetNumTrackShoes(int track_id) const override;

    /// 返回 total number of track shoes (in all track subsystems).
    virtual size_t GetNumTrackShoes() const override;

    /// 返回 specified track shoe.
    virtual std::shared_ptr<MotionBody> GetTrackShoeBody(int track_id, int shoe_id) const override;

    /// 获取 body state of the specified track shoe body.
    virtual BodyState GetTrackShoeState(int track_id, int shoe_id) const override;

    /// Get the "底盘" body.
    virtual std::shared_ptr<MotionBody> GetChassisBody() const override;

    /// 获取 sprocket addendum radius (for slip calculation).
    virtual double GetSprocketAddendumRadius() const override;

    /// Impose spindle angular speed as dictated by an attached DBP rig.
    virtual void OnInitializeDBPRig(std::shared_ptr<MotionFunction> func) override;

    void WriteBodyInformation(utils::CSV_writer& csv);

  private:
    std::shared_ptr<MotionTrackedVehicle> m_vehicle;  ///< vehicle MBS
    std::shared_ptr<MotionPowertrain> m_动力总成;   ///< vehicle 动力总成
    std::shared_ptr<MotionDriver> m_driver;           ///< vehicle driver

    MotionVector<> m_init_loc;  ///< initial vehicle location (relative to center of terrain top surface)
    double m_init_yaw;      ///< initial vehicle yaw
    bool m_底盘_fixed;   ///< fix 底盘 to ground

    TerrainForces m_shoe_forces[2];  ///< terrain forces acting on track shoes
};

/// @} vehicle_cosim_mbs

}  // end namespace vehicle
}  // end namespace motion

#endif
