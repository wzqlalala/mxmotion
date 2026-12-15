#define PROFILE false

#ifndef MOTION_FILTERRADARPROCESS_H
    #define CHFILTERRADARPROCESS_H

    #include "motion/sensor/filters/Filter.h"
    #include "motion/sensor/sensors/RadarSensor.h"
    #include <cuda.h>

namespace motion {
namespace sensor {

// forward declaration
class MotionSensor;

/// @addtogroup sensor_filters
/// @{

/// A filter that, when applied to a sensor, converts the depth values to pointcloud,
/// clusters, and calculates velocity and centroid
class MOTION_SENSOR_API MotionFilterRadarProcess : public MotionFilter {
  public:
    /// Class constructor
    /// @param name String name of the filter
    MotionFilterRadarProcess(std::string name = "MotionFilterRadarProcess");

    /// Apply function. Converts depth to PC, clusters, and calculate centroid and avg velocity of each cluster
    virtual void Apply();

    /// Initializes data needed by the filter
    /// @param pSensor A pointer to the sensor on which the filter is attached.
    /// @param bufferInOut A buffer that is passed into the filter
    virtual void Initialize(std::shared_ptr<MotionSensor> pSensor, std::shared_ptr<SensorBuffer>& bufferInOut);

  private:
    std::shared_ptr<MotionRadarSensor> m_radar;                        /// radar this filter is attached
    std::shared_ptr<SensorDeviceRadarBuffer> m_buffer_in;          /// holder of the input buffer
    std::shared_ptr<SensorHostRadarXYZBuffer> m_buffer_out;  /// holder of the output buffer
    CUstream m_cuda_stream;                                        /// reference to the cuda stream
    float m_hFOV;                                                  /// horizontal field of view of the radar
    float m_vFOV;                                        /// mimimum vertical angle of the radar
    #if PROFILE
    unsigned int m_scan_number = 0;
    #endif
};

}  // namespace sensor
}  // namespace motion

#endif
