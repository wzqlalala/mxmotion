#ifndef MOTION_VEHCOSIM_RIG_NODE_H
#define MOTION_VEHCOSIM_RIG_NODE_H

#include "motion/physics/LinkMotorRotationSpeed.h"

#include "motion/vehicle/cosim/VehicleCosimWheeledMBSNode.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_cosim_mbs
/// @{

/// Mechanism for a single-wheel testing rig.
/// The mechanism system is co-simulated with a tire and a terrain system.
class MOTION_VEHICLE_API MotionVehicleCosimRigNode : public MotionVehicleCosimWheeledMBSNode {
  public:
    MotionVehicleCosimRigNode();
    ~MotionVehicleCosimRigNode();

    /// Set total rig system mass (default: 100).
    /// This represents the equivalent load on the soil from all rig bodies and the tire itself. Note that the total
    /// mass must be at least 2 kg more than the tire mass; otherwise, it will be overwritten.
    void SetTotalMass(double mass) { m_total_mass = mass; }

    /// Set (constant) toe angle in radians (default: 0).
    void SetToeAngle(double angle) { m_toe_angle = angle; }

  private:
    /// Initialize the vehicle MBS and any associated subsystems.
    virtual void InitializeMBS(const std::vector<MotionVector<>>& tire_info,  ///< mass, radius, width for each tire
                               const MotionVector2<>& terrain_size,           ///< terrain length x width
                               double terrain_height                      ///< initial terrain height
                               ) override;

    // Output rig data.
    virtual void OnOutputData(int frame) override;

    /// Process the provided spindle force (received from the corresponding tire node).
    virtual void ApplySpindleForce(unsigned int i, const TerrainForce& spindle_force) override;

    /// 返回 number of spindles in the 车辆系统.
    virtual int GetNumSpindles() const override { return 1; }

    /// 返回 i-th spindle body in the 车辆系统.
    virtual std::shared_ptr<MotionBody> GetSpindleBody(unsigned int i) const override { return m_spindle; }

    /// 返回 vertical mass load on the i-th spindle.
    virtual double GetSpindleLoad(unsigned int i) const override { return m_total_mass; }

    /// 获取 body state of the spindle body to which the i-th wheel/tire is attached.
    virtual BodyState GetSpindleState(unsigned int i) const override;

    /// Get the "底盘" body.
    virtual std::shared_ptr<MotionBody> GetChassisBody() const override { return m_chassis; }

    /// Impose spindle angular speed as dictated by an attached DBP rig.
    virtual void OnInitializeDBPRig(std::shared_ptr<MotionFunction> func) override;

  private:
    std::shared_ptr<MotionBody> m_底盘;  ///< 底盘 body
    std::shared_ptr<MotionBody> m_spindle;  ///< spindle body

    double m_total_mass;   ///< total equivalent wheel mass
    double m_toe_angle;    ///< toe angle (controls tire slip angle)

    std::shared_ptr<MotionLinkMotorRotationSpeed> m_rev_motor;  ///< motor to enforce spindle angular vel
};

/// @} vehicle_cosim_mbs

}  // end namespace vehicle
}  // end namespace motion

#endif
