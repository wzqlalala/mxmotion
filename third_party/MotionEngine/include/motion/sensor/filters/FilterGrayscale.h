#ifndef MOTION_FILTERGRAYSCALE_H
#define MOTION_FILTERGRAYSCALE_H

#include "motion/sensor/filters/Filter.h"

#include <cuda.h>

namespace motion {
namespace sensor {

// forward declaration
class MotionSensor;

/// @addtogroup sensor_filters
/// @{

/// A filter that, when applied to a sensor, changes the RGB buffer to grayscale
class MOTION_SENSOR_API MotionFilterGrayscale : public MotionFilter {
  public:
    /// Class constructor
    /// @param name String name of the filter
    MotionFilterGrayscale(std::string name = {});

    /// Apply function. Converts RGB to Greyscale data.
    virtual void Apply();

    /// Initializes all data needed by the filter apply function.
    /// @param pSensor A pointer to the sensor on which the filter is attached.
    /// @param bufferInOut A buffer that is passed into the filter. This data is what will be made available for the
    /// user.
    virtual void Initialize(std::shared_ptr<MotionSensor> pSensor, std::shared_ptr<SensorBuffer>& bufferInOut);

  private:
    std::shared_ptr<SensorDeviceRGBA8Buffer> m_buffer_in;  ///< input buffer
    std::shared_ptr<SensorDeviceR8Buffer> m_buffer_out;    ///< Buffer for holding the greyscale data
    CUstream m_cuda_stream;                                ///< reference to the cuda stream
};

/// @}

}  // namespace sensor
}  // namespace motion

#endif
