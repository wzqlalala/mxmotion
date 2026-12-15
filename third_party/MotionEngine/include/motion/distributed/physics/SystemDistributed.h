#pragma once

#include <mpi.h>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>

#include "motion/physics/Body.h"

#include "motion/distributed/ApiDistributed.h"
#include "motion/distributed/DistributedDataManager.h"
#include "motion/distributed/comm/CommDistributed.h"
#include "motion/distributed/TypesDistributed.h"
#include "motion/distributed/physics/DomainDistributed.h"

#include "motion/multicore/DataManager.h"
#include "motion/multicore/physics/SystemMulticore.h"

namespace motion {

class MotionDomainDistributed;
class MotionCommDistributed;
class MotionDataManagerDistr;

/// @addtogroup distributed_physics
/// @{

/// This is the main user interface for Motion::Distributed
/// Add bodies and set all settings through the system.
/// The simulation runs on all ranks given in the world parameter.
class MOTION_DISTR_API MotionSystemDistributed : public MotionSystemMulticoreSMC {
  public:
    /// Construct a distributed Motion system using the specified MPI communicator.
    MotionSystemDistributed(MPI_Comm communicator, double ghostlayer, unsigned int maxobjects);
    virtual ~MotionSystemDistributed();

    /// 返回 system's MPI intra-communicator.
    MPI_Comm GetCommunicator() const { return world; }

    /// 返回 size of the group associated with the system's intra-communicator.
    int GetCommSize() const { return num_ranks; }

    /// 返回 rank of the calling process in the system's intra-communicator.
    int GetCommRank() const { return my_rank; }

    /// 设置 calling process as 'master' in the intra-communicator used by this system.
    /// For efficiency, certain functions report information only on this single rank.  This saves
    /// a potentially unnecessary scatter operation (if needed, such an operation should be performed
    /// in user code).  By default this is rank 0 in the system's intra-communicator.
    void SetMaster() { master_rank = my_rank; }
 
    /// 返回 rank (in the system's intra-communicator) of the process marked as 'master'.
    /// Certain functions return information only on this process.
    int GetMasterRank() const { return master_rank; }

    /// Return true if the calling process is the one marked as 'master'.
    bool OnMaster() const { return my_rank == master_rank; }

    /// 设置 distance into the neighboring sub-domain that is considered shared.
    void SetGhostLayer(double ghostlayer) { ghost_layer = ghostlayer; }

    /// 返回 distance into the neighboring sub-domain that is considered shared.
    double GetGhostLayer() const { return ghost_layer; }

    /// 返回 current global number of bodies in the system.
    unsigned int GetNumBodiesGlobal() const { return num_bodies_global; }

    /// Return true if pos is within this rank's sub-domain.
    bool InSub(const MotionVector<double>& pos) const;

    /// Create a new body, consistent with the contact method and collision model used by this system.
    /// The returned body is not added to the system.
    virtual MotionBody* NewBody() override;

    /// Create a new body with non-centroidal reference frame, consistent with the contact method and
    /// collision model used by this system.  The returned body is not added to the system.
    virtual MotionBodyAuxRef* NewBodyAuxRef() override;

    /// Add a body to the system. 
    /// This function should be called *on all ranks*.
    /// AddBody classifies the body and decides whether or not to keep it on each rank.
    virtual void AddBody(std::shared_ptr<MotionBody> newbody) override;

    /// Add a body to the system on all ranks, regardless of its location.
    /// This body should not have associated collision geometry.
    /// NOTE: A body crossing multiple sub-domains will not be correctly advanced.
    void AddBodyAllRanks(std::shared_ptr<MotionBody> body);

    /// Remove a body from the simulation based on the ID of the body (not based on
    /// object comparison between MotionBodys). Should be called on all ranks to ensure
    /// that the correct body is found and removed where it exists.
    virtual void RemoveBody(std::shared_ptr<MotionBody> body) override;

    /// Wraps the super-class Integrate_Y call and introduces a call that carries
    /// out all inter-rank communication.
    virtual bool Integrate_Y() override;

    /// Wraps super-class UpdateRigidBodies and adds a gid update.
    virtual void UpdateRigidBodies() override;

    /// Internal call for removing deactivating a body.
    /// Should not be called by the user.
    void RemoveBodyExchange(int index);

    /// 返回 MotionDomainDistributed object associated with the system.
    MotionDomainDistributed* GetDomain() const { return domain; }

    /// 返回 MotionCommDistributed object associated with the system.
    MotionCommDistributed* GetComm() const { return comm; }

