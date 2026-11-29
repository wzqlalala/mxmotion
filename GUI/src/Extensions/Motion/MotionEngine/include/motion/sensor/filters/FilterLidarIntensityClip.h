#ifndef MOTION_FILTERLIDARPOWERCLIP_H
#define MOTION_FILTERLIDARPOWERCLIP_H

#include "motion/sensor/filters/Filter.h"
#include "motion/sensor/sensors/LidarSensor.h"

namespace motion {
namespace sensor {

// forward declaration
class MotionSensor;

/// @addtogroup sensor_filters
/// @{

//? a filter that removes points with intensity below a threshold
class MOTION_SENSOR_API MotionFilterLidarIntensityClip : public MotionFilter {
  public:
    /// Class constructor
    /// @param intensity_thresh Intensity threshold under which points will be removed
    /// @param default_value default value for distance when intensity is below threshold
    /// @param name The string name of the filter
    MotionFilterLidarIntensityClip(float intensity_thresh,
                               float default_value,
                               std::string name = "MotionFilterLidarIntensityClip");

    /// Apply function. Reduces lidar data from raw to processed.
    virtual void Apply();

    /// Initializes all data needed by the filter access apply function.
    /// @param pSensor A pointer to the sensor on which the filter is attached.
    /// @param bufferInOut A buffer that is passed into the filter.
    virtual void Initialize(std::shared_ptr<MotionSensor> pSensor, std::shared_ptr<SensorBuffer>& bufferInOut);

  private:
    std::shared_ptr<SensorDeviceDIBuffer>
        m_bufferInOut;  ///< for holding the input/output buffer -> computations here can be performed in place though
    float m_intensity_thresh;  ///< intensity threshold for clipping data. Can be determined by max distance of lidar
                               ///< for object with 90% return -> see LidarSensor.cpp
    float m_default_dist;      ///< default distance value used when intensity fall below threshold
    CUstream m_cuda_stream;    ///< cuda stream for the filter graph
};

/// @}

}  // namespace sensor
}  // namespace motion

#endif
