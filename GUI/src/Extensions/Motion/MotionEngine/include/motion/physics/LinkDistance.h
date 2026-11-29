#ifndef MOTION_LINKDISTANCE_H
#define MOTION_LINKDISTANCE_H

#include "motion/physics/Link.h"
#include "motion/solver/ConstraintTwoBodies.h"

namespace motion {

/// Fixed distance constraint between two points on two MotionBodyFrame objects.
/// The two points which are used to define the end points of the distance are assumed not to move respect to the two
/// owner MotionBody, and the amount of the distance is assumed not to change during the simulation.
class MotionApi MotionLinkDistance : public MotionLink {
  public:
    MotionLinkDistance();
    MotionLinkDistance(const MotionLinkDistance& other);
    ~MotionLinkDistance() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkDistance* Clone() const override { return new MotionLinkDistance(*this); }

    /// Initialize this constraint, given the two bodies to be connected, the positions of the two anchor endpoints of
    /// the distance (each expressed in body or abs. coordinates) and the imposed distance.
    int Initialize(std::shared_ptr<MotionBodyFrame> mbody1,  ///< first frame to link
                   std::shared_ptr<MotionBodyFrame> mbody2,  ///< second frame to link
                   bool pos_are_relative,                ///< true: following pos. are relative to bodies
                   MotionVector<> mpos1,  ///< pos. of distance endpoint, for 1st body (rel. or abs., see flag above)
                   MotionVector<> mpos2,  ///< pos. of distance endpoint, for 2nd body (rel. or abs., see flag above)
                   bool auto_distance =
                       true,  ///< if true, initializes the imposed distance as the distance between mpos1 and mpos2
                   double mdistance = 0  ///< imposed distance (no need to define, if auto_distance=true.)
    );

    /// 获取 number of (bilateral) constraints introduced by this link.
    virtual int GetDOC_c() override { return 1; }

    /// 获取 link coordinate system, expressed relative to Body2 (the 'master' body). This represents the 'main'
    /// reference of the link: reaction forces are expressed in this coordinate system. (It is the coordinate system of
    /// the contact plane relative to Body2)
    virtual MotionCoordsys<> GetLinkRelativeCoords() override;

    /// 获取 1st anchor endpoint for the distance (expressed in Body1 coordinate system)
    MotionVector<> GetEndPoint1Rel() const { return pos1; }
    /// 设置 1st anchor endpoint for the distance (expressed in Body1 coordinate system)
    void SetEndPoint1Rel(const MotionVector<>& mset) { pos1 = mset; }
    /// 获取 1st anchor endpoint for the distance (expressed in absolute coordinate system)
    MotionVector<> GetEndPoint1Abs() const { return ((MotionFrame<double>*)Body1)->TransformLocalToParent(pos1); }
    /// 设置 1st anchor endpoint for the distance (expressed in absolute coordinate system)
    void SetEndPoint1Abs(MotionVector<>& mset) { pos1 = ((MotionFrame<double>*)Body1)->TransformParentToLocal(mset); }

    /// 获取 2nd anchor endpoint for the distance (expressed in Body2 coordinate system)
    MotionVector<> GetEndPoint2Rel() const { return pos2; }
    /// 设置 2nd anchor endpoint for the distance (expressed in Body2 coordinate system)
    void SetEndPoint2Rel(const MotionVector<>& mset) { pos2 = mset; }
    /// 获取 1st anchor endpoint for the distance (expressed in absolute coordinate system)
    MotionVector<> GetEndPoint2Abs() const { return ((MotionFrame<double>*)Body2)->TransformLocalToParent(pos2); }
    /// 设置 1st anchor endpoint for the distance (expressed in absolute coordinate system)
    void SetEndPoint2Abs(MotionVector<>& mset) { pos2 = ((MotionFrame<double>*)Body2)->TransformParentToLocal(mset); }

    /// 设置 imposed distance
    void SetImposedDistance(const double mset) { distance = mset; }

    /// 获取 imposed distance
    double GetImposedDistance() const { return distance; };

    /// 获取 distance currently existing between the two endpoints
    double GetCurrentDistance() const { return curr_dist; }

    /// 获取 constraint violation
    virtual MotionVectorDynamic<> GetConstraintViolation() const override { return C; }

    /// Override _all_ time, jacobian etc. updating.
    /// In detail, it computes jacobians, violations, etc. and stores
    /// results in inner structures.
    virtual void Update(double mtime, bool update_assets = true) override;

    // STATE FUNCTIONS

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

    // SOLVER INTERFACE

    virtual void InjectConstraints(MotionSystemDescriptor& mdescriptor) override;
    virtual void ConstraintsBiReset() override;
    virtual void ConstraintsBiLoad_C(double factor = 1, double recovery_clamp = 0.1, bool do_clamp = false) override;
    virtual void ConstraintsLoadJacobians() override;
    virtual void ConstraintsFetch_react(double factor = 1) override;

    // SERIALIZATION

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  private:
    double distance;           ///< imposed distance
    double curr_dist;          ///< current distance
    MotionVector<> pos1;           ///< first endpoint, in body rel. coords
    MotionVector<> pos2;           ///< second endpoint, in body rel. coords
    MotionConstraintTwoBodies Cx;  ///< the constraint object
    MotionVectorN<double, 1> C;    ///< constraint violation
};

MOTION_CLASS_VERSION(MotionLinkDistance, 0)

}  // end namespace motion

#endif
