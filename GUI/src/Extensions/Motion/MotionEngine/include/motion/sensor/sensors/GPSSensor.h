#ifndef MOTION_GPSSENSOR_H
#define MOTION_GPSSENSOR_H

// #include "ApiSensor.h"

#include "motion/sensor/sensors/SensorBase.h"
#include "motion/sensor/filters/FilterGPSUpdate.h"
#include "motion/physics/System.h"
#include "motion/sensor/utils/GPSUtils.h"

namespace motion {
namespace sensor {

/// @addtogroup sensor_sensors
/// @{

/// GPS class. This class uses the reference location of a simulation and spherically maps the cartesian space
/// simulation onto a sphere, calculating the latitude, longitude, altitude relative to the Earth's surface.
/// The reference location defines what GPS coordinates are associated with the origin of the simulation. The mapping is
/// performed such that the +Z-axis points up, +X-axis points East, and the +Y-axis points North.
class MOTION_SENSOR_API MotionGPSSensor : public MotionDynamicSensor {
  public:
    /// Class constructor
    /// @param parent Body to which the sensor is attached.
    /// @param updateRate Rate at which the sensor should update.
    /// @param offsetPose Relative position and orientation of the sensor with respect to its parent object.
    // @param lag Lag time between end of data collection and when data becomes available to the user.
    // @param collection_window Collection time over which the sensor should collect data from the simulation.
    /// @param gps_reference Reference location in GPS coordinates (longitude, latitude, altitude) of simulation origin
    /// @param noise_model The noise model that should be used for augmenting the GPS data.
    MotionGPSSensor(std::shared_ptr<motion::MotionBody> parent,
                float updateRate,
                motion::MotionFrame<double> offsetPose,
                MotionVector<double> gps_reference,
                std::shared_ptr<MotionNoiseModel> noise_model);

    /// Class destructor
    ~MotionGPSSensor();
    virtual void PushKeyFrame();
    virtual void ClearKeyFrames();

  private:
    /// Variable for communicating the sensor's keyframes from the MotionSystem into the data generation filter
    std::vector<std::tuple<float, MotionVector<double>>> m_keyframes;
    friend class MotionFilterGPSUpdate;
};

/// @} sensor_sensors

}  // namespace sensor
}  // namespace motion

#endif
