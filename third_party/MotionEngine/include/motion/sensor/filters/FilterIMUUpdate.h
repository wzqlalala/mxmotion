#ifndef MOTION_FILTERIMUUPDATE_H
#define MOTION_FILTERIMUUPDATE_H

#include <memory>
#include <random>
#include <queue>
#include "motion/sensor/filters/Filter.h"
#include "motion/core/Vector.h"
#include "motion/core/Mathematics.h"

namespace motion {
namespace sensor {

// forward declaration
class MotionSensor;
class MotionNoiseModel;
class MotionAccelerometerSensor;
class MotionGyroscopeSensor;
class MotionMagnetometerSensor;

/// @addtogroup sensor_filters
/// @{

/// 类： generating IMU data
class MOTION_SENSOR_API MotionFilterAccelerometerUpdate : public MotionFilter {
  public:
    /// Class constructor
    /// @param noise_model The noise model to use when augmenting the IMU data
    MotionFilterAccelerometerUpdate(std::shared_ptr<MotionNoiseModel> noise_model);

    /// Apply function. Generates IMU data.
    /// @param pSensor A pointer to the sensor on which the filter is attached.
    /// @param bufferInOut A buffer that is passed into the filter.
    virtual void Apply();

    /// Initializes all data needed by the filter access apply function.
    /// @param pSensor A pointer to the sensor.
    /// @param bufferInOut pointer to the process buffer
    virtual void Initialize(std::shared_ptr<MotionSensor> pSensor, std::shared_ptr<SensorBuffer>& bufferInOut);

  private:
    std::shared_ptr<MotionAccelerometerSensor> m_accSensor;
    std::shared_ptr<SensorHostAccelBuffer> m_bufferOut;  ///< For holding generated IMU data
    std::shared_ptr<MotionNoiseModel> m_noise_model;      ///< The noise model for augmenting data
};

/// 类： generating IMU data
class MOTION_SENSOR_API MotionFilterGyroscopeUpdate : public MotionFilter {
  public:
    /// Class constructor
    /// @param noise_model The noise model to use when augmenting the IMU data
    MotionFilterGyroscopeUpdate(std::shared_ptr<MotionNoiseModel> noise_model);

    /// Apply function. Generates IMU data.
    /// @param pSensor A pointer to the sensor on which the filter is attached.
    /// @param bufferInOut A buffer that is passed into the filter.
    virtual void Apply();

    /// Initializes all data needed by the filter access apply function.
    /// @param pSensor A pointer to the sensor.
    /// @param bufferInOut pointer to the process buffer
    virtual void Initialize(std::shared_ptr<MotionSensor> pSensor, std::shared_ptr<SensorBuffer>& bufferInOut);

  private:
    std::shared_ptr<MotionGyroscopeSensor> m_gyroSensor;
    std::shared_ptr<SensorHostGyroBuffer> m_bufferOut;  ///< For holding generated IMU data
    std::shared_ptr<MotionNoiseModel> m_noise_model;     ///< The noise model for augmenting data
};

/// 类： generating IMU data
class MOTION_SENSOR_API MotionFilterMagnetometerUpdate : public MotionFilter {
  public:
    /// Class constructor
    /// @param noise_model The noise model to use when augmenting the IMU data
    /// @param gps_reference The GPS reference location for the simulation origin
    MotionFilterMagnetometerUpdate(std::shared_ptr<MotionNoiseModel> noise_model, MotionVector<double> gps_reference);

    /// Apply function. Generates IMU data.
    /// @param pSensor A pointer to the sensor on which the filter is attached.
    /// @param bufferInOut A buffer that is passed into the filter.
    virtual void Apply();

    /// Initializes all data needed by the filter access apply function.
    /// @param pSensor A pointer to the sensor.
    /// @param bufferInOut pointer to the process buffer
    virtual void Initialize(std::shared_ptr<MotionSensor> pSensor, std::shared_ptr<SensorBuffer>& bufferInOut);

  private:
    std::shared_ptr<MotionMagnetometerSensor> m_magSensor;
    std::shared_ptr<SensorHostMagnetBuffer> m_bufferOut;  ///< For holding generated IMU data
    std::shared_ptr<MotionNoiseModel> m_noise_model;          ///< The noise model for augmenting data
    MotionVector<double> m_gps_reference;                     ///< gps reference location

    const double theta_0 = 80.65 * MOTION_DEG_TO_RAD;  // latitude of magnetic pole
    const double phi_0 = -72.68 * MOTION_DEG_TO_RAD;   // longitude of magnetic pole
    const double B_0 = 0.305;                        // mean magnetic field at magnetic equator (in Gauss)
};

/// @}

}  // namespace sensor
}  // namespace motion

#endif
