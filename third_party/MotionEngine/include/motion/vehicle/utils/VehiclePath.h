#ifndef MOTION_VEHICLE_PATH_H
#define MOTION_VEHICLE_PATH_H

#include "motion/vehicle/ApiVehicle.h"
#include "motion/core/BezierCurve.h"

namespace motion {
namespace vehicle {

/// Straight line path between the two specified end points.
/// Intermediate points can be optionally included.
MOTION_VEHICLE_API std::shared_ptr<MotionBezierCurve> StraightLinePath(
    const MotionVector<>& start,           ///< start point
    const MotionVector<> end,              ///< end point
    unsigned int num_intermediate = 0  ///< number of intermediate points
    );

/// Circular path with an initial straight-line run in the X direction.
/// The generated curve loops around the circle for a specified number of times.
/// 
/// <pre>
/// Example: left circle path
/// 
///                     __<__         Y
///                   /       \       ^
///                  /         \      |
///                 |     o     |     +---> X
///                  \         /
///  ________>________\ __>__ /
///         run
/// </pre>
MOTION_VEHICLE_API std::shared_ptr<MotionBezierCurve> CirclePath(
    const MotionVector<>& start,  ///< start point
    double radius,            ///< circle radius
    double run,               ///< length of initial straight line
    bool left_turn = true,    ///< left turn (true), right turn (false)
    int num_turns = 1         ///< number of turns around circle
    );

/// Double lane change path with initial and final runs in the X direction.
///
/// <pre>
/// Example: left double lane change path
///
///                                          Y
///                                          ^
///                   ______>______          |
///                  /             \         +---> X
///                /                 \       | 
/// _____>______ /                     \ ______>_______
///     run       ramp   length    ramp      run
/// </pre>
MOTION_VEHICLE_API std::shared_ptr<MotionBezierCurve> DoubleLaneChangePath(
    const MotionVector<>& start,  ///< start point
    double ramp,              ///< length of ramp sections
    double width,             ///< lane separation
    double length,            ///< distance in lane
    double run,               ///< length of initial and final straight lines
    bool left_turn = true     ///< left turn (true), right turn (false)
    );

}  // end namespace vehicle
}  // end namespace motion

#endif
