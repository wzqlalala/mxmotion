#ifndef MOTION_CONTACTCONTAINER_NSC_H
#define MOTION_CONTACTCONTAINER_NSC_H

#include <list>

#include "motion/physics/ContactContainer.h"
#include "motion/physics/ContactNSC.h"
#include "motion/physics/ContactNSCrolling.h"
#include "motion/physics/Contactable.h"

namespace motion {

/// Class representing a container of many non-smooth contacts.
/// Implemented using linked lists of MotionContactNSC objects (that is, contacts between two MotionContactable objects, with 3
/// reactions). It might also contain MotionContactNSCrolling objects (extended versions of MotionContactNSC, with 6 reactions,
/// that account also for rolling and spinning resistance), but also for '6dof vs 6dof' contactables.
class MotionApi MotionContactContainerNSC : public MotionContactContainer {
  public:
    typedef MotionContactNSC<MotionContactable_1vars<6>, MotionContactable_1vars<6> > MotionContactNSC_6_6;
    typedef MotionContactNSC<MotionContactable_1vars<6>, MotionContactable_1vars<3> > MotionContactNSC_6_3;
    typedef MotionContactNSC<MotionContactable_1vars<3>, MotionContactable_1vars<3> > MotionContactNSC_3_3;
    typedef MotionContactNSC<MotionContactable_3vars<3, 3, 3>, MotionContactable_1vars<3> > MotionContactNSC_333_3;
    typedef MotionContactNSC<MotionContactable_3vars<3, 3, 3>, MotionContactable_1vars<6> > MotionContactNSC_333_6;
    typedef MotionContactNSC<MotionContactable_3vars<3, 3, 3>, MotionContactable_3vars<3, 3, 3> > MotionContactNSC_333_333;
    typedef MotionContactNSC<MotionContactable_3vars<6, 6, 6>, MotionContactable_1vars<3> > MotionContactNSC_666_3;
    typedef MotionContactNSC<MotionContactable_3vars<6, 6, 6>, MotionContactable_1vars<6> > MotionContactNSC_666_6;
    typedef MotionContactNSC<MotionContactable_3vars<6, 6, 6>, MotionContactable_3vars<3, 3, 3> > MotionContactNSC_666_333;
    typedef MotionContactNSC<MotionContactable_3vars<6, 6, 6>, MotionContactable_3vars<6, 6, 6> > MotionContactNSC_666_666;

    typedef MotionContactNSCrolling<MotionContactable_1vars<6>, MotionContactable_1vars<6> > MotionContactNSCrolling_6_6;

  protected:
    std::list<MotionContactNSC_6_6*> contactlist_6_6;
    std::list<MotionContactNSC_6_3*> contactlist_6_3;
    std::list<MotionContactNSC_3_3*> contactlist_3_3;
    std::list<MotionContactNSC_333_3*> contactlist_333_3;
    std::list<MotionContactNSC_333_6*> contactlist_333_6;
    std::list<MotionContactNSC_333_333*> contactlist_333_333;
    std::list<MotionContactNSC_666_3*> contactlist_666_3;
    std::list<MotionContactNSC_666_6*> contactlist_666_6;
    std::list<MotionContactNSC_666_333*> contactlist_666_333;
    std::list<MotionContactNSC_666_666*> contactlist_666_666;

    std::list<MotionContactNSCrolling_6_6*> contactlist_6_6_rolling;

    int n_added_6_6;
    int n_added_6_3;
    int n_added_3_3;
    int n_added_333_3;
    int n_added_333_6;
    int n_added_333_333;
    int n_added_666_3;
    int n_added_666_6;
    int n_added_666_333;
    int n_added_666_666;
    int n_added_6_6_rolling;

    std::list<MotionContactNSC_6_6*>::iterator lastcontact_6_6;
    std::list<MotionContactNSC_6_3*>::iterator lastcontact_6_3;
    std::list<MotionContactNSC_3_3*>::iterator lastcontact_3_3;
    std::list<MotionContactNSC_333_3*>::iterator lastcontact_333_3;
    std::list<MotionContactNSC_333_6*>::iterator lastcontact_333_6;
    std::list<MotionContactNSC_333_333*>::iterator lastcontact_333_333;
    std::list<MotionContactNSC_666_3*>::iterator lastcontact_666_3;
    std::list<MotionContactNSC_666_6*>::iterator lastcontact_666_6;
    std::list<MotionContactNSC_666_333*>::iterator lastcontact_666_333;
    std::list<MotionContactNSC_666_666*>::iterator lastcontact_666_666;

    std::list<MotionContactNSCrolling_6_6*>::iterator lastcontact_6_6_rolling;

    std::unordered_map<MotionContactable*, ForceTorque> contact_forces;

  public:
    MotionContactContainerNSC();
    MotionContactContainerNSC(const MotionContactContainerNSC& other);
    virtual ~MotionContactContainerNSC();

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionContactContainerNSC* Clone() const override { return new MotionContactContainerNSC(*this); }

    /// Report the number of added contacts.
    virtual int GetNcontacts() const override {
        return n_added_3_3 + n_added_6_3 + n_added_6_6 + n_added_333_3 + n_added_333_6 + n_added_333_333 +
               n_added_666_3 + n_added_666_6 + n_added_666_333 + n_added_666_666 + n_added_6_6_rolling;
    }

    /// Remove (delete) all contained contact data.
    virtual void RemoveAllContacts() override;

    /// The collision system will call BeginAddContact() before adding all contacts (for example with AddContact() or
    /// similar). Instead of simply deleting all list of the previous contacts, this optimized implementation rewinds
    /// the link iterator to begin and tries to reuse previous contact objects until possible, to avoid too much
    /// allocation/deallocation.
    virtual void BeginAddContact() override;

