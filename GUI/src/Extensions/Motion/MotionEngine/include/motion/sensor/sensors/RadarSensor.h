#ifndef MOTION_RADARSENSOR_H
#define MOTION_RADARSENSOR_H

#include "motion/sensor/sensors/OptixSensor.h"

namespace motion {
namespace sensor {

/// @addtogroup sensor_sensors
/// @{

/// Radar Class/ This corresponds to a fmcw radar
class MOTION_SENSOR_API MotionRadarSensor : public MotionOptixSensor {
  public:
    /// Constructor for the base radar class
    /// @param parent Body to which the sensor is attached
    /// @param updateRate the rate at which the sensor will be updated
    /// @param offsetPose the relative mounting position of the sensor
    /// @param w Width in number of samples of a radar scan
    /// @param h Height in number of samples of a radar scan
    /// @param hfov Horizontal field of view of the lidar
    /// @param vfov vertical angle of the lidar
    /// @param max_distance the farthest detectable distance for the radar
    /// @param clip_near Near clipping distance so that lidar sensor can be easily placed inside a 可视化 object
    /// (sensor housing)
    MotionRadarSensor(std::shared_ptr<motion::MotionBody> parent,
                  const float updateRate,
                  motion::MotionFrame<double> offsetPose,
                  const unsigned int w,
                  const unsigned int h,
                  const float hfov,
                  const float vfov,
                  const float max_distance,
                  const float clip_near = 1e-3f);

    /// Class destructor
    ~MotionRadarSensor();

    /// Gives the horizontal field of view of the radar (angle between right-most and left-most ray for a "frame").
    /// Horizontal field of view should be 360-(angular resulution) in degrees for a full 360 degree scanning radar.
    /// @return The horizontal field of view of the radar sensor
    float GetHFOV() const { return m_hFOV; }

    /// 返回 vertical field of view the radar
    /// @return The vertical field of view the radar sensor
    float GetVFOV() const { return m_vFOV; }


    /// 返回 maximum range of the radar
    /// @return The maximum distance for the radar
    float GetMaxDistance() const { return m_max_distance; }

    /// 返回 near clipping distance
    /// @return the near clipping distance
    float GetClipNear() const { return m_clip_near; }

    /// 返回 translational velocity of the object the radar is attached to
    /// @return 返回 translational velocity of the object the radar is attached to
    MotionVector<double> GetTranslationalVelocity() { return m_parent->GetPos_dt(); }

    /// 返回 angular velocity of the object the radar is attached to
    /// @return 返回 angular velocity of the object the radar is attached to
    MotionVector<double> GetAngularVelocity() { return m_parent->GetWvel_loc(); }

  private:
    float m_hFOV;            ///< the horizontal field of view of the radar
    float m_vFOV;            ///< vertical field of view of the radar
    float m_max_distance;    ///< max distance for radar
    float m_clip_near;       ///< near clipping distance so that radar sensor housings can be transparent to self
};

/// @} sensor_sensors

}  // namespace sensor
}  // namespace motion

#endif
