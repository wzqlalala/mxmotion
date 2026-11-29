#ifndef MOTION_CONTACTABLE_H
#define MOTION_CONTACTABLE_H

#include "motion/solver/ConstraintTuple.h"
#include "motion/core/Matrix33.h"
#include "motion/timestepper/State.h"

namespace motion {

/// Forward definition (not needed in MSVC!?)
class type_constraint_tuple;
class MotionPhysicsItem;

/// Interface for objects that generate contacts
/// One should inherit from MotionContactable_1vars, MotionContactable_2vars  etc. depending
/// on the number of MotionVariable objects contained in the object (i.e. the variable chunks
/// to whom the contact point position depends, also the variables affected by 接触力).
class MotionApi MotionContactable {
  public:
    virtual ~MotionContactable() {}

    /// Indicate whether or not the object must be considered in 碰撞检测.
    virtual bool IsContactActive() = 0;

    /// 获取 number of DOFs affected by this object (position part).
    virtual int ContactableGet_ndof_x() = 0;

    /// 获取 number of DOFs affected by this object (speed part).
    virtual int ContactableGet_ndof_w() = 0;

    /// 获取一个ll the DOFs packed in a single vector (position part).
    virtual void ContactableGetStateBlock_x(MotionState& x) = 0;

    /// 获取一个ll the DOFs packed in a single vector (speed part).
    virtual void ContactableGetStateBlock_w(MotionStateDelta& w) = 0;

    /// Increment the provided state of this object by the given state-delta increment.
    /// Compute: x_new = x + dw.
    virtual void ContactableIncrementState(const MotionState& x, const MotionStateDelta& dw, MotionState& x_new) = 0;

    /// Express the local point in absolute frame, for the given state position.
    virtual MotionVector<> GetContactPoint(const MotionVector<>& loc_point, const MotionState& state_x) = 0;

    /// 获取 absolute speed of a local point attached to the contactable.
    /// The given point is assumed to be expressed in the local frame of this object.
    /// This function must use the provided states.  
    virtual MotionVector<> GetContactPointSpeed(const MotionVector<>& loc_point, const MotionState& state_x, const MotionStateDelta& state_w) = 0;

    /// 获取 absolute speed of point abs_point if attached to the surface.
    virtual MotionVector<> GetContactPointSpeed(const MotionVector<>& abs_point) = 0;

    /// 返回 coordinate system for the associated 碰撞模型.
    /// MotionCollisionModel might call this to get the position of the
    /// contact model (when rigid) and sync it.
    virtual MotionCoordsys<> GetCsysForCollisionModel() = 0;

    /// Apply the given force at the given location and load into the global generalized force array.
    /// The force and its application point are given in the absolute reference frame. Each object must 
    /// update the entries in R corresponding to its variables. Force for example could come from a penalty model.
    virtual void ContactForceLoadResidual_F(const MotionVector<>& F, const MotionVector<>& abs_point, MotionVectorDynamic<>& R) = 0;

    /// Apply the given force at the given point and load the generalized force array.
    /// The force and its application point are specified in the global frame.
    /// Each object must set the entries in Q corresponding to its variables, starting at the specified offset.
    /// If needed, the object states must be extracted from the provided state position.
    virtual void ContactForceLoadQ(const MotionVector<>& F,
                                   const MotionVector<>& point,
                                   const MotionState& state_x,
                                   MotionVectorDynamic<>& Q,
                                   int offset) = 0;

    /// This can be useful in some SMC code:
    virtual double GetContactableMass() = 0;

    /// This is only for backward compatibility. Note that in recent code
    /// the reference to the MotionPhysicsItem should disappear.
    /// The MotionPhysicsItem could be the MotionContactable itself (ex. see the MotionBody) or
    /// a container (ex. the MotionMEsh, for MotionContactTriangle)
    virtual MotionPhysicsItem* GetPhysicsItem() = 0;

    /// Enum used for dispatcher optimization instead than rtti
    enum eMotionContactableType {
        CONTACTABLE_UNKNOWN = 0,  ///< unknown contactable type
        CONTACTABLE_6,            ///< 1 variable with 6 DOFs (e.g., MotionBody, MotionNodeFEAxyzrot)
        CONTACTABLE_3,            ///< 1 variable with 3 DOFS (e.g., MotionNodeFEAxyz, MotionAparticle)
        CONTACTABLE_333,          ///< 3 variables, each with 3 DOFs (e.g., triangle between 3 MotionNodeFEAxyz nodes)
        CONTACTABLE_666           ///< 3 variables, each with 6 DOFs (e.g., triangle between 3 MotionNodeFEAxyzrot nodes)
    };

    /// This must return the proper eMotionContactableType enum, for allowing
    /// a faster collision dispatcher in MotionContactContainer classes (this enum
    /// will be used instead of slow dynamic_cast<> to infer the type of MotionContactable,
    /// if possible)
    virtual eMotionContactableType GetContactableType() const = 0;

    /// Set user-data associated with this contactable.
    void SetUserData(const std::shared_ptr<void>& data) { m_data = data; }

    /// Check if this contactable has associated user-data.
    bool HasData() const { return m_data != nullptr; }

