#ifndef MOTION_FILTERSAVEPTCLOUD_H
#define MOTION_FILTERSAVEPTCLOUD_H

#include "motion/sensor/filters/Filter.h"
#include "motion/sensor/utils/CudaMallocHelper.h"

namespace motion {
namespace sensor {

// forward declaration
class MotionSensor;

/// @addtogroup sensor_filters
/// @{

/// A filter that, when applied to a sensor, saves point cloud data. Format will be CSV one point per line, with data as
/// X,Y,Z,I
class MOTION_SENSOR_API MotionFilterSavePtCloud : public MotionFilter {
  public:
    /// Class constructor
    /// @param data_path Path to where data should be saved
    /// @param name the name of the filter
    MotionFilterSavePtCloud(std::string data_path = "", std::string name = "MotionFilterSavePtCloud");

    /// Class destructor
    virtual ~MotionFilterSavePtCloud();

    /// Apply function. Saves point cloud data in CSV file format.
    virtual void Apply();

    /// Initializes all data needed by the filter access apply function.
    /// @param pSensor A pointer to the sensor on which the filter is attached.
    /// @param bufferInOut A buffer that is passed into the filter.
    virtual void Initialize(std::shared_ptr<MotionSensor> pSensor, std::shared_ptr<SensorBuffer>& bufferInOut);

  private:
    std::string m_path;                                   ///< path to saved data
    unsigned int m_frame_number = 0;                      ///< frame counter for saving sequential frames
    std::shared_ptr<SensorDeviceXYZIBuffer> m_buffer_in;  ///< input buffer for point cloud
    std::shared_ptr<SensorHostXYZIBuffer> m_host_buffer;  ///< input buffer for point cloud
    CUstream m_cuda_stream;
};

/// @}

}  // namespace sensor
}  // namespace motion

#endif
