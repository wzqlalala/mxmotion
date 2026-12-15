#ifndef MOTION_COSIM_TIRE_NODE_H
#define MOTION_COSIM_TIRE_NODE_H

#include "mpi.h"

#include "motion/physics/System.h"
#include "motion/fea/LoadContactSurfaceMesh.h"
#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/wheeled_vehicle/cosim/CosimNode.h"
#include "motion/vehicle/wheeled_vehicle/tire/DeformableTire.h"

namespace motion {
namespace vehicle {

class MOTION_VEHICLE_API MotionCosimTireNode : public MotionCosimNode {
  public:
    MotionCosimTireNode(int rank, MotionSystem* system, MotionDeformableTire* tire, WheelID id);

    void Initialize();
    void Synchronize(double time);
    void Advance(double step);

  private:
    MotionDeformableTire* m_tire;
    WheelID m_id;
    std::shared_ptr<MotionBody> m_wheel;
    std::shared_ptr<MotionTerrain> m_terrain;

    std::shared_ptr<fea::MotionLoadContactSurfaceMesh> m_contact_load;
};

}  // end namespace vehicle
}  // end namespace motion

#endif
