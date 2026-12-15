#ifndef MOTION_FILTEROPTIXRENDER_H
#define MOTION_FILTEROPTIXRENDER_H

#include <memory>
#include "motion/sensor/filters/Filter.h"
#include "motion/sensor/filters/FilterVisualize.h"
#include "motion/sensor/optix/OptixUtils.h"
#include "motion/sensor/sensors/OptixSensor.h"
#include "motion/sensor/optix/OptixPipeline.h"
#include "motion/sensor/optix/OptixDefinitions.h"

namespace motion {
namespace sensor {

// forward declaration
class MotionSensor;

/// @addtogroup sensor_filters
/// @{

class MOTION_SENSOR_API MotionOptixDenoiser {
  public:
    MotionOptixDenoiser(OptixDeviceContext context);
    ~MotionOptixDenoiser();
    void Initialize(unsigned int w,
                    unsigned int h,
                    CUstream stream,
                    half4* input_buffer,
                    half4* albedo_buffer,
                    half4* normal_buffer,
                    half4* output_buffer);
    void Execute();

  private:
    CUstream m_cuda_stream;
    OptixDenoiser m_denoiser = nullptr;
    OptixDenoiserParams m_params = {};
    CUdeviceptr md_intensity = 0;
    CUdeviceptr md_scratch = 0;
    uint32_t m_scratch_size = 0;
    CUdeviceptr md_state = 0;
    uint32_t m_state_size = 0;
    std::vector<OptixImage2D> md_inputs;
    OptixImage2D md_output;
};

/// A filter that generates data for a MotionOptixSensor
class MOTION_SENSOR_API MotionFilterOptixRender : public MotionFilter {
  public:
    /// Class constructor
    MotionFilterOptixRender();

    virtual ~MotionFilterOptixRender();

    /// Apply function. Generates data for MotionOptixSensors
    /// @param pSensor A pointer to the sensor on which the filter is attached.
    /// @param bufferInOut A buffer that is passed into the filter.
    virtual void Apply();

    /// Initializes all data needed by the filter access apply function.
    /// @param pSensor A pointer to the sensor.
    /// @param bufferInOut A pointer to the process buffer
    virtual void Initialize(std::shared_ptr<MotionSensor> pSensor, std::shared_ptr<SensorBuffer>& bufferInOut);

  private:
    /// Finds visual filters
    std::shared_ptr<MotionFilterVisualize> FindOnlyVisFilter(std::shared_ptr<MotionSensor> pSensor);

    std::shared_ptr<SensorBuffer> m_bufferOut;
    std::weak_ptr<MotionOptixSensor> m_optixSensor;  ///< for holding a weak reference to parent sensor
    CUstream m_cuda_stream;                      ///< reference to a cuda stream

    std::shared_ptr<MotionOptixDenoiser> m_denoiser;  ///< denoiser in case there is global illumination
    std::shared_ptr<curandState_t> m_rng;         ///< rng buffer for camera jitter or ray bounces

    // Special handles that will accessed by MotionOptixEngine
    OptixPipeline m_optix_pipeline;  ///< to hold reference to thte optix pipeline of this sensor
    ContextParameters* m_optix_params;
    std::shared_ptr<OptixShaderBindingTable> m_optix_sbt;
    std::shared_ptr<Record<RaygenParameters>> m_raygen_record;  ///< ray generation record
    float m_time_stamp;                                         ///< time stamp for when the data (render) was launched

    friend class MotionOptixEngine;  ///< MotionOptixEngine is allowed to set and use the private members
};

/// @}

}  // namespace sensor
}  // namespace motion

#endif
