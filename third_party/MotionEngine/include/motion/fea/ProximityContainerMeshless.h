#ifndef MOTION_PROXIMITYCONTAINERMESHLESS_H
#define MOTION_PROXIMITYCONTAINERMESHLESS_H

#include <list>

#include "motion/physics/ProximityContainer.h"

namespace motion {

/// @addtogroup motion_fea
/// @{

/// 类： a proximity pair information in a meshless deformable continumm,
/// made with a cluster of particles - that is, an 'edge' topological connectivity in
/// in a meshless FEA approach, similar to the Smoothed Particle Hydrodynamics.
class MotionApi MotionProximityMeshless {
  public:
    MotionProximityMeshless(collision::MotionCollisionModel* mmodA,  ///< model A
                        collision::MotionCollisionModel* mmodB   ///< model B
                        ) {
        Reset(mmodA, mmodB);
    }

    virtual ~MotionProximityMeshless() {}

    /// Initialize again this constraint.
    virtual void Reset(collision::MotionCollisionModel* mmodA,  ///< model A
                       collision::MotionCollisionModel* mmodB   ///< model B
                       ) {
        assert(mmodA);
        assert(mmodB);

        this->modA = mmodA;
        this->modB = mmodB;
    }

    /// 获取 collision model A, with point P1
    virtual collision::MotionCollisionModel* GetModelA() { return this->modA; }
    /// 获取 collision model B, with point P2
    virtual collision::MotionCollisionModel* GetModelB() { return this->modB; }

  private:
    collision::MotionCollisionModel* modA;  ///< model A
    collision::MotionCollisionModel* modB;  ///< model B
};

/// 类： container of many proximity pairs for a meshless
/// deformable continuum (necessary for inter-particle material forces),
/// as CPU typical linked list of MotionProximityMeshless objects.
/// Such an item must be addd to the physical system if you added
/// an object of class MotionMatterMeshless.

class MotionApi MotionProximityContainerMeshless : public MotionProximityContainer {

  protected:
    std::list<MotionProximityMeshless*> proximitylist;
    std::list<MotionProximityMeshless*>::iterator lastproximity;
    int n_added;

  public:
    MotionProximityContainerMeshless();
    MotionProximityContainerMeshless(const MotionProximityContainerMeshless& other);
    virtual ~MotionProximityContainerMeshless();

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionProximityContainerMeshless* Clone() const override { return new MotionProximityContainerMeshless(*this); }

    /// Tell the number of added contacts
    virtual int GetNproximities() const override { return n_added; }

    /// Remove (delete) all contained contact data.
    virtual void RemoveAllProximities() override;

    /// The collision system will call BeginAddProximities() before adding
    /// all pairs (for example with AddProximity() or similar). Instead of
    /// simply deleting all list of the previous pairs, this optimized implementation
    /// rewinds the link iterator to begin and tries to reuse previous pairs objects
    /// until possible, to avoid too much allocation/deallocation.
    virtual void BeginAddProximities() override;

    /// Add a proximity SPH data between two collision models, if possible.
    virtual void AddProximity(collision::MotionCollisionModel* modA,  ///< get contact model 1
                              collision::MotionCollisionModel* modB   ///< get contact model 2
                              ) override;

    /// The collision system will call BeginAddContact() after adding
    /// all contacts (for example with AddContact() or similar). This optimized version
    /// purges the end of the list of contacts that were not reused (if any).
    virtual void EndAddProximities() override;

    /// Scans all the proximity pairs and, for each pair, executes the OnReportProximity()
    /// function of the provided callback object.
    virtual void ReportAllProximities(ReportProximityCallback* mcallback) override;

    // Perform some SPH per-edge initializations and accumulations of values
    // into the connected pairs of particles (summation into particle's  J, Amoment, m_v, UserForce -viscous only- )
    // Will be called by the MotionMatterMeshless item.
    void AccumulateStep1();

    // Perform some SPH per-edge transfer of forces, given stress tensors in A B nodes
    // Will be called by the MotionMatterMeshless item.
    void AccumulateStep2();

    //
    // SERIALIZATION
    //

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

/// @} motion_fea

}  // end namespace motion

#endif
