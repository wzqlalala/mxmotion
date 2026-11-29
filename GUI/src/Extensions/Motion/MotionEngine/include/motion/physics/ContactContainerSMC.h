#ifndef MOTION_CONTACTCONTAINER_SMC_H
#define MOTION_CONTACTCONTAINER_SMC_H

#include <algorithm>
#include <cmath>
#include <list>

#include "motion/physics/ContactContainer.h"
#include "motion/physics/ContactSMC.h"
#include "motion/physics/Contactable.h"

namespace motion {

/// Class representing a container of many smooth (penalty) contacts.
/// Implemented using linked lists of MotionContactSMC objects (that is, contacts between two MotionContactable objects).
class MotionApi MotionContactContainerSMC : public MotionContactContainer {
  public:
    typedef MotionContactSMC<MotionContactable_1vars<3>, MotionContactable_1vars<3> > MotionContactSMC_3_3;
    typedef MotionContactSMC<MotionContactable_1vars<6>, MotionContactable_1vars<3> > MotionContactSMC_6_3;
    typedef MotionContactSMC<MotionContactable_1vars<6>, MotionContactable_1vars<6> > MotionContactSMC_6_6;
    typedef MotionContactSMC<MotionContactable_3vars<3, 3, 3>, MotionContactable_1vars<3> > MotionContactSMC_333_3;
    typedef MotionContactSMC<MotionContactable_3vars<3, 3, 3>, MotionContactable_1vars<6> > MotionContactSMC_333_6;
    typedef MotionContactSMC<MotionContactable_3vars<3, 3, 3>, MotionContactable_3vars<3, 3, 3> > MotionContactSMC_333_333;
    typedef MotionContactSMC<MotionContactable_3vars<6, 6, 6>, MotionContactable_1vars<3> > MotionContactSMC_666_3;
    typedef MotionContactSMC<MotionContactable_3vars<6, 6, 6>, MotionContactable_1vars<6> > MotionContactSMC_666_6;
    typedef MotionContactSMC<MotionContactable_3vars<6, 6, 6>, MotionContactable_3vars<3, 3, 3> > MotionContactSMC_666_333;
    typedef MotionContactSMC<MotionContactable_3vars<6, 6, 6>, MotionContactable_3vars<6, 6, 6> > MotionContactSMC_666_666;

  protected:
    std::list<MotionContactSMC_3_3*> contactlist_3_3;
    std::list<MotionContactSMC_6_3*> contactlist_6_3;
    std::list<MotionContactSMC_6_6*> contactlist_6_6;
    std::list<MotionContactSMC_333_3*> contactlist_333_3;
    std::list<MotionContactSMC_333_6*> contactlist_333_6;
    std::list<MotionContactSMC_333_333*> contactlist_333_333;
    std::list<MotionContactSMC_666_3*> contactlist_666_3;
    std::list<MotionContactSMC_666_6*> contactlist_666_6;
    std::list<MotionContactSMC_666_333*> contactlist_666_333;
    std::list<MotionContactSMC_666_666*> contactlist_666_666;

    int n_added_3_3;
    int n_added_6_3;
    int n_added_6_6;
    int n_added_333_3;
    int n_added_333_6;
    int n_added_333_333;
    int n_added_666_3;
    int n_added_666_6;
    int n_added_666_333;
    int n_added_666_666;

    std::list<MotionContactSMC_3_3*>::iterator lastcontact_3_3;
    std::list<MotionContactSMC_6_3*>::iterator lastcontact_6_3;
    std::list<MotionContactSMC_6_6*>::iterator lastcontact_6_6;
    std::list<MotionContactSMC_333_3*>::iterator lastcontact_333_3;
    std::list<MotionContactSMC_333_6*>::iterator lastcontact_333_6;
    std::list<MotionContactSMC_333_333*>::iterator lastcontact_333_333;
    std::list<MotionContactSMC_666_3*>::iterator lastcontact_666_3;
    std::list<MotionContactSMC_666_6*>::iterator lastcontact_666_6;
    std::list<MotionContactSMC_666_333*>::iterator lastcontact_666_333;
    std::list<MotionContactSMC_666_666*>::iterator lastcontact_666_666;

    std::unordered_map<MotionContactable*, ForceTorque> contact_forces;

  public:
    MotionContactContainerSMC();
    MotionContactContainerSMC(const MotionContactContainerSMC& other);
    virtual ~MotionContactContainerSMC();

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionContactContainerSMC* Clone() const override { return new MotionContactContainerSMC(*this); }

    /// Report the number of added contacts.
    virtual int GetNcontacts() const override {
        return n_added_3_3 + n_added_6_3 + n_added_6_6 + n_added_333_3 + n_added_333_6 + n_added_333_333 +
               n_added_666_3 + n_added_666_6 + n_added_666_333 + n_added_666_666;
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

    /// Refresh opt-in rigid stiff-contact forces and tangents at the current
    /// prediction, retaining this step's collision manifold.
    virtual void Update(double mtime, bool update_assets = true) override;

    /// Compute 接触力s on all contactable objects in this container.
    /// This function caches 接触力s in a map.
    virtual void ComputeContactForces() override;

    /// 返回 resultant 接触力 acting on the specified contactable object.
    virtual MotionVector<> GetContactableForce(MotionContactable* contactable) override;

    /// 返回 resultant contact torque acting on the specified contactable object.
    virtual MotionVector<> GetContactableTorque(MotionContactable* contactable) override;

    // STATE FUNCTIONS

    virtual void IntLoadResidual_F(const unsigned int off, MotionVectorDynamic<>& R, const double c) override;
    virtual void KRMmatricesLoad(double Kfactor, double Rfactor, double Mfactor) override;
    virtual void InjectKRMmatrices(MotionSystemDescriptor& mdescriptor) override;

    // SOLVER INTERFACE

    virtual void ConstraintsFbLoadForces(double factor) override;

    // SERIALIZATION

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  private:
    void InsertContact(const collision::MotionCollisionInfo& cinfo, const MotionMaterialCompositeSMC& cmat);
};

MOTION_CLASS_VERSION(MotionContactContainerSMC, 0)

}  // end namespace motion

#endif
