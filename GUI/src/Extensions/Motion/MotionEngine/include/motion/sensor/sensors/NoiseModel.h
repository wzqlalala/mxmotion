#ifndef MOTION_NOISEMODEL_H
#define MOTION_NOISEMODEL_H
#include "motion/sensor/ApiSensor.h"
#include "motion/core/Vector.h"
#include <random>

namespace motion {
namespace sensor {

/// @addtogroup sensor_sensors
/// @{

/// Noise model base class
class MOTION_SENSOR_API MotionNoiseModel {
  public:
    /// Class constructor
    MotionNoiseModel() {}
    /// Class destructor
    ~MotionNoiseModel() {}

    /// Function for adding noise to data
    /// @param data data to augment
    virtual void AddNoise(MotionVector<double>& data) = 0;
    // virtual void AddNoise(motion::MotionVector<float>& gyro, motion::MotionVector<float>& acc) = 0;
};  // class MotionNoiseModel

/// Noise model: no noise
class MOTION_SENSOR_API MotionNoiseNone : public MotionNoiseModel {
  public:
    /// Class constructor
    MotionNoiseNone() {}
    /// Class destructor
    ~MotionNoiseNone() {}

    /// Function for adding noise to a set of values. This is empty and adds no noise.
    /// @param data data to augment
    virtual void AddNoise(MotionVector<double>& data) {}
};

class MOTION_SENSOR_API MotionNoiseNormal : public MotionNoiseModel {
  public:
    /// Class constructor
    /// @param mean The mean of the normal distribution
    /// @param stdev The standard deviation of the normal distribution
    MotionNoiseNormal(MotionVector<double> mean, MotionVector<double> stdev);
    // MotionNoiseNormal();
    /// Class destructor
    ~MotionNoiseNormal() {}

    /// Noise addition function. Adds no noise for this model.
    /// @param data data to augment
    virtual void AddNoise(MotionVector<double>& data);

  private:
    std::minstd_rand m_generator;  ///< random number generator
    MotionVector<double> m_mean;       ///< mean of the normal distribution
    MotionVector<double> m_stdev;      ///< standard deviation of the normal distribution
};

/// IMU Noise model: gaussian drifting noise with noncorrelated equal distributions
class MOTION_SENSOR_API MotionNoiseNormalDrift : public MotionNoiseModel {
  public:
    /// Class constructor
    MotionNoiseNormalDrift(double updateRate,
                       MotionVector<double> mean,
                       MotionVector<double> stdev,
                       double drift_bias,
                       double tau_drift);
    // MotionNoiseNormalDrift();
    /// Class destructor
    ~MotionNoiseNormalDrift() {}

    /// Function for adding noise to data
    /// @param data data to augment
    virtual void AddNoise(MotionVector<double>& data);

  private:
    std::minstd_rand m_generator;  ///< random number generator
    MotionVector<double> m_bias_prev;

    double m_updateRate;       ///< holding the sensor update rate for use in drift
    MotionVector<double> m_mean;   ///< mean of normal distribution for gyroscope
    MotionVector<double> m_stdev;  ///< standard deviation of normal distribution for gyroscope
    double m_drift_bias;       ///< bias component of gyroscope drift
    double m_tau_drift;        ///< time constant for gyroscope drift
};

/// @} sensor_sensors

}  // namespace sensor
}  // namespace motion

#endif
