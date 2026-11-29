#ifndef MOTION_SIMPLE_TRACK_DRIVELINE_H
#define MOTION_SIMPLE_TRACK_DRIVELINE_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/tracked_vehicle/DrivelineTV.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked_传动系统
/// @{

/// Simple 传动系统 model for a tracked vehicle.
/// This template splits the input torque to the left and right tracks using a simple
/// analytical model of a Torsen limited-slip differential and the given driver 转向 input.
class MOTION_VEHICLE_API MotionSimpleTrackDriveline : public MotionDrivelineTV {
  public:
    MotionSimpleTrackDriveline(const std::string& name);

    virtual ~MotionSimpleTrackDriveline() {}

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "SimpleTrackDriveline"; }

    /// Initialize the 传动系统 subsystem.
    /// This function connects this 传动系统 subsystem to the sprockets of the two track assembly subsystems.
    virtual void Initialize(std::shared_ptr<MotionChassis> 底盘,           ///< associated 底盘 subsystem
                            std::shared_ptr<MotionTrackAssembly> track_left,  ///< left track assembly
                            std::shared_ptr<MotionTrackAssembly> track_right  ///< right track assembly
                            ) override;

    /// Update the 传动系统 subsystem.
    /// The motor torque represents the input to the driveline subsystem from the 动力总成 system.
    virtual void Synchronize(double time,                            ///< [in] current time
                             const DriverInputs& driver_inputs,  ///< [in] current driver inputs
                             double torque                           ///< [in] motor torque
                             ) override;

    /// 获取 motor torque to be applied to the specified sprocket.
    virtual double GetSprocketTorque(VehicleSide side) const override;

    /// 获取 angular speed of the specified sprocket.
    virtual double GetSprocketSpeed(VehicleSide side) const override;

    /// Disconnect 传动系统 from driven sprockets.
    virtual void Disconnect() override;

  protected:
    /// 返回 torque bias ratio for the differential.
    /// This is a simple model of a Torsen limited-slip differential.
    virtual double GetDifferentialMaxBias() const = 0;

  private:
    bool m_connected;
    std::shared_ptr<MotionShaft> m_shaft_left;   ///< associated left sprocket shaft
    std::shared_ptr<MotionShaft> m_shaft_right;  ///< associated right sprocket shaft
};

/// @} vehicle_tracked_传动系统

}  // end namespace vehicle
}  // end namespace motion

#endif
