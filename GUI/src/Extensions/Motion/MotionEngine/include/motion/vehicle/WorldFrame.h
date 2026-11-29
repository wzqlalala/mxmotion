#ifndef MOTION_WORLD_FRAME_H
#define MOTION_WORLD_FRAME_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/core/Matrix33.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle
/// @{

/// Definition of the world frame for Motion::Vehicle simulations.
/// The default is an ISO frame (Z up, X forward, Y to the left) and vehicle are assumed to be modeled in such a
/// reference frame. However, this class allows a Motion::Vehicle model to be simulated in a scene specified in a
/// different reference frame (for example, a Y up frame).
/// The world frame is uniquely defined through a rotation matrix (the rotation required to align the ISO frame with the
/// desired world frame). To change the world frame definition from the default ISO convention, the desired world frame
/// must be set **before** any Motion::Vehicle library call.
class MOTION_VEHICLE_API MotionWorldFrame {
  public:
    MotionWorldFrame(MotionWorldFrame const&) = delete;
    void operator=(MotionWorldFrame const&) = delete;

    /// 设置 world frame as a rotation from the base ISO frame.
    static void Set(const MotionMatrix33<>& rot);

    /// 设置 world frame as a (right-handed) frame with Y up.
    /// This corresponds to a rotation of 90 degrees about the X axis.
    static void SetYUP();

    /// Return `true` if the world frame is an ISO reference frame and `false` otherwise.
    static bool IsISO();

    /// 获取 world frame rotation matrix.
    static const MotionMatrix33<>& Rotation();

    /// 获取 world frame orientation as a quaternion.
    static const MotionQuaternion<>& Quaternion();

    /// 获取 vertical direction of the world frame.
    static const MotionVector<>& Vertical();

    /// 获取 forward direction of the world frame.
    static const MotionVector<>& Forward();

    /// Re-express a vector from the current world frame into the ISO frame.
    static MotionVector<> ToISO(const MotionVector<>& v);

    /// Re-express a vector from the ISO frame to the current world frame.
    static MotionVector<> FromISO(const MotionVector<>& v);

    /// 获取 height of a given vector in the current world frame (i.e., the projection of the vector onto the
    /// vertical direction).
    static double Height(const MotionVector<>& v);

    /// Project a given vector onto the horizontal plane of the world frame.
    static void Project(MotionVector<>& v);

  private:
    /// Default world frame is ISO, corresonding to an identity rotation.
    MotionWorldFrame() : m_rot(1), m_quat(1, 0, 0, 0), m_vertical(0, 0, 1), m_forward(1, 0, 0), m_ISO(true) {}

    /// 返回 (unique) instance of the world frame.
    static MotionWorldFrame& instance() {
        static MotionWorldFrame world_frame;
        return world_frame;
    }

    MotionMatrix33<> m_rot;     ///< world frame orientation (relative to ISO) as rotation matrix
    MotionQuaternion<> m_quat;  ///< world frame orientation (relative to ISO) as quaternion
    MotionVector<> m_vertical;  ///< vertical direction of the world frame
    MotionVector<> m_forward;   ///< forward direction of the world frame
    bool m_ISO;             ///< flag indicating whther or not the world frame is ISO
};

/// @} vehicle

}  // end namespace vehicle
}  // end namespace motion

#endif
