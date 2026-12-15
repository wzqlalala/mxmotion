#ifndef MOTION_COSIM_TERRAIN_NODE_H
#define MOTION_COSIM_TERRAIN_NODE_H

#include <vector>
#include "mpi.h"

#include "motion/physics/System.h"
#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/Terrain.h"
#include "motion/vehicle/wheeled_vehicle/cosim/CosimNode.h"

namespace motion {
namespace vehicle {

class MotionCosimManager;

class MOTION_VEHICLE_API MotionCosimTerrainNode : public MotionCosimNode {
  public:
    MotionCosimTerrainNode(int rank, MotionSystem* system, MotionTerrain* terrain, int num_tires);

    void Initialize();
    void Synchronize(double time);
    void Advance(double step);

  private:
    MotionCosimManager* m_manager;                  // back-pointer to the cosimulation manager
    MotionTerrain* m_terrain;                       // underlying terrain object
    int m_num_tires;                            // number of tires
    std::vector<unsigned int> m_num_vertices;   // number of contact vertices received from each tire
    std::vector<unsigned int> m_num_triangles;  // number of contact triangles received from each tire

    friend class MotionCosimManager;
};

}  // end namespace vehicle
}  // end namespace motion

#endif
