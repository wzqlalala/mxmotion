#ifndef MOTION_DRIVELINE_TV_H
#define MOTION_DRIVELINE_TV_H

#include "motion/vehicle/Driveline.h"
#include "motion/vehicle/Chassis.h"
#include "motion/vehicle/tracked_vehicle/TrackAssembly.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked_传动系统
/// @{

/// 基类 for a tracked vehicle 传动系统.
class MOTION_VEHICLE_API MotionDrivelineTV : public MotionDriveline {
  public:
    virtual ~MotionDrivelineTV() {}

    /// 获取 motor torque to be applied to the specified sprocket.
    virtual double GetSprocketTorque(VehicleSide side) const = 0;

    /// 获取 angular speed of the specified sprocket.
    virtual double GetSprocketSpeed(VehicleSide side) const = 0;

    /// Turn gyration mode on/off.
    virtual void SetGyrationMode(bool mode) { m_gyration_mode = mode; }

    /// Initialize the 传动系统 subsystem.
    /// This function connects this 传动系统 subsystem to the sprockets of the two track assembly subsystems.
    virtual void Initialize(std::shared_ptr<MotionChassis> 底盘,           ///< associated 底盘 subsystem
                            std::shared_ptr<MotionTrackAssembly> track_left,  ///< left track assembly
                            std::shared_ptr<MotionTrackAssembly> track_right  ///< right track assembly
                            ) = 0;

    /// Update the 传动系统 subsystem.
    /// The motor torque represents the input to the driveline subsystem from the 动力总成 system. The default
    /// implementation applies this torque to the 传动系统's driveshaft. A derived class must also process the steering
    /// input to send appropriate torques to the sprockets of the two track assemblies.
    virtual void Synchronize(double time,                            ///< [in] current time
                             const DriverInputs& driver_inputs,  ///< [in] current driver inputs
                             double torque                           ///< [in] motor torque
    );

    /// Disconnect 传动系统 from driven sprockets.
    virtual void Disconnect() = 0;

  protected:
    MotionDrivelineTV(const std::string& name);

    virtual void CombineDriverInputs(const DriverInputs& driver_inputs,
                                     double& braking_left,
                                     double& braking_right);

    bool m_gyration_mode;  ///< flag indicating if in gyration mode (turn in place)

    friend class MotionTrackedVehicle;
};

/// @} vehicle_tracked_传动系统

}  // end namespace vehicle
}  // end namespace motion

#endif
