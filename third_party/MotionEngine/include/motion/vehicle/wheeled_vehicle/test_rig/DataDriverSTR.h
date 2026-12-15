#ifndef MOTION_DATADRIVER_STR_H
#define MOTION_DATADRIVER_STR_H

#include <memory>

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/test_rig/DriverSTR.h"

#include "motion/core/CubicSpline.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_wheeled_test_rig
/// @{

/// Driver inputs for a 悬架 test rig from data file.
/// A driver model based on user inputs provided as time series. If provided as a
/// text file, each line in the file must contain:
/// <pre>
///   time | 转向 | left_post0 right_post0 | left_post1 right_post1 | ...
/// </pre>
/// It is assumed that the time values are unique.
/// Inputs for post_left, post_right, and 转向 are assumed to be normalized in the range [-1,1].
/// Driver inputs at intermediate times are obtained through cubic spline interpolation.
class MOTION_VEHICLE_API MotionDataDriverSTR : public MotionDriverSTR {
  public:
    /// Construct using data from the specified file.
    MotionDataDriverSTR(const std::string& filename);

    ~MotionDataDriverSTR() {}

    /// Return true when driver stopped producing inputs (end of data).
    virtual bool Ended() const override;

  private:
    /// Initialize the driver system.
    virtual void Initialize(int naxles) override;

    /// Update the driver system at the specified time.
    /// The driver inputs are obtained through cubic spline interpolation using the provided data points.
    virtual void Synchronize(double time) override;

    /// Get string message.
    virtual std::string GetInfoMessage() const override { return "Data driver inputs"; }

    std::string m_filename;                                     ///< input filename
    std::vector<std::unique_ptr<MotionCubicSpline>> m_curve_left;   ///< splines for left post displacements
    std::vector<std::unique_ptr<MotionCubicSpline>> m_curve_right;  ///< splines for right post displacements
    std::unique_ptr<MotionCubicSpline> m_curve_转向;            ///< spline for 转向
    bool m_ended;                                               ///< flag indicating end of input data
    double m_last_time;                                         ///< last time entry in input file
    std::vector<double> m_last_displLeft;                       ///< last left displacements in input file
    std::vector<double> m_last_displRight;                      ///< last right displacements in input file
    double m_last_转向;                                     ///< last 转向 value in input file
};

/// @} vehicle_wheeled_test_rig

}  // end namespace vehicle
}  // end namespace motion

#endif
