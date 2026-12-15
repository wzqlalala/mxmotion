#ifndef MOTION_SIMPLE_DRIVELINE_H
#define MOTION_SIMPLE_DRIVELINE_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/DrivelineWV.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_传动系统
/// @{

/// Simple 传动系统 model. This template can be used to model a 4WD 传动系统.
/// It uses a constant front/rear torque split (a value between 0 and 1) and a
/// simple model for Torsen limited-slip differentials.
class MOTION_VEHICLE_API MotionSimpleDriveline : public MotionDrivelineWV {
  public:
    MotionSimpleDriveline(const std::string& name);

    virtual ~MotionSimpleDriveline() {}

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "SimpleDriveline"; }

    /// 返回 number of driven axles.
    virtual int GetNumDrivenAxles() const final override { return 2; }

    /// Initialize the 传动系统 subsystem.
    /// This function connects this 传动系统 subsystem to the specified axle subsystems.
    virtual void Initialize(std::shared_ptr<MotionChassis> 底盘,   ///< associated 底盘 subsystem
                            const MotionAxleList& axles,              ///< list of all vehicle axle subsystems
                            const std::vector<int>& driven_axles  ///< indexes of the driven vehicle axles
                            ) override;

    /// Update the 传动系统 subsystem: apply the specified motor torque.
    /// This represents the input to the driveline subsystem from the 动力总成 system.
    virtual void Synchronize(double time,                            ///< [in] current time
                             const DriverInputs& driver_inputs,  ///< [in] current driver inputs
                             double torque                           ///< [in] motor torque
                             ) override;

    /// 获取 motor torque to be applied to the specified spindle.
    virtual double GetSpindleTorque(int axle, VehicleSide side) const override;

    /// Disconnect 传动系统 from driven wheels.
    virtual void Disconnect() override;

  protected:
    /// 返回 front torque fraction [0,1].
    virtual double GetFrontTorqueFraction() const = 0;

    /// 返回 torque bias ratio for the front differential.
    /// This is a simple model of a Torsen limited-slip differential.
    virtual double GetFrontDifferentialMaxBias() const = 0;

    /// 返回 torque bias ratio for the rear differential.
    /// This is a simple model of a Torsen limited-slip differential.
    virtual double GetRearDifferentialMaxBias() const = 0;

  private:
    bool m_connected;

    std::shared_ptr<MotionShaft> m_front_left;
    std::shared_ptr<MotionShaft> m_front_right;
    std::shared_ptr<MotionShaft> m_rear_left;
    std::shared_ptr<MotionShaft> m_rear_right;
};

/// @} vehicle_wheeled_传动系统

}  // end namespace vehicle
}  // end namespace motion

#endif
