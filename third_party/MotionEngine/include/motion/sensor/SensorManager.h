#ifndef MOTION_SENSORMANAGER_H
#define MOTION_SENSORMANAGER_H

// API include
#include "motion/sensor/ApiSensor.h"

#include "motion/physics/System.h"

#include "motion/sensor/sensors/SensorBase.h"
#include "motion/sensor/optix/OptixEngine.h"
#include "motion/sensor/DynamicsManager.h"
#include "motion/sensor/optix/scene/Scene.h"

#include <fstream>
#include <sstream>

namespace motion {
namespace sensor {

/// @addtogroup sensor
/// @{

/// class for managing sensors. This is the Sensor system class.

class MOTION_SENSOR_API MotionSensorManager {
  public:
    /// Class constructor
    /// @param motion_system Themotion system with which the sensor manager is associated. Used for time management.
    /// created.
    MotionSensorManager(MotionSystem* motion_system);

    /// Class destructor
    ~MotionSensorManager();

    /// Update function that will prompt the manager to update its sensors if they need to be updated according to the
    /// current time of the motion simulation
    void Update();  // update the sensor manager -> renders and updates as it needs

    /// Add a sensor to the manager
    /// @param sensor The sensor that should be added to the system
    void AddSensor(std::shared_ptr<MotionSensor> sensor);

    /// 获取 list of sensors for which this manager is responsible
    /// @return The list of sensors for which the manager is responsible and updates
    std::vector<std::shared_ptr<MotionSensor>> GetSensorList() { return m_sensor_list; }

    /// 设置 list of devices (GPUs) that should be used for rendering
    /// @param device_ids List of IDs corresponding to the devices (GPUs) that should be used.
    void SetDeviceList(std::vector<unsigned int> device_ids);

    /// 获取 list of devices that are intended for use
    /// @return List of device IDs that the manager will try to use when rendering.
    std::vector<unsigned int> GetDeviceList();

    /// 获取 number of engines the manager is currently using
    /// @return An integer number of OptiX engines
    int GetNumEngines() { return (int)m_engines.size(); }

    /// 获取一个 pointer to the engine based on the id of the engine.
    /// @param context_id The ID of the engine to be returned
    /// @return A shared pointer to an OptiX engine the manager is using
    std::shared_ptr<MotionOptixEngine> GetEngine(int context_id);

    /// Calls on the sensor manager to rebuild the scene, translating all objects from the Motion system into their
    /// appropriate optix objects.
    void ReconstructScenes();

    /// 获取 maximum number of allowed OptiX Engines for the manager.
    /// @return An integer specifying the maximum number of engines the manager is allowed to create.
    int GetMaxEngines() { return m_allowable_groups; }

    /// 设置 maximum number of allowable optix engines. The manager will spawn up to this number of optix engines
    /// (separate threads for rendering) based on the update rate of the sensors. Sensors with similar update rates will
    /// be grouped on the same engine to reduce the number of scene updates that are required as this is a major
    /// bottleneck in the multithreading paradigm of the render engine.
    /// @param num_groups The maximum number of optix engines the manager is allowed to create.
    void SetMaxEngines(int num_groups);

    /// 设置 number of recursions for ray tracing
    /// @param rec The max number of recursions allowed in ray tracing
    void SetRayRecursions(int rec);

    /// 获取 number of recursions used in ray tracing
    /// @return The max number of recursions used in ray tracing
    int GetRayRecursions() { return m_optix_reflections; }

    /// Set if the sensor framework should print all info
    /// @param verbose Whether the framework should print info
    void SetVerbose(bool verbose) { m_verbose = verbose; }

    /// 获取 verbose setting
    /// @return The verbose setting
    bool GetVerbose() { return m_verbose; }

    /// Public pointer to the scene. This is used to specify additional componenets include lights, background colors,
    /// etc
    std::shared_ptr<MotionScene> scene;

  private:
    bool m_verbose;           ///< Whether we should print messages and warnings
    int m_optix_reflections;  ///< Maximum number of ray tracing recursions
    int m_num_keyframes;      ///< number of keyframes to use

    // class variables
    MotionSystem* m_system;                                     ///< Motion system the manager is attached to
    std::vector<std::shared_ptr<MotionOptixEngine>> m_engines;  ///< The optix engine(s) used for rendered sensors
    std::shared_ptr<MotionDynamicsManager> m_dynamics_manager;  ///< Container for updating dynamic sensors

    int m_allowable_groups = 1;  ///< Default maximum number of allowable engines

    std::vector<unsigned int> m_device_list;  ///< List of device IDs to use in rendering.

    std::vector<std::shared_ptr<MotionSensor>> m_sensor_list;  ///< List of all sensors for which the manager is responsible
    std::vector<std::shared_ptr<MotionSensor>>
        m_dynamic_sensor;  ///< List of dynamic sensor for which the manager is responsible
    std::vector<std::shared_ptr<MotionSensor>>
        m_render_sensor;  ///< List of optix based sensor for which the manager is responsible.
};

/// @} sensor

}  // namespace sensor
}  // namespace motion

#endif
