#ifndef MOTION_LINKMARKERS_H
#define MOTION_LINKMARKERS_H

#include "motion/physics/Body.h"
#include "motion/physics/Link.h"
#include "motion/physics/Marker.h"

namespace motion {

/// 类： links which connect two 'markers'. The markers are two MotionMarker objects each belonging to the two linked
/// MotionBody parts. Many specialized classes are based on this MotionLinkMarkers class, for example the family of MotionLinkLock
/// classes. MotionLinkMarkers class allows an optional force vector and torque vector to be set between the two connected
/// markers.
class MotionApi MotionLinkMarkers : public MotionLink {
  protected:
    // Protected constructors.
    MotionLinkMarkers();
    MotionLinkMarkers(const MotionLinkMarkers& other);

    MotionMarker* marker1;  ///< slave coordsys
    MotionMarker* marker2;  ///< master coordsys, =0 if liked to ground

    int markID1;  ///< unique identifier for markers 1 & 2,
    int markID2;  ///< when using plugin dynamic hierarchies

    Coordsys relM;       ///< relative marker position 2-1
    Coordsys relM_dt;    ///< relative marker speed
    Coordsys relM_dtdt;  ///< relative marker acceleration

    double relAngle;        ///< relative angle of rotation
    MotionVector<> relAxis;     ///< relative axis of rotation
    MotionVector<> relRotaxis;  ///< relative rotaion vector =angle*axis
    MotionVector<> relWvel;     ///< relative angular speed
    MotionVector<> relWacc;     ///< relative angular acceleration
    double dist;            ///< the distance between the two origins of markers,
    double dist_dt;         ///< the speed between the two  origins of markers

    MotionVector<> C_force;     ///< internal force  applied by springs/dampers/actuators
    MotionVector<> C_torque;    ///< internal torque applied by springs/dampers/actuators

    // Cached intermediate variables.
    // These are calculated in UpdateRelMarkerCoords and may be reused in UpdateState.
    MotionVector<> PQw;
    MotionVector<> PQw_dt;
    MotionVector<> PQw_dtdt;
    MotionQuaternion<> q_AD;
    MotionQuaternion<> q_BC;
    MotionQuaternion<> q_8;
    MotionVector<> q_4;

  public:
    virtual ~MotionLinkMarkers() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkMarkers* Clone() const override { return new MotionLinkMarkers(*this); }

    /// 返回 1st referenced marker (the 'slave' marker, owned by 1st body)
    MotionMarker* GetMarker1() { return marker1; }
    /// 返回 2nd referenced marker (the 'master' marker, owned by 2nd body)
    MotionMarker* GetMarker2() { return marker2; }
    /// set the two markers associated with this link
    virtual void SetUpMarkers(MotionMarker* mark1, MotionMarker* mark2);
    void SetMarkID1(int mid) { markID1 = mid; }
    void SetMarkID2(int mid) { markID2 = mid; }
    int GetMarkID1() { return markID1; }
    int GetMarkID2() { return markID2; }

    /// Shortcut: set markers and marker IDs at once.
    bool ReferenceMarkers(MotionMarker* mark1, MotionMarker* mark2);

    /// Use this function after link creation, to initialize the link from
    /// two markers to join.
    /// Each marker must belong to a 刚体, and both rigid bodies
    /// must belong to the same MotionSystem.
    /// The position of mark2 is used as link's position and main reference.
    virtual void Initialize(std::shared_ptr<MotionMarker> mark1,  ///< first  marker to join
                            std::shared_ptr<MotionMarker> mark2   ///< second marker to join (master)
    );

    /// Use this function after link creation, to initialize the link from
    /// two joined rigid bodies.
    /// Both rigid bodies must belong to the same MotionSystem.
    /// Two markers will be created and added to the rigid bodies (later,
    /// you can use GetMarker1() and GetMarker2() to access them.
    /// To specify the (absolute) position of link and markers, use 'mpos'.
    virtual void Initialize(std::shared_ptr<MotionBody> mbody1,  ///< first  body to join
                            std::shared_ptr<MotionBody> mbody2,  ///< second body to join
                            const MotionCoordsys<>& mpos         ///< the current absolute pos.& alignment.
    );

    /// Use this function after link creation, to initialize the link from
    /// two joined rigid bodies.
    /// Both rigid bodies must belong to the same MotionSystem.
    /// Two markers will be created and added to the rigid bodies (later,
    /// you can use GetMarker1() and GetMarker2() to access them.
    /// To specify the (absolute) position of link and markers, use 'mpos'.
    virtual void Initialize(
        std::shared_ptr<MotionBody> mbody1,  ///< first  body to join
        std::shared_ptr<MotionBody> mbody2,  ///< second body to join
        bool pos_are_relative,  ///< if =true, following two positions are relative to bodies. If false, are absolute.
        const MotionCoordsys<>& mpos1,  ///< the position & alignment of 1st marker (relative to body1 cords, or absolute)
        const MotionCoordsys<>& mpos2   ///< the position & alignment of 2nd marker (relative to body2 cords, or absolute)
    );

