#ifndef MOTION_FILTERVISUALIZEPOINTCLOUD_H
#define MOTION_FILTERVISUALIZEPOINTCLOUD_H

#include "motion/sensor/filters/FilterVisualize.h"

namespace motion {
namespace sensor {

// forward declaration
class MotionSensor;

/// @addtogroup sensor_filters
/// @{

/// A filter that, when applied to a sensor, creates a GUI window to visualize the sensor (using GLFW). This visualizes
/// data as a point cloud. Will only work on data that can be interpreted as point cloud data.
class MOTION_SENSOR_API MotionFilterVisualizePointCloud : public MotionFilterVisualize {
  public:
    /// Class constructor
    /// @param w Width of the window to create
    /// @param h Height of the window to create
    /// @param zoom Value to multiply by the default box in which points are viewed
    /// @param name String name of the filter
    MotionFilterVisualizePointCloud(int w, int h, float zoom, std::string name = "MotionFilterVisualizePointCloud");

    /// Class destructor
    virtual ~MotionFilterVisualizePointCloud();

    /// Apply function. Visualizes data as an image.
    virtual void Apply();

    /// Initializes all data needed by the filter access apply function.
    /// @param pSensor A pointer to the sensor on which the filter is attached.
    /// @param bufferInOut A buffer that is passed into the filter.
    virtual void Initialize(std::shared_ptr<MotionSensor> pSensor, std::shared_ptr<SensorBuffer>& bufferInOut);

  private:
    float m_zoom;  ///< value for setting the zoom factor of the 可视化 box
    std::shared_ptr<SensorDeviceXYZIBuffer> m_buffer_in;  ///< input buffer
    std::shared_ptr<SensorHostXYZIBuffer> m_host_buffer;  ///< host side buffer for 可视化
    CUstream m_cuda_stream;                               ///< reference to the cuda stream
};

/// @}

}  // namespace sensor
}  // namespace motion

#endif
