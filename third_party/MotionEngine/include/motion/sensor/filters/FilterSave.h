#ifndef MOTION_FILTERSAVE_H
#define MOTION_FILTERSAVE_H

#include "motion/sensor/filters/Filter.h"

#include <cuda.h>

namespace motion {
namespace sensor {

// forward declaration
class MotionSensor;

/// @addtogroup sensor_filters
/// @{

/// A filter that, when applied to a sensor, saves the data as an image.
class MOTION_SENSOR_API MotionFilterSave : public MotionFilter {
  public:
    /// Class constructor
    /// @param data_path The path to save the data
    /// @param name the name of the filter
    MotionFilterSave(std::string data_path = "", std::string name = "MotionFilterSave");

    /// Class destructor
    virtual ~MotionFilterSave() {}

    /// Apply function. Saves image data.
    virtual void Apply();

    /// Initializes all data needed by the filter access apply function.
    /// @param pSensor A pointer to the sensor on which the filter is attached.
    /// @param bufferInOut A buffer that is passed into the filter.
    virtual void Initialize(std::shared_ptr<MotionSensor> pSensor, std::shared_ptr<SensorBuffer>& bufferInOut);

  private:
    std::string m_path;               ///< path to where data should be saved
    unsigned int m_frame_number = 0;  ///< frame counter to prevent overwriting data

    std::shared_ptr<SensorDeviceRGBA8Buffer> m_rgba8_in;  ///< input buffer for rgba8 image
    std::shared_ptr<SensorHostRGBA8Buffer> m_host_rgba8;  ///< host buffer for rgba8 image

    std::shared_ptr<SensorDeviceR8Buffer> m_r8_in;  ///< input buffer for r8 image
    std::shared_ptr<SensorHostR8Buffer> m_host_r8;  ///< host buffer for r8 image

    std::shared_ptr<SensorHostSemanticBuffer> m_semantic_in;    ///< input buffer for semantic image
    std::shared_ptr<SensorHostSemanticBuffer> m_host_semantic;  ///< host buffer for semantic image

    CUstream m_cuda_stream;  ///< reference to the cuda stream
};

/// @}

}  // namespace sensor
}  // namespace motion

#endif
