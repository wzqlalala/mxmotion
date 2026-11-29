#ifndef MOTION_FILTERPCFROMDEPTH_H
#define MOTION_FILTERPCFROMDEPTH_H

#include "motion/sensor/filters/Filter.h"
#include <cuda.h>

namespace motion {
namespace sensor {

// forward declaration
class MotionSensor;

/// @addtogroup sensor_filters
/// @{

/// A filter that, when applied to a sensor, generates point cloud data from depth values
class MOTION_SENSOR_API MotionFilterPCfromDepth : public MotionFilter {
  public:
    /// Class constructor
    /// @param name String name of the filter
    MotionFilterPCfromDepth(std::string name = {});

    /// Apply function. Converts data from depth/intensity to point cloud data
    virtual void Apply();

    /// Initializes all data needed by the filter access apply function.
    /// @param pSensor A pointer to the sensor on which the filter is attached.
    /// @param bufferInOut A buffer that is passed into the filter.
    virtual void Initialize(std::shared_ptr<MotionSensor> pSensor, std::shared_ptr<SensorBuffer>& bufferInOut);

  private:
    float m_hFOV;                                          ///< field of view of the parent lidar
    float m_min_vert_angle;                                ///< mimimum vertical angle of parent lidar
    float m_max_vert_angle;                                ///< maximum vetical angle of parent lidar
    CUstream m_cuda_stream;                                ///< reference to the cuda stream
    std::shared_ptr<SensorDeviceDIBuffer> m_buffer_in;     ///< holder of the input buffer
    std::shared_ptr<SensorDeviceXYZIBuffer> m_buffer_out;  ///< holder of the output buffer
};

/// @}

}  // namespace sensor
}  // namespace motion

#endif