    /// Prints msg to the user and ends execution with an MPI abort.
    void ErrorAbort(std::string msg);

    /// Prints out all valid body data. Should only be used for debugging.
    void PrintBodyStatus();

    /// Prints out all valid shape data. Should only be used for debugging.
    void PrintShapeData();

    /// Prints measures for computing efficiency.
    void PrintEfficiency();

    /// Central data storages for motion/distributed. Adds scaffolding data
    /// around MotionDataManager used by Motion::Multicore in order to maintain
    /// a consistent and correct view of all valid data.
    MotionDistributedDataManager* ddm;

    /// Name of the node being run on.
    char node_name[50];

    /// Debugging function
    double GetLowestZ(uint* gid);

    /// 返回 highest z coordinate in the system
    double GetHighestZ();

    /// Checks for consistency in IDs in the system. Should only be used
    /// for debugging.
    void CheckIds();

    /// Removes all bodies below the given height - initial implementation of a
    /// deactivating boundary condition.
    int RemoveBodiesBelow(double z);

    /// Checks structures added by motion/distributed. Prints ERROR messages at
    /// inconsistencies.
    void SanityCheck();

    /// Stores all data needed to fully update the state of a body
    typedef struct BodyState {
        MotionVector<> pos;
        MotionQuaternion<> rot;
        MotionVector<> pos_dt;
        MotionQuaternion<> rot_dt;
    } BodyState;

    /// Updates the states of all bodies listed in the gids parameter
    /// Must be called on all system ranks and inputs must be complete and
    /// valid on each rank.
    /// NOTE: The change in position should be small in comparison to the ghost
    /// layer of this system.
    /// NOTE: The new states will reach the data_manager at the beginning of the
    /// next time step.
    void SetBodyStates(const std::vector<uint>& gids, const std::vector<BodyState>& states);
    void SetBodyState(uint gid, const BodyState& state);

    /// Updates each sphere shape associated with bodies with global ids gids.
    /// shape_idx identifies the index of the shape within its body's collisionsystem model.
    /// Must be called on all system ranks and inputs must be complete and
    /// valid on each rank.
    void SetSphereShapes(const std::vector<uint>& gids,
                         const std::vector<int>& shape_idx,
                         const std::vector<double>& radii);
    void SetSphereShape(uint gid, int shape_idx, double radius);

    /// Structure of vertex data for a triangle in the bodies existing local frame
    typedef struct TriData {
        MotionVector<double> v1;
        MotionVector<double> v2;
        MotionVector<double> v3;
    } TriData;

    /// Updates triangle shapes associated with bodies identified by gids.
    /// shape_idx identifies the index of the shape within its body's collisionsystem model.
    /// Must be called on all system ranks and inputs must be complete and
    /// valid on each rank.
    void SetTriangleShapes(const std::vector<uint>& gids,
                           const std::vector<int>& shape_idx,
                           const std::vector<TriData>& new_shapes);
    void SetTriangleShape(uint gid, int shape_idx, const TriData& new_shape);

    /// Get contact forces experienced by any of the bodies specified through their global IDs.
    /// Must be called on all system ranks; return value valid only on 'master' rank.
    /// 返回一个 vector of pairs of global IDs and corresponding contact forces.
    std::vector<std::pair<uint, MotionVector<>>> GetBodyContactForces(const std::vector<uint>& gids) const;

    /// 获取 contact force experienced by the body with given global ID.
    /// Must be called on all system ranks; return value valid only on 'master' rank.
    virtual real3 GetBodyContactForce(uint gid) const override;

  protected:
    /// Number of MPI ranks
    int num_ranks;

    /// MPI rank
    int my_rank;

    /// Master MPI rank
    int master_rank;

    /// Length into the neighboring sub-domain which is considered shared.
    double ghost_layer;

    /// Number of bodies in the whole global simulation. Important for maintaining
    /// unique global IDs
    unsigned int num_bodies_global;

    /// Communicator of MPI ranks for the simulation
    MPI_Comm world;

    /// 类： domain decomposition
    MotionDomainDistributed* domain;

    /// 类： MPI communication
    MotionCommDistributed* comm;

    /// Internal function for adding a body from communication. Should not be
    /// called by the user.
    void AddBodyExchange(std::shared_ptr<MotionBody> newbody, distributed::COMM_STATUS status);

    /// Type for internally sending contact forces
    MPI_Datatype InternalForceType;

    friend class MotionCommDistributed;
    friend class MotionDomainDistributed;
};
/// @} distributed_physics

} /* namespace motion */
