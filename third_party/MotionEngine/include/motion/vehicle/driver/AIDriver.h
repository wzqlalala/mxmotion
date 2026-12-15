#ifndef AI_DRIVER_H
#define AI_DRIVER_H

#include <string>

#include "motion/vehicle/driver/AIDriverBase.h"
#include "motion/functions/Function_Recorder.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_driver
/// @{

/// Driver
class MOTION_VEHICLE_API AIDriver : public MotionAIDriver {
  public:
    /// Construct using data from the specified JSON file.
    AIDriver(MotionVehicle& vehicle,          ///< associated vehicle
             const std::string& filename  ///< name of JSON specification file
    );

    ~AIDriver() {}

    /// 返回 value of the vehicle 转向 input (in [-1,+1]) given the desired front and rear wheel angles.
    /// The underlying assumption is of Ackermann 转向 of a bicycle model.
    /// The current implementation ignores the rear angle (always 0 for a front 转向 vehicle with Ackermann
    /// geometry) and uses a mapping from front angle to 转向 input.
    /// Note that the Motion::Vehicle ISO reference frame convention implies that a positive front angle corresponds
    /// to a turn to the left (i.e., positive value of vehicle 转向 input).
    virtual double CalculateSteering(double front_axle_angle, double rear_axle_angle) override;

  private:
    MotionFunction_Recorder m_转向_map;  ///< front wheel angle to 转向 input mapping
};

/// @} vehicle_driver

}  // end namespace vehicle
}  // end namespace motion

#endif
