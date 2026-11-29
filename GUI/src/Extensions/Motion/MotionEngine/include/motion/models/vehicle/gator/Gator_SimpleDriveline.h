#ifndef GATOR_SIMPLEDRIVELINE_H
#define GATOR_SIMPLEDRIVELINE_H

#include "motion/vehicle/wheeled_vehicle/DrivelineWV.h"

#include "motion/models/ApiModels.h"

namespace motion {
namespace vehicle {
namespace gator {

/// @addtogroup vehicle_模型s_gator
/// @{

/// Simple Gator driveline subsystem (purely kinematic).
class MOTION_MODELS_API Gator_SimpleDriveline : public MotionDrivelineWV {
  public:
    Gator_SimpleDriveline(const std::string& name);

    ~Gator_SimpleDriveline() {}

    virtual std::string GetTemplateName() const override { return "GatorCustomDriveline"; }

    virtual int GetNumDrivenAxles() const override { return 1; }  // RWD

    /// Initialize the driveline subsystem.
    /// This function connects this driveline subsystem to the specified axle subsystems.
    virtual void Initialize(std::shared_ptr<MotionChassis> chassis,   ///< associated chassis subsystem
                            const MotionAxleList& axles,              ///< list of all vehicle axle subsystems
                            const std::vector<int>& driven_axles  ///< indexes of the driven vehicle axles
                            ) override;

    /// Update the driveline subsystem: apply the specified motor torque.
    /// This represents the input to the driveline subsystem from the powertrain system.
    virtual void Synchronize(double time,                        ///< [in] current time
                             const DriverInputs& driver_inputs,  ///< [in] current driver inputs
                             double torque                       ///< [in] motor torque
                             ) override;

    /// 获取 motor torque to be applied to the specified spindle.
    virtual double GetSpindleTorque(int axle, VehicleSide side) const override;

    /// Disconnect driveline from driven wheels.
    virtual void Disconnect() override;

  private:
    bool m_connected;
    std::shared_ptr<MotionShaft> m_left;
    std::shared_ptr<MotionShaft> m_right;

    static const double m_diff_bias;
};

/// @} vehicle_模型s_gator

}  // end namespace gator
}  // end namespace vehicle
}  // end namespace motion

#endif
