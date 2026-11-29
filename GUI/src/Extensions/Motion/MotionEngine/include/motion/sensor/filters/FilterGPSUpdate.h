#ifndef MOTION_FILTERGPSUPDATE_H
#define MOTION_FILTERGPSUPDATE_H

#include <memory>
#include <random>
#include <queue>
#include "motion/sensor/filters/Filter.h"
#include "motion/core/Vector.h"

namespace motion {
namespace sensor {

// forward declaration
class MotionSensor;
class MotionNoiseModel;
class MotionGPSSensor;

/// @addtogroup sensor_filters
/// @{

/// 类： generating GPS data for a GPS sensor
class MOTION_SENSOR_API MotionFilterGPSUpdate : public MotionFilter {
  public:
    /// Class constructor
    /// @param gps_reference The GPS location of the simulation origin
    /// @param noise_model The noise model for augmenting the GPS data
    MotionFilterGPSUpdate(MotionVector<double> gps_reference, std::shared_ptr<MotionNoiseModel> noise_model);

    /// Apply function. Generates GPS data.
    virtual void Apply();

    /// Initializes all data needed by the filter access apply function.
    /// @param pSensor A pointer to the sensor on which the filter is attached.
    /// @param bufferInOut A buffer that is passed into the filter.
    virtual void Initialize(std::shared_ptr<MotionSensor> pSensor, std::shared_ptr<SensorBuffer>& bufferInOut);

  private:
    std::shared_ptr<SensorHostGPSBuffer> m_bufferOut;  ///< buffer that will be used for passing to the next filter
    std::shared_ptr<MotionGPSSensor> m_GPSSensor;
    std::shared_ptr<MotionNoiseModel> m_noise_model;  ///< pointer to the noise model for augmenting GPS data
    MotionVector<double> m_ref;                       ///< for holding the reference location
};

/// @}

}  // namespace sensor
}  // namespace motion

#endif
