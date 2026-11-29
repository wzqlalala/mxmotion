#ifndef MOTION_COSIM_MANAGER_H
#define MOTION_COSIM_MANAGER_H

#include <vector>
#include "mpi.h"

#include "motion/vehicle/ApiVehicle.h"
#include "motion/vehicle/SubsysDefs.h"
#include "motion/vehicle/wheeled_vehicle/cosim/CosimVehicleNode.h"
#include "motion/vehicle/wheeled_vehicle/cosim/CosimTireNode.h"
#include "motion/vehicle/wheeled_vehicle/cosim/CosimTerrainNode.h"

namespace motion {
namespace vehicle {

#define VEHICLE_NODE_RANK 0
#define TERRAIN_NODE_RANK 1
#define TIRE_NODE_RANK(i) (i+2)

class MOTION_VEHICLE_API MotionCosimManager {
  public:
    MotionCosimManager(int num_tires);
    virtual ~MotionCosimManager();

    // Functions invoked only on a VEHICLE node

    virtual void SetAsVehicleNode() {}
    virtual MotionWheeledVehicle* GetVehicle() = 0;
    virtual MotionPowertrain* GetPowertrain() = 0;
    virtual MotionDriver* GetDriver() = 0;
    virtual double GetVehicleStepsize() = 0;
    virtual const MotionCoordsys<>& GetVehicleInitialPosition() = 0;
    virtual void OnAdvanceVehicle() {}

    // Functions invoked only on a TERRAIN node

    virtual void SetAsTerrainNode() {}
    virtual MotionSystem* GetChronoSystemTerrain() = 0;
    virtual MotionTerrain* GetTerrain() = 0;
    virtual double GetTerrainStepsize() = 0;
    virtual void OnReceiveTireInfo(int which, unsigned int num_vert, unsigned int num_tri) = 0;
    virtual void OnReceiveTireData(int which,
                                   const std::vector<MotionVector<>>& vert_pos,
                                   const std::vector<MotionVector<>>& vert_vel,
                                   const std::vector<MotionVector<int>>& triangles) = 0;
    virtual void OnSendTireForces(int which, std::vector<MotionVector<>>& vert_forces, std::vector<int> vert_indeces) = 0;
    virtual void OnAdvanceTerrain() {}

    // Functions invoked only on a TIRE node

    virtual void SetAsTireNode(WheelID which) {}
    virtual MotionSystem* GetChronoSystemTire(WheelID which) = 0;
    virtual MotionDeformableTire* GetTire(WheelID which) = 0;
    virtual double GetTireStepsize(WheelID which) = 0;
    virtual void OnAdvanceTire(WheelID id) {}

    void SetVerbose(bool val) { m_verbose = val; }

    bool Initialize();
    void Abort();

    void Synchronize(double time);
    void Advance(double step);

  private:
    int m_rank;
    int m_num_tires;
    bool m_verbose;

    MotionCosimVehicleNode* m_vehicle_node;
    MotionCosimTerrainNode* m_terrain_node;
    MotionCosimTireNode* m_tire_node;
};

}  // end namespace vehicle
}  // end namespace motion

#endif
