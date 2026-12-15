#ifndef MOTION_DYNAMICSMANAGER_H
#define MOTION_DYNAMICSMANAGER_H

// API include
#include "motion/sensor/ApiSensor.h"

#include "motion/physics/System.h"

#include "motion/sensor/sensors/GPSSensor.h"
#include "motion/sensor/sensors/IMUSensor.h"

#include <fstream>
#include <sstream>

namespace motion {
namespace sensor {

/// @addtogroup sensor_sensors
/// @{

/// class for managing dynamic sensors. This class is not built for mutlithreading as it is lockstep with the
/// Motion system. Will hold and update all sensors that don't need access to rendering or the environmnet. That
/// currently includes GPS and IMU
class MOTION_SENSOR_API MotionDynamicsManager {
  public:
    /// Constructor for the dynamic sensor manager.
    /// @param motion_system The Motion system that is associated with the dynamic sensor manager. Used for time keeping
    /// purposes.
    MotionDynamicsManager(MotionSystem* motion_system);

    /// Class destructor
    ~MotionDynamicsManager();

    /// Function for updating the sensors for which the dynamic sensor manager is responsible
    void UpdateSensors();

    /// Add sensor to this manager. Must be sensor the class can handle. Currently only GPS or IMU
    /// @param sensor A shared pointer to a sensor that should be assigned to this manager.
    void AssignSensor(std::shared_ptr<MotionSensor> sensor);

  private:
    MotionSystem* m_system;  ///< system in which the manager lives

    std::vector<std::shared_ptr<MotionDynamicSensor>> m_sensor_list;  ///< list of dynamic sensors
};

/// @} sensor_sensors

}  // namespace sensor
}  // namespace motion

#endif
