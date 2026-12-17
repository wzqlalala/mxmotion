#ifndef MOTION_CONTACT_CONTAINER_H
#define MOTION_CONTACT_CONTAINER_H

#include <list>
#include <map>
#include <unordered_map>
#include <utility>

#include "motion/collision/CollisionInfo.h"
#include "motion/physics/Body.h"
#include "motion/physics/Contactable.h"
#include "motion/physics/MaterialSurface.h"

namespace motion {

/// Class representing a container of many contacts.
class MotionApi MotionContactContainer : public MotionPhysicsItem {
  public:
    MotionContactContainer() : add_contact_callback(nullptr), report_contact_callback(nullptr) {}
    MotionContactContainer(const MotionContactContainer& other);
    virtual ~MotionContactContainer() {}

    /// 获取 number of added contacts.
    virtual int GetNcontacts() const = 0;

    /// Remove (delete) all contained contact data.
    virtual void RemoveAllContacts() = 0;

    /// The collision system will call BeginAddContact() before adding all contacts (for example with AddContact() or
    /// similar). By default it deletes all previous contacts. More efficient implementations might reuse contacts if
    /// possible.
    virtual void BeginAddContact() { RemoveAllContacts(); }

    /// 添加 contact between two collision shapes, storing it into this container.
    /// A compositecontact material is created from the two given materials.
    /// In this case, the collision info object may have null pointers to collision shapes.
    virtual void AddContact(const collision::MotionCollisionInfo& cinfo,
                            std::shared_ptr<MotionMaterialSurface> mat1,
                            std::shared_ptr<MotionMaterialSurface> mat2) = 0;

    /// 添加 contact between two collision shapes, storing it into this container.
    /// The collision info object is assumed to contain valid pointers to the two colliding shapes.
    /// A composite contact material is created from their material properties.
    virtual void AddContact(const collision::MotionCollisionInfo& cinfo) = 0;

    /// The collision system will call EndAddContact() after adding all contacts (for example with AddContact() or
    /// similar).
    virtual void EndAddContact() {}

    /// 类： be used as a callback interface for some user defined action to be taken
    /// each time a contact is added to the container.
    /// It can be used to modify the composite material properties for the contact pair.
    class MotionApi AddContactCallback {
      public:
        virtual ~AddContactCallback() {}

        /// Callback used to process contact points being added to the container.
        /// A derived user-provided callback class must implement this. The provided
        /// composite material should be downcast to the appropriate type.
        virtual void OnAddContact(
            const collision::MotionCollisionInfo& contactinfo,  ///< information about the collision pair
            MotionMaterialComposite* const material             ///< composite material can be modified
            ) = 0;
    };

    /// Specify a callback object to be used each time a contact point is added to the container.
    /// Note that derived classes may not support this. If supported, the OnAddContact() method
    /// of the provided callback object will be called for each contact pair to allow modifying the
    /// composite material properties.
    virtual void RegisterAddContactCallback(std::shared_ptr<AddContactCallback> callback) { add_contact_callback = callback; }

    /// 获取 callback object to be used each time a contact point is added to the container.
    virtual std::shared_ptr<AddContactCallback> GetAddContactCallback() { return add_contact_callback; }

    /// 类： be used as a callback interface for some user defined action to be taken
    /// for each contact (already added to the container, maybe with already computed forces).
    /// It can be used to report or post-process contacts.
    class MotionApi ReportContactCallback {
      public:
        virtual ~ReportContactCallback() {}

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
            MotionContactable* contactobjB   ///< model B (note: some containers may not support it and could be nullptr)
            ) = 0;
    };

    /// Scan all the contacts and for each contact executes the OnReportContact() function of the provided callback
    /// object.
    virtual void ReportAllContacts(std::shared_ptr<ReportContactCallback> callback) {}

    /// Compute 接触力s on all contactable objects in this container.
    virtual void ComputeContactForces() {}

    /// 返回 resultant 接触力 acting on the specified contactable object.
    virtual MotionVector<> GetContactableForce(MotionContactable* contactable) = 0;

    /// 返回 resultant contact torque acting on the specified contactable object.
    virtual MotionVector<> GetContactableTorque(MotionContactable* contactable) = 0;

