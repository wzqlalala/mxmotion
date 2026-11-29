#ifndef MOTION_SIMPLE_DRIVELINE_XWD_H
#define MOTION_SIMPLE_DRIVELINE_XWD_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/DrivelineWV.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_传动系统
/// @{

/// Simple 传动系统 model. This template can be used to model a XWD 传动系统.
/// Number of axles can be 1 to X.
/// It uses a constant torque split depending on the number of axles driven and a
/// simple model for Torsen limited-slip differentials.
class MOTION_VEHICLE_API MotionSimpleDrivelineXWD : public MotionDrivelineWV {
  public:
    MotionSimpleDrivelineXWD(const std::string& name);

    virtual ~MotionSimpleDrivelineXWD() {}

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "SimpleDrivelineXWD"; }

    /// 返回 number of driven axles.
    virtual int GetNumDrivenAxles() const override { return static_cast<int>(m_shaft_left.size()); }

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
    /// 返回 torque bias ratio every axlewise differential.
    /// This is a simple model of a Torsen limited-slip differential.
    virtual double GetDifferentialMaxBias() const = 0;

  private:
    bool m_connected;

    std::vector<std::shared_ptr<MotionShaft> > m_shaft_left;
    std::vector<std::shared_ptr<MotionShaft> > m_shaft_right;
};

/// @} vehicle_wheeled_传动系统

}  // end namespace vehicle
}  // end namespace motion

#endif
