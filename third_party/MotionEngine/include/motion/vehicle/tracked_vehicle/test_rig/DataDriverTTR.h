#ifndef MOTION_DATADRIVER_TTR_H
#define MOTION_DATADRIVER_TTR_H

#include <string>
#include <vector>

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/tracked_vehicle/test_rig/DriverTTR.h"

#include "motion/core/CubicSpline.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked_test_rig
/// @{

/// Driver inputs for a track test rig from data file.
/// A driver model based on user inputs provided as time series. If provided as a
/// text file, each line in the file must contain the following values:
/// <pre>
///   time  displ_post1 displ_post_2 ... throttle
/// </pre>
/// It is assumed that the time values are unique.
/// If the time values are not sorted, this must be specified at construction.
/// Inputs for post displacements and throttle are assumed to be in [-1, 1].
/// Driver inputs at intermediate times are obtained through linear interpolation.
class MOTION_VEHICLE_API MotionDataDriverTTR : public MotionDriverTTR {
  public:
    /// Construct using data from the specified file.
    MotionDataDriverTTR(const std::string& filename);

    ~MotionDataDriverTTR();

    /// Return true when driver stopped producing inputs (end of data).
    virtual bool Ended() const override;

  private:
    /// Initialize the driver system.
    virtual void Initialize(size_t num_posts, const std::vector<double>& locations) override;

    /// Update the driver system at the specified time.
    /// The driver inputs are obtained through linear interpolation between the provided data points.
    virtual void Synchronize(double time) override;

    virtual std::string GetInfoMessage() const override { return "Data driver inputs"; }

    std::string m_filename;                     ///< input file name
    std::vector<MotionCubicSpline*> m_curve_displ;  ///< splines for post displacements
    MotionCubicSpline* m_curve_throttle;            ///< spline for throttle
    bool m_ended;                               ///< flag indicating end of input data
    double m_last_time;                         ///< last time entry in input file
    std::vector<double> m_last_displ;           ///< last displacements in input file
    double m_last_throttle;                     ///< last throttle value in input file
};

/// @} vehicle_tracked_test_rig

}  // end namespace vehicle
}  // end namespace motion

#endif
