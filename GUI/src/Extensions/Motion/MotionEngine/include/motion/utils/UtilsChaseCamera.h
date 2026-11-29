#ifndef MOTION_UTILS_CHASECAMERA_H
#define MOTION_UTILS_CHASECAMERA_H

#include "motion/core/ApiCE.h"
#include "motion/physics/Body.h"

namespace motion {
namespace utils {

/// 工具函数 class for a generic chase camera which can be associated with any MotionBody in a Motion system.
/// This camera tracks a given point on the associated body (typically the chassis of a vehicle).
class MotionApi MotionChaseCamera {
  public:
    /// Chase camera operation mode
    enum State {
        Chase,   ///< camera attached to a "flexible cantilever" behind the body
        Follow,  ///< camera attached to a "flexible beam" articulated on the body
        Track,   ///< camera is fixed and tracks the body
        Inside,  ///< camera is rigidly fixed at a given point on the body
        Free     ///< detached camera
    };

    /// Construct a chase camera associated with the given body.
    MotionChaseCamera(std::shared_ptr<MotionBody> chassis);

    ~MotionChaseCamera() {}

    /// Initialize the chase camera.
    void Initialize(const MotionVector<>& ptOnChassis,       ///< target point on associated body
                    const MotionCoordsys<>& driverCoordsys,  ///< local driver position (for `Inside` mode)
                    double chaseDist,    ///< base value for distance behind target point on associated body
                    double chaseHeight,  ///< base value for height above target point on associated body
                    const MotionVector<>& up = MotionVector<>(0, 0, 1),  ///< vertical direction of the world frame
                    const MotionVector<>& fwd = MotionVector<>(1, 0, 0)  ///< forward direction of the world frame
    );

    /// Update internal dynamics.
    void Update(double step);

    /// Control chase distance.
    void Zoom(int val);

    /// Control angle (in horizontal plane) around target point.
    void Turn(int val);

    /// Control camera height (for `Free` mode).
    void Raise(int val);

    /// 设置 chase camera operation mode.
    void SetState(State s);

    /// Overwrite chase camera position.
    void SetCameraPos(const MotionVector<>& pos);

    /// Overwrite chase camera angle (in horizontal plane).
    void SetCameraAngle(double angle);

    /// 获取 current operation mode.
    State GetState() const { return m_state; }

    /// 返回一个 string description of the current operation mode.
    const std::string& GetStateName() const { return m_stateNames[m_state]; }

    /// Get current camera location (expressed in the world frame).
    MotionVector<> GetCameraPos() const;

    /// Get current location of the target point (expressed in the world frame).
    MotionVector<> GetTargetPos() const;

    /// Set internal dynamics gain for camera movement in the horizontal plane.
    void SetHorizGain(double g) { m_horizGain = g; }

    /// Set internal dynamics gain for camera movement in the vertical direction.
    void SetVertGain(double g) { m_vertGain = g; }

    /// Set zoom limits.
    void SetMultLimits(double minMult, double maxMult);

    /// Change the associated body.
    void SetChassis(std::shared_ptr<MotionBody> chassis);

    /// 设置 target point on the associated body.
    void SetTargetPoint(const MotionVector<>& point) { m_ptOnChassis = point; }

    /// 设置 chase distance.
    void SetChaseDistance(double dist) { m_dist = dist; }

    /// 设置 chase height.
    void SetChaseHeight(double height) { m_height = height; }

  private:
    /// Calculate derivatives for internal dynamics ODE.
    MotionVector<> calcDeriv(const MotionVector<>& loc);

    State m_state;  ///< current camera operation mode

    MotionVector<> m_up;   ///< world up direction
    MotionVector<> m_fwd;  ///< world forward direction

    std::shared_ptr<MotionBody> m_chassis;  ///< associated body
    MotionVector<> m_ptOnChassis;           ///< target point on associated body (in local coordinates)
    MotionCoordsys<> m_driverCsys;          ///< "driver" position on associated body (for `Inside` mode)
    double m_dist;                      ///< chase distance (behind target point)
    double m_height;                    ///< chase height (above target point)
    double m_mult;                      ///< zoom multiplier
    double m_angle;                     ///< camera angle (in horizontal plane)

    MotionVector<> m_loc;      ///< current camera location
    MotionVector<> m_lastLoc;  ///< last cached camera location (used when switching modes)

    double m_horizGain;  ///< internal dynamics gain for camera movement in horizontal plane
    double m_vertGain;   ///< internal dynamics gain for camera movement in vertical direction
    double m_minMult;    ///< lower zoom limit
    double m_maxMult;    ///< upper zoom limit

    static const double m_maxTrackDist2;
    static const std::string m_stateNames[5];
};

}  // end namespace utils
}  // end namespace motion

#endif
