#ifndef MOTION_VEHCOSIM_CURIOSITY_NODE_H
#define MOTION_VEHCOSIM_CURIOSITY_NODE_H

#include "motion/models/robot/curiosity/Curiosity.h"
#include "motion/vehicle/cosim/VehicleCosimWheeledMBSNode.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_cosim_mbs
/// @{

/// Curiosity rover co-simulation node.
/// The rover is co-simulated with tire nodes and a terrain node.
class MOTION_VEHICLE_API MotionVehicleCosimCuriosityNode : public MotionVehicleCosimWheeledMBSNode {
  public:
    /// Construct a Curiosity rover node.
    MotionVehicleCosimCuriosityNode();

    ~MotionVehicleCosimCuriosityNode();

    /// 获取 underlying rover system.
    std::shared_ptr<curiosity::Curiosity> GetRover() const { return m_curiosity; }

    /// 设置 initial rover position, relative to the center of the terrain top-surface.
    void SetInitialLocation(const MotionVector<>& init_loc) { m_init_loc = init_loc; }

    /// 设置 initial rover yaw angle (in radians).
    void SetInitialYaw(double init_yaw) { m_init_yaw = init_yaw; }

    /// Attach a Curiosity driver system.
    void SetDriver(std::shared_ptr<curiosity::CuriosityDriver> driver) { m_driver = driver; }

  private:
    /// Initialize the rover MBS and any associated subsystems.
    virtual void InitializeMBS(const std::vector<MotionVector<>>& tire_info,  ///< mass, radius, width for each tire
                               const MotionVector2<>& terrain_size,           ///< terrain length x width
                               double terrain_height                      ///< initial terrain height
                               ) override;

    // Output rover data.
    virtual void OnOutputData(int frame) override;

    /// Perform Curiosity update before advancing the dynamics.
    virtual void PreAdvance() override;

    /// Process the provided spindle force (received from the corresponding tire node).
    virtual void ApplySpindleForce(unsigned int i, const TerrainForce& spindle_force) override;

    /// 返回 number of spindles in the rover system.
    virtual int GetNumSpindles() const override { return 6; }

    /// 返回 i-th spindle body in the rover system.
    virtual std::shared_ptr<MotionBody> GetSpindleBody(unsigned int i) const override;

    /// 返回 vertical mass load on the i-th spindle.
    virtual double GetSpindleLoad(unsigned int i) const override;

    /// 获取 body state of the spindle body to which the i-th wheel/tire is attached.
    virtual BodyState GetSpindleState(unsigned int i) const override;

    /// Get the "底盘" body.
    virtual std::shared_ptr<MotionBody> GetChassisBody() const override;

    /// Impose spindle angular speed as dictated by an attached DBP rig.
    virtual void OnInitializeDBPRig(std::shared_ptr<MotionFunction> func) override;

    void WriteBodyInformation(utils::CSV_writer& csv);

  private:
    std::shared_ptr<curiosity::Curiosity> m_curiosity;     ///< Curiosity rover;
    std::shared_ptr<curiosity::CuriosityDriver> m_driver;  ///< Curiosity driver

    MotionVector<> m_init_loc;  ///< initial rover location (relative to center of terrain top surface)
    double m_init_yaw;      ///< initial rover yaw

    std::vector<double> m_spindle_loads;  ///< vertical loads on each spindle
};

/// @} vehicle_cosim_mbs

}  // end namespace vehicle
}  // end namespace motion

#endif