    /// 获取 link coordinate system, expressed relative to Body2 (the 'master'
    /// body). This represents the 'main' reference of the link: reaction forces
    /// and torques are expressed in this coordinate system.
    /// (It is the coordinate system of the 'master' marker2 relative to Body2)
    virtual MotionCoordsys<> GetLinkRelativeCoords() override { return marker2->GetCoord(); }

    /// 获取 reference frame (expressed in and relative to the absolute frame) of the visual model.
    /// For a MotionLinkMarkers, this returns the absolute coordinate system of the 'master' marker2.
    virtual MotionFrame<> GetVisualModelFrame(unsigned int nclone = 0) override { return marker2->GetAbsFrame(); }

    //
    // UPDATING FUNCTIONS
    //

    /// Updates auxiliary quantities for all relative degrees of freedom of the two markers.
    virtual void UpdateRelMarkerCoords();

    /// Updates auxiliary forces caused by springs/dampers/etc. which may
    /// be connected between the two bodies of the link.
    /// By default, it adds the forces which might have been added by the
    /// user using Set_Scr_force() and Set_Scr_torque(). Note, these forces
    /// are considered in the reference coordsystem of marker2 (the MAIN marker),
    /// and their application point is the origin of marker1 (the SLAVE marker).
    virtual void UpdateForces(double mytime);

    /// Complete link update: UpdateTime -> UpdateRelMarkerCoords -> UpdateForces.
    virtual void Update(double mytime, bool update_assets = true) override;

    //
    // STATE FUNCTIONS
    //

    /// Adds force to residual R, as R*= F*c
    /// NOTE: here the off offset in R is NOT used because add F at the TWO offsets of the two connected bodies,
    /// so it is assumed that offsets for Body1 and Body2 variables have been already set properly!
    virtual void IntLoadResidual_F(const unsigned int off, MotionVectorDynamic<>& R, const double c) override;

    //
    // SOLVER INTERFACE
    //

    /// Overrides the empty behaviour of the parent MotionLink implementation, which
    /// does not consider any user-imposed force between the two bodies.
    /// It adds the current link-forces, if any, (caused by springs, etc.) to the 'fb' vectors
    /// of the MotionVariables referenced by encapsulated MotionConstraints.
    /// In details, it adds the effect caused by C_force and C_torque.
    /// Both C_force and C_torque these forces are considered expressed in the
    /// reference coordsystem of marker2 (the MAIN marker),
    /// and their application point is the origin of marker1 (the SLAVE marker).
    virtual void ConstraintsFbLoadForces(double factor = 1) override;

    //
    // LINK COORDINATES and other functions:
    //

    /// Relative position of marker 1 respect to marker 2.
    const Coordsys& GetRelM() const { return relM; }
    /// Relative speed of marker 1 respect to marker 2.
    const Coordsys& GetRelM_dt() const { return relM_dt; }
    /// Relative acceleration of marker 1 respect to marker 2.
    const Coordsys& GetRelM_dtdt() const { return relM_dtdt; }
    /// Relative rotation angle of marker 1 respect to marker 2 (best with revolute joints..).
    double GetRelAngle() const { return relAngle; }
    /// Relative finite rotation axis of marker 1 respect to marker 2.
    const MotionVector<>& GetRelAxis() const { return relAxis; }
    const MotionVector<>& GetRelRotaxis() const { return relRotaxis; }
    /// Relative angular speed of marker 1 respect to marker 2.
    const MotionVector<>& GetRelWvel() const { return relWvel; }
    /// Relative angular acceleration of marker 1 respect to marker 2.
    const MotionVector<>& GetRelWacc() const { return relWacc; }
    /// Relative 'polar' distance of marker 1 respect to marker 2.
    double GetDist() const { return dist; }
    /// Relative speed of marker 1 respect to marker 2, along the polar distance vector.
    double GetDist_dt() const { return dist_dt; }

    /// 获取 total applied force accumulators (force, momentum) in link coords.
    /// These forces might be affected by additional springs, dampers, etc. but they do not
    /// include the reaction forces.
    const MotionVector<>& GetC_force() const { return C_force; }
    const MotionVector<>& GetC_torque() const { return C_torque; }

    //
    // SERIALIZATION
    //

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

MOTION_CLASS_VERSION(MotionLinkMarkers, 0)

}  // end namespace motion

#endif
