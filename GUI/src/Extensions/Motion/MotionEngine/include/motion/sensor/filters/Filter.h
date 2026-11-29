#ifndef MOTION_FILTER_H
#define MOTION_FILTER_H

#include <memory>
#include <string>
#include "motion/sensor/sensors/SensorBuffer.h"
#include "motion/sensor/ApiSensor.h"
#include "motion/core/Types.h"

namespace motion {
namespace sensor {

// forward declaration
class MotionSensor;

/// @addtogroup sensor_filters
/// @{

/// 基类 for all filters that can be applied to a sensor after initial rendering. Any filters that will be added
/// to a sensor must inherit from here.
class MOTION_SENSOR_API MotionFilter {
  public:
    /// Virtual class desctructor
    virtual ~MotionFilter(){};

    /// Virtual apply function. This will be called sequentially for all filters in a filter list. This should contain
    /// the necessary processing during the simulation. This must be threadsafe when applied to a MotionOptixSensor.
    virtual void Apply() = 0;

    /// Virtual initialize function. This will be called once when added to the MotionSensorManager. It should create all
    /// the necessary memory space and setup any data that will be needed in the apply function. This function does not
    /// need to be threadsafe so can be used to access and store any sensor specific information that is needed later.
    /// @param pSensor A pointer to the sensor to which it is attached
    /// @param bufferInOut The pointer that is passed from one filter to the next. Can be changed by the filter when
    /// augmentation does not happen in place.
    virtual void Initialize(std::shared_ptr<MotionSensor> pSensor, std::shared_ptr<SensorBuffer>& bufferInOut) = 0;

    /// Accesses the name of the filter. Name not used for any critical processes. Optional use for clarity.
    /// A string reference to the filter's name.
    std::string& Name() { return m_name; }

  protected:
    /// protected constructor for the filter which requires a name as input.
    /// @param name A string name of the filter.
    MotionFilter(std::string name) { Name() = name; }
    /// Error function for invalid filter graph: null buffer found
    void InvalidFilterGraphNullBuffer(std::shared_ptr<MotionSensor> pSensor);
    /// Error function for invalid filter graph: type mismatch in graph
    void InvalidFilterGraphBufferTypeMismatch(std::shared_ptr<MotionSensor> pSensor);
    /// Error function for invalid filter graph: type mismatch in graph
    void InvalidFilterGraphSensorTypeMismatch(std::shared_ptr<MotionSensor> pSensor);

  private:
    std::string m_name;  ///< stores the name of the filter.
};

/// @}

}  // namespace sensor
}  // namespace motion

#endif
