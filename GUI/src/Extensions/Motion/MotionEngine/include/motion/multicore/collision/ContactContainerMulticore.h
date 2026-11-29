#pragma once

#include <list>

#include "motion/physics/ContactContainer.h"
#include "motion/physics/ContactTuple.h"
#include "motion/collision/motion/CollisionData.h"
#include "motion/multicore/ApiMulticore.h"
#include "motion/multicore/DataManager.h"

namespace motion {

/// @addtogroup 多核_collision
/// @{

/// Class representing a container of many contacts, implemented as a linked list of contact tuples.
class MOTION_MULTICORE_API MotionContactContainerMulticore : public MotionContactContainer {
  public:
    typedef MotionContactTuple<MotionContactable_1vars<6>, MotionContactable_1vars<6> > MotionContact_6_6;

    MotionContactContainerMulticore(MotionMulticoreDataManager* dc);
    MotionContactContainerMulticore(const MotionContactContainerMulticore& other);
    virtual ~MotionContactContainerMulticore();

    virtual int GetNcontacts() const override { return data_manager->cd_data->num_rigid_contacts; }

    virtual void RemoveAllContacts() override;
    virtual void BeginAddContact() override;
    virtual void EndAddContact() override;

    /// Specify a callback object to be used each time a contact point is added to the container.
    virtual void RegisterAddContactCallback(std::shared_ptr<AddContactCallback> mcallback) override {
        data_manager->add_contact_callback = mcallback;
    }

    /// 获取 callback object to be used each time a contact point is added to the container.
    virtual std::shared_ptr<AddContactCallback> GetAddContactCallback() override {
        return data_manager->add_contact_callback;
    }

    /// Scan all the contacts and for each contact executes the OnReportContact()
    /// function of the provided callback object.
    /// Note: currently, the contact reaction force and torque are not set (always zero).
    virtual void ReportAllContacts(std::shared_ptr<ReportContactCallback> callback) override;

    /// Compute contact forces on all contactable objects in this container.
    /// Note that this function must be explicitly called by the user at each time where
    /// calls to GetContactableForce or ContactableTorque are made.
    virtual void ComputeContactForces() override;

    /// 返回 resultant contact force acting on the specified contactable object.
    /// Note that ComputeContactForces must be called prior to calling this function
    /// at any time where reporting of contact forces is desired.
    virtual MotionVector<> GetContactableForce(MotionContactable* contactable) override;

    /// 返回 resultant contact torque acting on the specified contactable object.
    /// Note that ComputeContactForces must be called prior to calling this function
    /// at any time where reporting of contact torques is desired.
    virtual MotionVector<> GetContactableTorque(MotionContactable* contactable) override;

    /// 返回 list of contacts between rigid bodies
    const std::list<MotionContact_6_6*>& GetContactList() const { return contactlist_6_6; }

    /// Process the contact between the two specified collision shapes on the two specified bodies
    /// (compute composite material properties and load in global data structure).
    virtual void AddContact(int index, int b1, int s1, int b2, int s2) = 0;

    MotionMulticoreDataManager* data_manager;

  protected:
    int n_added_6_6;
    std::list<MotionContact_6_6*> contactlist_6_6;
    std::list<MotionContact_6_6*>::iterator lastcontact_6_6;

    using MotionContactContainer::AddContact;

    friend class MotionSystemMulticoreNSC;
    friend class MotionSystemMulticoreSMC;
};

/// @} 多核_colision

}  // end namespace motion
