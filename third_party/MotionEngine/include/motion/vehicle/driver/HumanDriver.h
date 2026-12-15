#ifndef MOTION_HUMAN_DRIVER_H
#define MOTION_HUMAN_DRIVER_H

#include <string>

#include "motion/vehicle/Driver.h"
#include "motion/vehicle/Vehicle.h"
#include "motion/geometry/LineBezier.h"
#include "motion/utils/Filters.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_driver
/// @{

/// Closed-loop path-follower and speed maintaining driver model.
/// A driver model that combines a path 转向 controller and a speed controller.
/// The controller adjusts the 转向 input to follow the prescribed
/// path.  The output also adjusts throttle and braking inputs in order to maintain a varying speed that depends
/// on the curvature of the road.
///
class MOTION_VEHICLE_API MotionHumanDriver : public MotionDriver {
  public:
    /// Construct using the specified Bezier curve.
    MotionHumanDriver(MotionVehicle& vehicle,                   ///< associated vehicle
                  std::shared_ptr<MotionBezierCurve> path,  ///< Bezier curve with target path
                  const std::string& path_name,         ///< name of the path curve
                  double road_width = 5.0,              ///< road width
                  double max_wheel_turn_angle = 0,      ///< maximum wheel turning angle
                  double axle_space = 2.5               ///< wheel track
    );
    /// Construct using a JSON parameter file
    MotionHumanDriver(const std::string& filename,          ///< path of the JSON file
                  MotionVehicle& vehicle,                   ///< associated vehicle
                  std::shared_ptr<MotionBezierCurve> path,  ///< Bezier curve with target path
                  const std::string& path_name,         ///< name of the path curve
                  double road_width = 5.0,              ///< road width
                  double max_wheel_turn_angle = 0,      ///< maximum wheel turning angle
                  double axle_space = 2.5               ///< wheel track
    );
    ~MotionHumanDriver() {}

    /// Advance the state of this driver system by the specified duration.
    virtual void Advance(double step) override;

    /// Initialize the driver system
    virtual void Initialize() override;

    /// Export the Bezier curve for POV-Ray postprocessing.
    void ExportPathPovray(const std::string& out_dir);

    void SetPreviewTime(double Tp = 0.5) { m_Tp = MotionClamp(Tp, 0.2, 0.7); }

    void SetLateralGains(double Klat = 0.1, double Kug = 0) {
        m_Klat = MotionClamp(Klat, 0.02, 0.2);
        m_Kug = MotionClamp(Kug, 0.0, 5.0);
    }

    void SetLongitudinalGains(double Klong = 0.1, double Kplus = 0.1, double Kminus = 0.1) {
        m_Klong = MotionClamp(Klong, 0.05, 0.2);
        m_Kplus = MotionClamp(Kplus, 0.05, 1.0);
        m_Kminus = MotionClamp(Kminus, 0.05, 1.0);
    }

    void SetSpeedRange(double u0 = 10.0, double umax = 30.0);

    MotionVector<> GetTargetLocation() { return m_target; }

    MotionVector<> GetSentinelLocation() { return m_sentinel; }

    double GetTraveledDistance() { return m_distance; }

    double GetAverageSpeed() { return m_travel_time > 0.0 ? m_distance / m_travel_time : 0.0; }
    double GetMaxSpeed() { return m_speed_max; }
    double GetMinSpeed() { return m_speed_min; }
    double GetMaxLatAcc() { return m_left_acc; }
    double GetMinLatAcc() { return m_right_acc; }

  private:
    void Create();
    size_t GetNextI();
    size_t GetNextJ();
    std::shared_ptr<MotionBezierCurve> m_path;
    std::string m_pathName;  ///< for path visualization
    double m_road_width;
    double m_Tp;  ///< preview time
    double m_Klat;
    double m_Kug;
    double m_Klong;
    double m_Kplus;
    double m_Kminus;
    double m_u0;
    double m_umax;
    double m_uthres;
    MotionVector<> m_target;
    MotionVector<> m_sentinel;
    size_t m_idx_curr;
    size_t m_i_curr;
    size_t m_j_curr;
    std::vector<MotionVector<> > m_S_l;   ///< course definition points
    std::vector<MotionVector<> > m_R_l;   ///< direction vector: S_l[i+1] = S_l[i] + R_l[i]
    std::vector<MotionVector<> > m_R_lu;  ///< R_l with unit length, precalculated to avoid redundant calculations
    std::vector<MotionVector<> > m_Li;    ///< left road border
    std::vector<MotionVector<> > m_Rj;    ///< right road border
    double m_delta;
    double m_delta_max;
    double m_L;
    bool m_run_once;
    double m_distance;
    double m_travel_time;
    utils::MotionFilterI m_UIntegrator;
    utils::MotionButterworth_Lowpass m_acc_filter;
    double m_speed_max;
    double m_speed_min;
    double m_left_acc;
    double m_right_acc;
};

/// @} vehicle_driver

}  // end namespace vehicle
}  // namespace motion

#endif
