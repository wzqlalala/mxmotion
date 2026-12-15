#ifndef MOTION_GENERIC_SIMPLE_DRIVELINE_H
#define MOTION_GENERIC_SIMPLE_DRIVELINE_H

#include "motion/vehicle/wheeled_vehicle/DrivelineWV.h"
#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace generic {

/// @addtogroup vehicle_模型s_generic
/// @{

/// Simple driveline 模型 for the generic vehicle (purely kinematic).
class MOTION_MODELS_API Generic_SimpleDriveline : public MotionDrivelineWV {
  public:
    Generic_SimpleDriveline(const std::string& name);
    virtual ~Generic_SimpleDriveline() {}

    /// 获取 name of the vehicle subsystem template.
    virtual std::string GetTemplateName() const override { return "Generic_SimpleDriveline"; }

    /// 返回 number of driven axles.
    virtual int GetNumDrivenAxles() const final override { return 1; }

    /// Initialize the driveline subsystem.
    /// This function connects this driveline subsystem to the specified axles.
    virtual void Initialize(std::shared_ptr<MotionChassis> chassis,   ///< associated chassis subsystem
                            const MotionAxleList& axles,              ///< list of all vehicle axle subsystems
                            const std::vector<int>& driven_axles  ///< indexes of the driven vehicle axles
                            ) override;

    /// Update the driveline subsystem: apply the specified motor torque.
    /// This represents the input to the driveline subsystem from the powertrain
    /// system.
    virtual void Synchronize(double time,                        ///< [in] current time
                             const DriverInputs& driver_inputs,  ///< [in] current driver inputs
                             double torque                       ///< [in] motor torque
                             ) override;

    /// 获取 motor torque to be applied to the specified spindle.
    virtual double GetSpindleTorque(int axle, VehicleSide side) const override;

    /// Disconnect driveline from driven wheels.
    virtual void Disconnect() override;

  private:
    static const double m_conicalgear_ratio;

    bool m_connected;
    std::shared_ptr<MotionShaft> m_driven_left;
    std::shared_ptr<MotionShaft> m_driven_right;
};

/// @} vehicle_模型s_generic

}  // end namespace generic
}  // end namespace vehicle
}  // end namespace motion

#endif
