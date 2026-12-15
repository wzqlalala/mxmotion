#ifndef SYN_FRAMEWORK_H
#define SYN_FRAMEWORK_H

#include "motion/core/Vector.h"
#include "motion/core/BezierCurve.h"

#include "motion/vehicle/Terrain.h"

#include "motion/synmotion/agent/SynAgent.h"

#ifdef MOTION_SENSOR
#include "motion/sensor/sensors/GPSSensor.h"
#else
#define EARTH_RADIUS 6371000.0  // [meters]
#endif                          // SENSOR

namespace motion {
namespace synmotion {

/// @addtogroup synmotion_utils
/// @{

/// @brief Wrapper class around MotionVector stores GPS points as (lat, long, alt) in degrees
class SYN_API GPScoord {
  public:
    /// Constructs a GPScoord with a default z value
    GPScoord(double x, double y, double z = 0) : m_vector(x, y, z) {}

    /// Access to components
    /// Primarily for cleaner and more understandable code
    const double lat() const { return m_vector.x(); }
    const double lon() const { return m_vector.y(); }
    const double alt() const { return m_vector.z(); }

    /// Access to components with conversions
    const double lat_rad() const { return lat() * MOTION_DEG_TO_RAD; }
    const double lon_rad() const { return lon() * MOTION_DEG_TO_RAD; }

    MotionVector<double> GetVector() const { return m_vector; }
    void SetVector(MotionVector<double> vector) { m_vector = vector; }

  private:
    MotionVector<double> m_vector;
};

/// @brief Holds a SynTerrain along with the GPS coordinate mapped to the origin of the MotionVector space
class SYN_API SynGPSTools {
  public:
    /// Construct a SynGPSTools object with the specified origin and attached terrain
    SynGPSTools(const GPScoord& origin, std::shared_ptr<vehicle::MotionTerrain> terrain);

    /// 析构函数
    ~SynGPSTools();

    /// @brief Optionally pass in a vertical offset for the points and whether the path should be a closed curve
    std::shared_ptr<MotionBezierCurve> CurveFromGPS(std::vector<GPScoord>& gps_points,
                                                double vert_offset = 0,
                                                bool closed = 0);

    /// @brief Generate a MotionBezierCurve from gps waypoints specified through a file
    /// Optionally pass in a vertical offset for the points and whether the path should be a closed curve
    std::shared_ptr<MotionBezierCurve> CurveFromGPS(const std::string& filename, double vert_offset = 0, bool closed = 0);

    /// @brief Convert GPS coordinate to 3D cartesian point with an optionally specified height
    /// @param gps the point to convert
    /// @param height optional z/altitude-offset, defaults to 0.5
    MotionVector<> To3DCartesian(const GPScoord& gps, double height = 0.5) const;

  private:
    const std::shared_ptr<vehicle::MotionTerrain> m_terrain;  ///< handle to the terrain attached to this framework

    GPScoord m_origin;    ///< origin associated with this GPS Tool
    double m_lat_origin;  ///< easy access for latitude of the origin
    double m_lon_origin;  ///< easy access for the longitude of the origin
    double m_cos_origin;  ///< cosine of the latitude of the origin that is used for conversions
};

/// @} synmotion_utils

}  // namespace synmotion
}  // namespace motion

#endif