    /// 添加 contact between two collision shapes, storing it into this container.
    /// A compositecontact material is created from the two given materials.
    /// In this case, the collision info object may have null pointers to collision shapes.
    virtual void AddContact(const collision::MotionCollisionInfo& cinfo,
                            std::shared_ptr<MotionMaterialSurface> mat1,
                            std::shared_ptr<MotionMaterialSurface> mat2) override;

    /// 添加 contact between two collision shapes, storing it into this container.
    /// The collision info object is assumed to contain valid pointers to the two colliding shapes.
    /// A composite contact material is created from their material properties.
    virtual void AddContact(const collision::MotionCollisionInfo& cinfo) override;

    /// The collision system will call BeginAddContact() after adding all contacts (for example with AddContact() or
    /// similar). This optimized version purges the end of the list of contacts that were not reused (if any).
    virtual void EndAddContact() override;

    /// Scan all the contacts and for each contact executes the OnReportContact() function of the provided callback
    /// object.
    virtual void ReportAllContacts(std::shared_ptr<ReportContactCallback> callback) override;

    /// 类： be used as a NSC-specific callback interface for some user defined action to be taken
    /// for each contact (already added to the container, maybe with already computed forces).
    /// It can be used to report or post-process contacts. 
    /// It also tells the offset of the contact (first component, normal) in the vector of lagrangian multipliers,
    /// if this info is not needed, you can just use MotionContactContainer::ReportContactCallback
    class MotionApi ReportContactCallbackNSC {
      public:
        virtual ~ReportContactCallbackNSC() {}

        /// Callback used to report contact points already added to the container.
        /// If it returns false, the contact scanning will be stopped.
        virtual bool OnReportContact(
            const MotionVector<>& pA,             ///< contact pA
            const MotionVector<>& pB,             ///< contact pB
            const MotionMatrix33<>& plane_coord,  ///< contact plane coordsystem (A column 'X' is contact normal)
            const double& distance,           ///< contact distance
            const double& eff_radius,         ///< effective radius of curvature at contact
            const MotionVector<>& react_forces,   ///< react.forces (if already computed). In coordsystem 'plane_coord'
            const MotionVector<>& react_torques,  ///< react.torques, if rolling friction (if already computed).
            MotionContactable* contactobjA,  ///< model A (note: some containers may not support it and could be nullptr)
            MotionContactable* contactobjB,  ///< model B (note: some containers may not support it and could be nullptr)
            const int offset  ///< offset of the first constraint (the normal component) in the vector of lagrangian multipliers, if already book-keeped
            ) = 0;
    };

    /// Scan all the NSC contacts and for each contact executes the OnReportContact() function of the provided callback
    /// object.
    virtual void ReportAllContactsNSC(std::shared_ptr<ReportContactCallbackNSC> callback);

    /// Report the number of scalar unilateral constraints.
    /// Note: friction constraints aren't exactly unilaterals, but they are still counted.
    virtual int GetDOC_d() override {
        return 3 * (n_added_3_3 + n_added_6_3 + n_added_6_6 + n_added_333_3 + n_added_333_6 + n_added_333_333 +
                    n_added_666_3 + n_added_666_6 + n_added_666_333 + n_added_666_666) +
               6 * (n_added_6_6_rolling);
    }

    /// Update state of this 接触容器: compute jacobians, violations, etc.
    /// and store results in inner structures of contacts.
    virtual void Update(double mtime, bool update_assets = true) override;

    /// Compute 接触力s on all contactable objects in this container.
    /// This function caches 接触力s in a map.
    virtual void ComputeContactForces() override;

    /// 返回 resultant 接触力 acting on the specified contactable object.
    virtual MotionVector<> GetContactableForce(MotionContactable* contactable) override;

    /// 返回 resultant contact torque acting on the specified contactable object.
    virtual MotionVector<> GetContactableTorque(MotionContactable* contactable) override;

    //
    // STATE FUNCTIONS
    //

    virtual void IntStateGatherReactions(const unsigned int off_L, MotionVectorDynamic<>& L) override;
    virtual void IntStateScatterReactions(const unsigned int off_L, const MotionVectorDynamic<>& L) override;
    virtual void IntLoadResidual_CqL(const unsigned int off_L,
                                     MotionVectorDynamic<>& R,
                                     const MotionVectorDynamic<>& L,
                                     const double c) override;
    virtual void IntLoadConstraint_C(const unsigned int off,
                                     MotionVectorDynamic<>& Qc,
                                     const double c,
                                     bool do_clamp,
                                     double recovery_clamp) override;
    virtual void IntToDescriptor(const unsigned int off_v,
                                 const MotionStateDelta& v,
                                 const MotionVectorDynamic<>& R,
                                 const unsigned int off_L,
                                 const MotionVectorDynamic<>& L,
                                 const MotionVectorDynamic<>& Qc) override;
    virtual void IntFromDescriptor(const unsigned int off_v,
                                   MotionStateDelta& v,
                                   const unsigned int off_L,
                                   MotionVectorDynamic<>& L) override;

    //
    // SOLVER INTERFACE
    //

    virtual void InjectConstraints(MotionSystemDescriptor& mdescriptor) override;
    virtual void ConstraintsBiReset() override;
    virtual void ConstraintsBiLoad_C(double factor = 1, double recovery_clamp = 0.1, bool do_clamp = false) override;
    virtual void ConstraintsLoadJacobians() override;
    virtual void ConstraintsFetch_react(double factor = 1) override;

    //
    // SERIALIZATION
    //

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  private:
    void InsertContact(const collision::MotionCollisionInfo& cinfo, const MotionMaterialCompositeNSC& cmat);
};

MOTION_CLASS_VERSION(MotionContactContainerNSC, 0)

}  // end namespace motion

#endif
