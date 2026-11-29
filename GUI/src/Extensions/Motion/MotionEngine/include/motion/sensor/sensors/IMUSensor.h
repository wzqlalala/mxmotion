#ifndef MOTION_IMUSENSOR_H
#define MOTION_IMUSENSOR_H

#include "motion/sensor/sensors/SensorBase.h"
#include "motion/sensor/filters/FilterIMUUpdate.h"
#include "motion/sensor/sensors/NoiseModel.h"

namespace motion {
namespace sensor {

/// @addtogroup sensor_sensors
/// @{

/// Accelerometer class. The data is collected from the physical quantities
/// computed for the parent object accounting for the offset pose. This sensor operates in lock-step with the Motion
/// simulation.
class MOTION_SENSOR_API MotionAccelerometerSensor : public MotionDynamicSensor {
  public:
    /// Class constructor for an accelerometer sensor
    /// @param parent Body to which the sensor is attached.
    /// @param updateRate Rate at which the sensor should update.
    /// @param offsetPose Relative position and orientation of the sensor with respect to its parent object.
    // @param lag Lag time between end of data collection and when data becomes available to the user.
    // @param collection_window Collection time over which the sensor should collect data from the simulation.
    /// @param noise_model Noise model for the sensor to use when augmentating data
    MotionAccelerometerSensor(std::shared_ptr<motion::MotionBody> parent,
                          float updateRate,
                          motion::MotionFrame<double> offsetPose,
                          std::shared_ptr<MotionNoiseModel> noise_model);
    /// Class destructor
    ~MotionAccelerometerSensor() {}
    virtual void PushKeyFrame();
    virtual void ClearKeyFrames();

  private:
    std::vector<MotionVector<double>> m_keyframes;  ///< stores keyframes for sensor
    friend class MotionFilterAccelerometerUpdate;
};
/// Gyroscope class. The data is collected from the physical quantities
/// computed for the parent object accounting for the offset pose. This sensor operates in lock-step with the Motion
/// simulation.
class MOTION_SENSOR_API MotionGyroscopeSensor : public MotionDynamicSensor {
  public:
    /// Class constructor for a gyroscope
    /// @param parent Body to which the sensor is attached.
    /// @param updateRate Rate at which the sensor should update.
    /// @param offsetPose Relative position and orientation of the sensor with respect to its parent object.
    // @param lag Lag time between end of data collection and when data becomes available to the user.
    // @param collection_window Collection time over which the sensor should collect data from the simulation.
    /// @param noise_model Noise model for the sensor to use when augmentating data
    MotionGyroscopeSensor(std::shared_ptr<motion::MotionBody> parent,
                      float updateRate,
                      motion::MotionFrame<double> offsetPose,
                      std::shared_ptr<MotionNoiseModel> noise_model);
    /// Class destructor
    ~MotionGyroscopeSensor() {}

    virtual void PushKeyFrame();
    virtual void ClearKeyFrames();

  private:
    std::vector<MotionVector<double>> m_keyframes;  ///< stores keyframes for sensor
    friend class MotionFilterGyroscopeUpdate;
};

/// Magnetometer class. The data is collected from the physical quantities
/// computed for the parent object accounting for the offset pose. This sensor operates in lock-step with the Motion
/// simulation.
class MOTION_SENSOR_API MotionMagnetometerSensor : public MotionDynamicSensor {
  public:
    /// Class constructor for a magnetometer
    /// @param parent Body to which the sensor is attached.
    /// @param updateRate Rate at which the sensor should update.
    /// @param offsetPose Relative position and orientation of the sensor with respect to its parent object.
    // @param lag Lag time between end of data collection and when data becomes available to the user.
    // @param collection_window Collection time over which the sensor should collect data from the simulation.
    /// @param noise_model Noise model for the sensor to use when augmentating data
    /// @param gps_reference the GPS reference location for the simulation origin
    MotionMagnetometerSensor(std::shared_ptr<motion::MotionBody> parent,
                         float updateRate,
                         motion::MotionFrame<double> offsetPose,
                         std::shared_ptr<MotionNoiseModel> noise_model,
                         MotionVector<double> gps_reference);
    /// Class destructor
    ~MotionMagnetometerSensor() {}
    virtual void PushKeyFrame();
    virtual void ClearKeyFrames();

  private:
    std::vector<MotionFrame<double>> m_keyframes;
    friend class MotionFilterMagnetometerUpdate;
};
/// @} sensor_sensors

}  // namespace sensor
}  // namespace motion

#endif
