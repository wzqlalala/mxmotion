#ifndef MOTION_VISUAL_SYSTEM_OPTIX_H
#define MOTION_VISUAL_SYSTEM_OPTIX_H

#include "motion/physics/System.h"
#include "motion/physics/PhysicsItem.h"
#include "motion/assets/VisualSystem.h"

#include "motion/sensor/sensors/SensorBase.h"
#include "motion/sensor/optix/OptixEngine.h"
#include "motion/sensor/optix/scene/Scene.h"

namespace motion {
namespace sensor {

/// @addtogroup sensor
/// @{

class MOTION_SENSOR_API MotionVisualSystemOptix : public MotionVisualSystem {
  public:
    MotionVisualSystemOptix(MotionSystem& sys);
    ~MotionVisualSystemOptix();

    /// Process all visual assets in the associated MotionSystem.
    virtual void BindAll() override;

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

    /// 获取 maximum number of allowed OptiX Engines for the manager.
    /// @return An integer specifying the maximum number of engines the manager is allowed to create.
    int GetMaxEngines() { return m_allowable_engines; }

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

    /// Public pointer to the scene. This is used to specify additional componenets include lights, background colors,
    /// etc
    std::shared_ptr<MotionScene> scene;

  protected:
    /// Update the 可视化 system at the current time step.
    /// Called by the associated MotionSystem.
    virtual void Update() override;

    int m_optix_reflections;  ///< Maximum number of ray tracing recursions
    int m_num_keyframes;      ///< number of keyframes to use

    std::vector<std::shared_ptr<MotionOptixEngine>> m_engines;  ///< The optix engine(s) used for rendered sensors
    std::vector<std::shared_ptr<MotionSensor>> m_sensor_list;  ///< List of all sensors for which the manager is responsible

    int m_allowable_engines = 1;  ///< Default maximum number of allowable engines
};

/// @} sensor

}  // namespace sensor
}  // namespace motion

#endif
