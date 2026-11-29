#ifndef MOTION_COSIM_NODE_H
#define MOTION_COSIM_NODE_H

#include "mpi.h"

#include "motion/vehicle/ApiVehicle.h"
#include "motion/physics/System.h"

namespace motion {
namespace vehicle {

class MOTION_VEHICLE_API MotionCosimNode {
  public:
    MotionCosimNode(int rank, MotionSystem* system) : m_rank(rank), m_system(system), m_verbose(false) {}

    virtual void SetStepsize(double stepsize) { m_stepsize = stepsize; }
    double GetStepsize() const { return m_stepsize; }

    void SetVerbose(bool val) { m_verbose = val; }

  protected:
    int m_rank;
    MotionSystem* m_system;
    double m_stepsize;
    bool m_verbose;
};

}  // end namespace vehicle
}  // end namespace motion

#endif
