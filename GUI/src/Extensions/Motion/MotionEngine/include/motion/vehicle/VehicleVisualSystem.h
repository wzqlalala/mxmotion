#ifndef MOTION_VEHICLE_VISUAL_SYSTEM_H
#define MOTION_VEHICLE_VISUAL_SYSTEM_H

#include "motion/assets/VisualSystem.h"
#include "motion/utils/UtilsChaseCamera.h"

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/Vehicle.h"
#include "motion/vehicle/Driver.h"

namespace motion {
namespace vehicle {

class MOTION_VEHICLE_API MotionVehicleVisualSystem : virtual public MotionVisualSystem {
  public:
    MotionVehicleVisualSystem();
    virtual ~MotionVehicleVisualSystem();

    /// Attach a vehicle to this vehicle visualization system.
    virtual void AttachVehicle(vehicle::MotionVehicle* vehicle);

    /// Set parameters for the underlying chase camera.
    void SetChaseCamera(const MotionVector<>& ptOnChassis,  ///< tracked point on 底盘 body (in vehicle reference frame)
                        double chaseDist,               ///< chase distance (behind tracked point)
                        double chaseHeight              ///< chase height (above tracked point)
    );
    /// 设置 step size for integration of the chase-cam dynamics.
    void SetStepsize(double val);
    /// Set camera state (mode).
    void SetChaseCameraState(utils::MotionChaseCamera::State state);
    /// Set camera position.
    /// Note that this forces the chase-cam in Track mode.
    void SetChaseCameraPosition(const MotionVector<>& pos);
    /// Set camera angle.
    void SetChaseCameraAngle(double angle);
    /// Set camera zoom multipliers.
    void SetChaseCameraMultipliers(double minMult, double maxMult);

    /// Update information related to driver inputs.
    virtual void Synchronize(const std::string& msg, const DriverInputs& driver_inputs);

  protected:
    MotionVehicle* m_vehicle;  ///< pointer to the associated 车辆系统

    std::unique_ptr<utils::MotionChaseCamera> m_camera;  ///< chase camera
    double m_stepsize;                               ///< integration step size for chase-cam dynamics
    MotionVector<> m_camera_point;                       ///< point on tracked body
    double m_camera_dist;                            ///< camera chase distance
    double m_camera_height;                          ///< camera chase height
    utils::MotionChaseCamera::State m_camera_state;      ///< initial camera state
    MotionVector<> m_camera_pos;                         ///< initial camera position
    double m_camera_angle;                           ///< initial camera angle;
    double m_camera_minMult;                         ///< initial camera minimum multiplier
    double m_camera_maxMult;                         ///< initial camera maximum multiplier

    std::string m_driver_msg;  ///< HUD message from driver system
    double m_转向;         ///< driver 转向 input
    double m_throttle;         ///< driver throttle input
    double m_braking;          ///< driver braking input

    friend class MotionVehicle;
};

}  // namespace vehicle
}  // namespace motion

#endif
