#ifndef MOTION_FILTERLIDARREDUCE_H
#define MOTION_FILTERLIDARREDUCE_H

#include "motion/sensor/filters/Filter.h"
#include "motion/sensor/sensors/LidarSensor.h"

namespace motion {
namespace sensor {

// forward declaration
class MotionSensor;

/// @addtogroup sensor_filters
/// @{

//? a filter that reduces lidar from raw to processed when multiple rays per beam are used.
class MOTION_SENSOR_API MotionFilterLidarReduce : public MotionFilter {
  public:
    /// Class constructor
    /// @param ret The return mode of the lidar sensor (STRONGEST, FIRST, LAST, etc)
    /// @param reduce_radius The radius of samples per beam
    /// @param name The string name of the filter
    MotionFilterLidarReduce(LidarReturnMode ret, int reduce_radius, std::string name = "MotionFilterLidarReduce");

    /// Apply function. Reduces lidar data from raw to processed.
    virtual void Apply();

    /// Initializes all data needed by the filter access apply function.
    /// @param pSensor A pointer to the sensor on which the filter is attached.
    /// @param bufferInOut A buffer that is passed into the filter.
    virtual void Initialize(std::shared_ptr<MotionSensor> pSensor, std::shared_ptr<SensorBuffer>& bufferInOut);

  private:
    std::shared_ptr<SensorDeviceDIBuffer> m_buffer_in;   ///< for holding the input buffer
    std::shared_ptr<SensorDeviceDIBuffer> m_buffer_out;  ///< for holding the output buffer
    LidarReturnMode m_ret;                               ///< for holding the return mode
    int m_reduce_radius;                                 ///< for holding the sample radius
    CUstream m_cuda_stream;                              ///< reference to the cuda stream
};

/// @}

}  // namespace sensor
}  // namespace motion

#endif
