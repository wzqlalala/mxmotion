#ifndef MOTION_FILTERUFF_H
#define MOTION_FILTERUFF_H

#include "motion/sensor/filters/Filter.h"
#include "NvInfer.h"
#include "NvUffParser.h"
#include <NvUtils.h>
#include <cuda_runtime_api.h>
#include "motion/sensor/tensorrt/TRTUtils.h"

#include <iostream>
#include <vector>

namespace motion {
namespace sensor {

/// @addtogroup sensor_tensorrt
/// @{

/// A filter that processes data through a pre-trained neural network, based on UFF format
class MOTION_SENSOR_API MotionFilterUFF : public MotionFilter {
  public:
    /// Class constructor
    MotionFilterUFF(std::string name = "MotionFilterUFF");

    /// Apply function runs data through neural network
    virtual void Apply();

    /// Initialize function for generating any information or structures needed once
    /// @param pSensor The sensor used for processing
    /// @param bufferInOut A shared pointer for passing data between filters
    virtual void Initialize(std::shared_ptr<MotionSensor> pSensor, std::shared_ptr<SensorBuffer>& bufferInOut);

  private:
    std::unique_ptr<nvinfer1::ICudaEngine, TRTDestroyer> m_inference_engine;  ///< object used for inference
    std::unique_ptr<nvinfer1::IExecutionContext, TRTDestroyer>
        m_inference_context;  ///< executing context for inference

    std::shared_ptr<float> m_input;        ///< input buffers for processing
    std::shared_ptr<float> m_output;       ///< output buffers for processing
    std::vector<void*> m_process_buffers;  ///< vector for pointers which inlcude input and output buffers

    std::shared_ptr<SensorDeviceRGBA8Buffer> m_buffer_in;
};
/// @} sensor_tensorrt

}  // namespace sensor
}  // namespace motion

#endif