    /// 获取 user-data using static cast to a known type.
    template <typename T>
    std::shared_ptr<T> GetUserData() const {
        return std::static_pointer_cast<T>(m_data);
    }

  private:
    std::shared_ptr<void> m_data;  ///< arbitrary user-data
};

// Note that template T1 is the number of DOFs in the referenced MotionVariable, 
// for instance = 6 for rigid bodies, =3 for MotionNodeXYZ, etc.

template <int T1>
class MotionContactable_1vars : public MotionContactable, public MotionVariableTupleCarrier_1vars<T1> {
  public:
    typedef MotionVariableTupleCarrier_1vars<T1> type_variable_tuple_carrier;
    typedef typename MotionVariableTupleCarrier_1vars<T1>::type_constraint_tuple type_constraint_tuple;

    /// Compute the jacobian(s) part(s) for this contactable item. For example,
    /// if the contactable is a MotionBody, this should update the three corresponding 1x6 jacobian rows.
    virtual void ComputeJacobianForContactPart(const MotionVector<>& abs_point,
                                               MotionMatrix33<>& contact_plane,
                                               type_constraint_tuple& jacobian_tuple_N,
                                               type_constraint_tuple& jacobian_tuple_U,
                                               type_constraint_tuple& jacobian_tuple_V,
                                               bool second) = 0;

    /// Compute the jacobian(s) part(s) for this contactable item, for rolling about N,u,v
    /// (used only for rolling friction NSC contacts)
    virtual void ComputeJacobianForRollingContactPart(const MotionVector<>& abs_point,
                                                      MotionMatrix33<>& contact_plane,
                                                      type_constraint_tuple& jacobian_tuple_N,
                                                      type_constraint_tuple& jacobian_tuple_U,
                                                      type_constraint_tuple& jacobian_tuple_V,
                                                      bool second) {}
};

// Note that template T1 and T2 are the number of DOFs in the referenced MotionVariable s, 
// for instance 3 and 3 for an 'edge' betweeen two xyz nodes.

template <int T1, int T2>
class MotionContactable_2vars : public MotionContactable, public MotionVariableTupleCarrier_2vars<T1, T2> {
  public:
    typedef MotionVariableTupleCarrier_2vars<T1, T2> type_variable_tuple_carrier;
    typedef typename MotionVariableTupleCarrier_2vars<T1, T2>::type_constraint_tuple type_constraint_tuple;

    /// Compute the jacobian(s) part(s) for this contactable item. For example,
    /// if the contactable is a MotionBody, this should update the corresponding 1x6 jacobian.
    virtual void ComputeJacobianForContactPart(const MotionVector<>& abs_point,
                                               MotionMatrix33<>& contact_plane,
                                               type_constraint_tuple& jacobian_tuple_N,
                                               type_constraint_tuple& jacobian_tuple_U,
                                               type_constraint_tuple& jacobian_tuple_V,
                                               bool second) = 0;

    /// Compute the jacobian(s) part(s) for this contactable item, for rolling about N,u,v
    /// (used only for rolling friction NSC contacts)
    virtual void ComputeJacobianForRollingContactPart(const MotionVector<>& abs_point,
                                                      MotionMatrix33<>& contact_plane,
                                                      type_constraint_tuple& jacobian_tuple_N,
                                                      type_constraint_tuple& jacobian_tuple_U,
                                                      type_constraint_tuple& jacobian_tuple_V,
                                                      bool second) {}
};

// Note that template T1 and T2 and T3 are the number of DOFs in the referenced MotionVariable s, 
// for instance 3 and 3 and 3 for a 'triangle face' betweeen two xyz nodes.

template <int T1, int T2, int T3>
class MotionContactable_3vars : public MotionContactable, public MotionVariableTupleCarrier_3vars<T1, T2, T3> {
  public:
    typedef MotionVariableTupleCarrier_3vars<T1, T2, T3> type_variable_tuple_carrier;
    typedef typename MotionVariableTupleCarrier_3vars<T1, T2, T3>::type_constraint_tuple type_constraint_tuple;

    /// Compute the jacobian(s) part(s) for this contactable item. For example,
    /// if the contactable is a MotionBody, this should update the corresponding 1x6 jacobian.
    virtual void ComputeJacobianForContactPart(const MotionVector<>& abs_point,
                                               MotionMatrix33<>& contact_plane,
                                               type_constraint_tuple& jacobian_tuple_N,
                                               type_constraint_tuple& jacobian_tuple_U,
                                               type_constraint_tuple& jacobian_tuple_V,
                                               bool second) = 0;

    /// Compute the jacobian(s) part(s) for this contactable item, for rolling about N,u,v
    /// (used only for rolling friction NSC contacts)
    virtual void ComputeJacobianForRollingContactPart(const MotionVector<>& abs_point,
                                                      MotionMatrix33<>& contact_plane,
                                                      type_constraint_tuple& jacobian_tuple_N,
                                                      type_constraint_tuple& jacobian_tuple_U,
                                                      type_constraint_tuple& jacobian_tuple_V,
                                                      bool second) {}
};

}  // end namespace motion

#endif
