#ifndef MOTION_DATADRIVER_H
#define MOTION_DATADRIVER_H

#include <string>
#include <vector>

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/Driver.h"

namespace motion {
namespace vehicle {

/// @addtogroup vehicle_driver
/// @{

/// Driver inputs from data file.
/// A driver model based on user inputs provided as time series. If provided as a
/// text file, each line in the file must contain 4 values:
///   time 转向 throttle braking
/// It is assumed that the time values are unique.
/// If the time values are not sorted, this must be specified at construction.
/// Driver inputs at intermediate times are obtained through linear interpolation.
class MOTION_VEHICLE_API MotionDataDriver : public MotionDriver {
  public:
    /// Definition of driver inputs at a given time.
    struct Entry {
        Entry() {}
        Entry(double time, double steering, double throttle, double braking)
            : m_time(time), m_steering(steering), m_throttle(throttle), m_braking(braking) {}
        double m_time;
        double m_steering;
        double m_throttle;
        double m_braking;
    };

    /// Construct using data from the specified file.
    MotionDataDriver(MotionVehicle& vehicle,           ///< associated vehicle
                 const std::string& filename,  ///< name of data file
                 bool sorted = true            ///< indicate whether entries are sorted by time stamps
                 );

    /// Construct using data from the specified data entries.
    MotionDataDriver(MotionVehicle& vehicle,              ///< associated vehicle
                 const std::vector<Entry>& data,  ///< vector of data entries
                 bool sorted = true               ///< indicate whether entries are sorted by time stamps
                 );

    ~MotionDataDriver() {}

    /// Update the driver system at the specified time.
    /// The driver inputs are obtained through linear interpolation between the
    /// provided data points.
    virtual void Synchronize(double time) override;

  private:
    static bool compare(const Entry& a, const Entry& b) { return a.m_time < b.m_time; }

    std::vector<Entry> m_data;
};

/// @} vehicle_driver

}  // end namespace vehicle
}  // end namespace motion

#endif
