#ifndef MOTION_TACHOMETER_H
#define MOTION_TACHOMETER_H

#include "motion/sensor/sensors/SensorBase.h"

namespace motion {
namespace sensor {


enum Axis {X, Y, Z};

/// @addtogroup sensor_sensors
/// @{

/// Tachometer class. This class queries themotion system for the angular velocity of the parent body.
class MOTION_SENSOR_API MotionTachometerSensor : public MotionDynamicSensor {
  public:
    /// Class constructor
    /// @param parent Body to which the sensor is attached
    /// @param update Rate at which the sensor should update.
    /// @param offsetPose Relative position and orientation of sensor relative to parent body
    /// @param axis Axis of rotation to measure (X,Y,Z)
    MotionTachometerSensor(std::shared_ptr<motion::MotionBody> parent, float update, motion::MotionFrame<double> offsetPose, Axis axis);
    /// Class destructor
    ~MotionTachometerSensor() {}
    virtual void PushKeyFrame();
    virtual void ClearKeyFrames();

  private:
    /// Variable for communicating the sensor's keyframes from the MotionSystem into the data generation filter
    std::vector<MotionVector<double>> m_keyframes;   
    friend class MotionFilterTachometerUpdate;
    Axis m_axis;
};

/// @} sensor_sensors

}  // namespace sensor
}  // namespace motion

#endif
