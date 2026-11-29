#ifndef MOTION_LINKBASE_H
#define MOTION_LINKBASE_H

#include "motion/core/Log.h"
#include "motion/physics/PhysicsItem.h"

namespace motion {

/// 基类 for all types of constraints that act like mechanical joints ('links') in 3D space.
class MotionApi MotionLinkBase : public MotionPhysicsItem {

  protected:
    bool disabled;  ///< all constraints of link disabled because of user needs
    bool valid;     ///< link data is valid
    bool broken;    ///< link is broken because of excessive pulling/pushing.

  public:
    MotionLinkBase() : disabled(false), valid(true), broken(false) {}
    MotionLinkBase(const MotionLinkBase& other);
    virtual ~MotionLinkBase() {}

    /// Tells if the link data is currently valid.
    /// (i.e. pointers to other items are correct)
    bool IsValid() { return valid; }
    /// 设置 status of link validity
    void SetValid(bool mon) { valid = mon; }

    /// Tells if all constraints of this link are currently turned on or off by the user.
    bool IsDisabled() { return disabled; }
    /// User can use this to enable/disable all the constraint of the link as desired.
    virtual void SetDisabled(bool mdis) { disabled = mdis; }

    /// Tells if the link is broken, for excess of pulling/pushing.
    bool IsBroken() { return broken; }
    /// 设置 'broken' status vof this link.
    virtual void SetBroken(bool mon) { broken = mon; }

    /// Return true if the link is currently active and thereofre included into the system solver.
    /// This method cumulates the effect of various flags (so a link may be inactive either because disabled, or broken,
    /// or not valid)
    virtual bool IsActive() const override { return (valid && !disabled && !broken); }

    /// 获取 number of scalar variables affected by constraints in this link
    virtual int GetNumCoords() = 0;

    /// 获取 link coordinate system in absolute reference.
    /// This represents the 'main' reference of the link: reaction forces and reaction torques are expressed in this
    /// coordinate system. Child classes should implement this.
    virtual MotionCoordsys<> GetLinkAbsoluteCoords() { return CSYSNORM; }

    /// 获取 reference frame (expressed in and relative to the absolute frame) of the visual model.
    /// For a MotionLink, the default implementation returns the link coordinate frame.
    virtual MotionFrame<> GetVisualModelFrame(unsigned int nclone = 0) override {
        return MotionFrame<>(GetLinkAbsoluteCoords());
    }

    /// To get reaction force, expressed in link coordinate system:
    virtual MotionVector<> Get_react_force() { return VNULL; }
    /// To get reaction torque,  expressed in link coordinate system:
    virtual MotionVector<> Get_react_torque() { return VNULL; }
    // (Note, functions above might fit better in a specialized subclass, but here for easier GUI interface)

    /// 获取 current constraint violations.
    virtual MotionVectorDynamic<> GetConstraintViolation() const { return MotionVectorDynamic<>(); }

    /// Tells if this link requires that the connected MotionBody objects
    /// must be waken if they are sleeping. By default =true, i.e. always keep awaken, but
    /// child classes might return false for optimizing sleeping, in case no time-dependant.
    virtual bool IsRequiringWaking() { return true; }

    //
    // SERIALIZATION
    //

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

MOTION_CLASS_VERSION(MotionLinkBase,0)

}  // end namespace

#endif
