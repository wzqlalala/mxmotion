#ifndef MOTION_LINK_H
#define MOTION_LINK_H

#include "motion/physics/BodyFrame.h"
#include "motion/physics/LinkBase.h"

namespace motion {

// Forward references
class MotionSystem;

/// 基类 for joints between two MotionBodyFrame objects.
///
/// Links (joints) are objects which can be created to constrain two rigid bodies
/// (i.e. objects from the MotionBody class) in 3D space.
///
/// Note that there are many specializations of this base class. In fact, this base
/// MotionLink class does basically nothing, unless it is specialized by some child class.
class MotionApi MotionLink : public MotionLinkBase {

  protected:
    MotionBodyFrame* Body1;       ///< first connected body
    MotionBodyFrame* Body2;       ///< second connected body
    MotionVector<> react_force;   ///< store the xyz reactions, expressed in local coordinate system of link;
    MotionVector<> react_torque;  ///< store the torque reactions, expressed in local coordinate system of link;

  public:
    MotionLink() : Body1(NULL), Body2(NULL), react_force(VNULL), react_torque(VNULL) {}
    MotionLink(const MotionLink& other);
    virtual ~MotionLink() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLink* Clone() const override { return new MotionLink(*this); }

    /// 获取 number of free degrees of freedom left by this link, between two bodies.
    int GetLeftDOF() { return 6 + GetDOF_w() - GetDOC(); }

    /// 获取 number of scalar variables affected by constraints in this link
    virtual int GetNumCoords() override { return 12; }

    /// 获取 constrained body '1', the 'slave' body.
    MotionBodyFrame* GetBody1() { return Body1; }
    /// 获取 constrained body '2', the 'master' body.
    MotionBodyFrame* GetBody2() { return Body2; }

    /// 获取 link coordinate system, expressed relative to Body2 (the 'master' body). This represents the 'main'
    /// reference of the link: reaction forces and reaction torques are expressed in this coordinate system. By default
    /// this is in the origin of Body2.
    virtual MotionCoordsys<> GetLinkRelativeCoords() { return CSYSNORM; }

    /// 获取 link coordinate system in absolute reference. This represents the 'main' reference of the link: reaction
    /// forces and reaction torques are expressed in this coordinate system.
    virtual MotionCoordsys<> GetLinkAbsoluteCoords() override { return GetLinkRelativeCoords() >> Body2->GetCoord(); }

    /// Get reaction force, expressed in link coordinate system.
    virtual MotionVector<> Get_react_force() override { return react_force; }
    /// Get reaction torque,  expressed in link coordinate system.
    virtual MotionVector<> Get_react_torque() override { return react_torque; }

    /// If some constraint is redundant, return to normal state  //***OBSOLETE***
    virtual int RestoreRedundant() { return 0; }

    //
    // UPDATING FUNCTIONS
    //

    /// Given new time, current body state, update time-dependent quantities in link state,
    /// for example motion laws, moving markers, etc.
    /// Default: do nothing except setting new time.
    virtual void UpdateTime(double mytime);

    /// This function, called by the owner MotionSystem at least once per integration step,
    /// updates any auxiliary data of the link (e.g. internal states, forces, Jacobian matrices).
    /// This base version, by default, simply updates the time.
    virtual void Update(double mytime, bool update_assets = true) override;

    /// As above, but with current time
    virtual void Update(bool update_assets = true) override;

    /// Called from a external package (i.e. a plugin, a CAD app.) to report that time has changed.
    virtual void UpdatedExternalTime(double prevtime, double time) {}

    //
    // SERIALIZATION
    //

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

MOTION_CLASS_VERSION(MotionLink,0)

}  // end namespace motion

#endif
