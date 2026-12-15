#ifndef MOTION_PROXIMITYCONTAINERSPH_H
#define MOTION_PROXIMITYCONTAINERSPH_H

#include <list>

#include "motion/physics/ProximityContainer.h"

namespace motion {

/// 类： a proximity pair information in a SPH cluster
/// of particles - that is, an 'edge' topological connectivity in
/// in a meshless FEA approach, like the Smoothed Particle Hydrodynamics.

class MotionApi MotionProximitySPH {
  public:
    MotionProximitySPH(collision::MotionCollisionModel* mmodA,  ///< model A
                   collision::MotionCollisionModel* mmodB   ///< model B
                   ) {
        Reset(mmodA, mmodB);
    }

    virtual ~MotionProximitySPH() {}

    /// IReinitialize this constraint.
    virtual void Reset(collision::MotionCollisionModel* mmodA,  ///< model A
                       collision::MotionCollisionModel* mmodB   ///< model B
                       ) {
        assert(mmodA);
        assert(mmodB);

        modA = mmodA;
        modB = mmodB;
    }

    /// Get the 碰撞模型 A, with point P1
    virtual collision::MotionCollisionModel* GetModelA() { return this->modA; }
    /// Get the 碰撞模型 B, with point P2
    virtual collision::MotionCollisionModel* GetModelB() { return this->modB; }

  private:
    collision::MotionCollisionModel* modA;  ///< model A
    collision::MotionCollisionModel* modB;  ///< model B
};

/// 类： container of many proximity pairs for SPH (Smooth
/// Particle Hydrodynamics and similar meshless force computations),
/// as CPU typical linked list of MotionProximitySPH objects.

class MotionApi MotionProximityContainerSPH : public MotionProximityContainer {

  protected:
    std::list<MotionProximitySPH*> proximitylist;
    std::list<MotionProximitySPH*>::iterator lastproximity;
    int n_added;

  public:
    MotionProximityContainerSPH();
    MotionProximityContainerSPH(const MotionProximityContainerSPH& other);
    virtual ~MotionProximityContainerSPH();

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionProximityContainerSPH* Clone() const override { return new MotionProximityContainerSPH(*this); }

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

    /// Add a proximity SPH data between two 碰撞模型s, if possible.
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
    // Will be called by the MotionMatterSPH item.
    void AccumulateStep1();

    // Perform some SPH per-edge transfer of forces, given stress tensors in A B nodes
    // Will be called by the MotionMatterSPH item.
    void AccumulateStep2();

    //
    // SERIALIZATION
    //

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

}  // end namespace motion

#endif
