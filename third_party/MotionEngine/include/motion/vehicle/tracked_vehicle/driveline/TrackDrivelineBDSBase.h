#ifndef MOTION_TRACK_DRIVELINE_BDS_H
#define MOTION_TRACK_DRIVELINE_BDS_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/tracked_vehicle/DrivelineTV.h"

#include "motion/physics/ShaftsGear.h"
#include "motion/physics/ShaftsGearboxAngled.h"
#include "motion/physics/ShaftsPlanetary.h"
#include "motion/physics/ShaftsBody.h"
#include "motion/physics/ShaftsMotor.h"
#include "motion/physics/ShaftsTorque.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked_传动系统
/// @{

/// Track 传动系统 model template based on MotionShaft objects.
class MOTION_VEHICLE_API MotionTrackDrivelineBDS : public MotionDrivelineTV {
  public:
    MotionTrackDrivelineBDS(const std::string& name  ///< [in] name of the subsystem
                        );

    virtual ~MotionTrackDrivelineBDS();

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "TrackDrivelineBDS"; }

    /// 设置 direction of the motor block.
    /// This direction is a unit vector, relative to the 底盘 frame (for the
    /// ISO coordinate system, this is [1, 0, 0] for a longitudinal engine and
    /// [0, 1, 0] for a transversal engine).
    void SetMotorBlockDirection(const MotionVector<>& dir) { m_dir_motor_block = dir; }

    /// 设置 direction of the wheel axles.
    /// This direction is a unit vector, relative to the 底盘 frame. It must be
    /// specified for the design configuration (for the ISO vehicle coordinate
    /// system, this is typically [0, 1, 0]).
    void SetAxleDirection(const MotionVector<>& dir) { m_dir_axle = dir; }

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
    /// 返回 inertia of the driveshaft.
    virtual double GetDriveshaftInertia() const = 0;
    /// 返回 inertia of the differential box.
    virtual double GetDifferentialBoxInertia() const = 0;

    /// 返回 gear ratio for the conical gear.
    virtual double GetConicalGearRatio() const = 0;

  private:
    virtual void CombineDriverInputs(const DriverInputs& driver_inputs,
                                     double& braking_left,
                                     double& braking_right) override;

    std::shared_ptr<MotionShaftsGearboxAngled> m_conicalgear;
    std::shared_ptr<MotionShaft> m_differentialbox;
    std::shared_ptr<MotionShaftsPlanetary> m_differential;

    MotionVector<> m_dir_motor_block;
    MotionVector<> m_dir_axle;
};

/// @} vehicle_tracked_传动系统

}  // end namespace vehicle
}  // end namespace motion

#endif
