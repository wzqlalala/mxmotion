#ifndef MOTION_REALTIMESTEP_H
#define MOTION_REALTIMESTEP_H

#include <limits>

#include "motion/core/Timer.h"

namespace motion {

/// Class for a timer which attempts to enforce soft real-time.
class MotionRealtimeStepTimer : public MotionTimer<double> {
  public:
    /// Create the timer (outside the simulation loop, preferably just before beginning the loop)
    MotionRealtimeStepTimer() { start(); }

    /// Call this function INSIDE the simulation loop, just ONCE per loop (preferably as the last call in the loop),
    /// passing it the integration step size used at this step. If the time elapsed over the last step (i.e., from
    /// the last call to Spin) is small than the integration step size, this function will spin in place until real time
    /// catches up with the simulation time, thus providing soft real-time capabilities.
    void Spin(double step) {
        while (GetTimeSecondsIntermediate() < step) {
        }
        reset();
        start();
    }
};

}  // end namespace motion

#endif