    /// 清空显式允许碰撞的可接触对象对白名单及按接触对绑定的表面材料覆盖。
    void ClearAllowedContactPairs();

    /// 注册一对显式允许产生接触的可接触对象（无序对），可选绑定该接触对的专属表面材料覆盖。
    /// 一旦注册了至少一对白名单，不在白名单内的可接触对象对将不再生成未声明的接触力。
    void AddAllowedContactPair(const MotionContactable* objA,
                               const MotionContactable* objB,
                               std::shared_ptr<MotionMaterialSurface> pair_material = nullptr);

    /// 判断两个可接触对象之间是否允许产生接触；未启用白名单时默认返回 true。
    bool IsContactPairAllowed(const MotionContactable* objA, const MotionContactable* objB) const;

    /// 查询该接触对是否绑定了专属表面材料覆盖（无覆盖时返回空指针）。
    std::shared_ptr<MotionMaterialSurface> GetPairMaterialOverride(const MotionContactable* objA,
                                                                   const MotionContactable* objB) const;

    /// Method for serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive);

    /// Method for de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive);

  protected:
    struct ForceTorque {
        MotionVector<> force;
        MotionVector<> torque;
    };

    std::shared_ptr<AddContactCallback> add_contact_callback;
    ReportContactCallback* report_contact_callback;
    using ContactablePairKey = std::pair<const MotionContactable*, const MotionContactable*>;
    bool m_use_contact_pair_whitelist = false;
    std::map<ContactablePairKey, std::shared_ptr<MotionMaterialSurface>> m_allowed_contact_pairs;

    /// 工具函数 function to accumulate contact forces from a specified list of contacts.
    /// This function is templated by the contact type (assumed to be derived from MotionContactTuple).
    /// Contact forces are accumulated in a map keyed by the contactable objects.
    /// Derived MotionContactContainer classes can use this utility (processing their various lists
    /// of contacts) to cache information used for reporting through GetContactableForce and
    /// GetContactableTorque.
    template <class Tcont>
    void SumAllContactForces(std::list<Tcont*>& contactlist,
                             std::unordered_map<MotionContactable*, ForceTorque>& contactforces) {
        for (auto contact = contactlist.begin(); contact != contactlist.end(); ++contact) {
            // Extract information for current contact (expressed in global frame)
            MotionMatrix33<> A = (*contact)->GetContactPlane();
            MotionVector<> force_loc = (*contact)->GetContactForce();
            MotionVector<> force = A * force_loc;
            MotionVector<> p1 = (*contact)->GetContactForceApplicationPointA();
            MotionVector<> p2 = (*contact)->GetContactForceApplicationPointB();

            // Calculate contact torque for first object (expressed in global frame).
            // Recall that -force is applied to the first object.
            MotionVector<> torque1(0);
            if (MotionBody* body = dynamic_cast<MotionBody*>((*contact)->GetObjA())) {
                torque1 = Vcross(p1 - body->GetPos(), -force);
            }

            // If there is already an entry for the first object, accumulate.
            // 其他wise, insert a new entry.
            auto entry1 = contactforces.find((*contact)->GetObjA());
            if (entry1 != contactforces.end()) {
                entry1->second.force -= force;
                entry1->second.torque += torque1;
            } else {
                ForceTorque ft{-force, torque1};
                contactforces.insert(std::make_pair((*contact)->GetObjA(), ft));
            }

            // Calculate contact torque for second object (expressed in global frame).
            // Recall that +force is applied to the second object.
            MotionVector<> torque2(0);
            if (MotionBody* body = dynamic_cast<MotionBody*>((*contact)->GetObjB())) {
                torque2 = Vcross(p2 - body->GetPos(), force);
            }

            // If there is already an entry for the first object, accumulate.
            // 其他wise, insert a new entry.
            auto entry2 = contactforces.find((*contact)->GetObjB());
            if (entry2 != contactforces.end()) {
                entry2->second.force += force;
                entry2->second.torque += torque2;
            } else {
                ForceTorque ft{force, torque2};
                contactforces.insert(std::make_pair((*contact)->GetObjB(), ft));
            }
        }
    }
};

MOTION_CLASS_VERSION(MotionContactContainer, 0)

}  // end namespace motion

#endif
