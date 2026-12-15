#ifndef MOTION_ROADDRIVER_TTR_H
#define MOTION_ROADDRIVER_TTR_H

#include <string>
#include <vector>
#include <utility>

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/tracked_vehicle/test_rig/DriverTTR.h"

#include "motion/core/CubicSpline.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_tracked_test_rig
/// @{

/// Driver inputs for a track test rig based on road profile.
/// A driver model based on a user-specified road profile.  Post displacements are computed based on current road height
/// at each post location and a given translation speed of the road profile. The road profile input data is assumed to
/// contain (x,z) pairs, with x locations in increasing order.
class MOTION_VEHICLE_API MotionRoadDriverTTR : public MotionDriverTTR {
  public:
    /// Construct using data from the specified file.
    MotionRoadDriverTTR(const std::string& filename,  ///< name of data file
                    double speed                  ///< translation speed
    );

    ~MotionRoadDriverTTR();
    
    /// Return true when driver stopped producing inputs (end of data).
    virtual bool Ended() const override;

  private:
    /// Initialize the driver system.
    virtual void Initialize(size_t num_posts, const std::vector<double>& locations) override;

    /// Update the driver system at the specified time.
    virtual void Synchronize(double time) override;

    /// Get string message.
    virtual std::string GetInfoMessage() const override { return "Road driver inputs"; }

    std::string m_filename;       ///< input file name
    double m_speed;               ///< vehicle speed over road profile
    MotionCubicSpline* m_curve_road;  ///< spline for road profile
    double m_min;                 ///< first value of road x
    double m_max;                 ///< last value fo road x
    bool m_ended;                 ///< flag indicating end of input data
};

/// @} vehicle_tracked_test_rig

}  // end namespace vehicle
}  // end namespace motion

#endif
