#ifndef MOTION_COSIM_VEHICLE_NODE_H
#define MOTION_COSIM_VEHICLE_NODE_H

#include "mpi.h"

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/Driver.h"
#include "motion/vehicle/Powertrain.h"
#include "motion/vehicle/wheeled_vehicle/WheeledVehicle.h"
#include "motion/vehicle/wheeled_vehicle/cosim/CosimNode.h"

namespace motion {
namespace vehicle {

class MOTION_VEHICLE_API MotionCosimVehicleNode : public MotionCosimNode {
  public:
    MotionCosimVehicleNode(int rank, MotionWheeledVehicle* vehicle, MotionPowertrain* powertrain, MotionDriver* driver);
    int GetNumberAxles() const { return m_vehicle->GetNumberAxles(); }

    virtual void SetStepsize(double stepsize) override;
    void Initialize(const MotionCoordsys<>& chassisPos);
    void Synchronize(double time);
    void Advance(double step);

  private:
    MotionWheeledVehicle* m_vehicle;
    MotionPowertrain* m_powertrain;
    MotionDriver* m_driver;

    int m_num_wheels;
    TireForces m_tire_forces;
};

}  // end namespace vehicle
}  // end namespace motion

#endif
