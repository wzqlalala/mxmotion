#ifndef MOTION_LINK_LINACTUATOR_H
#define MOTION_LINK_LINACTUATOR_H

#include "motion/physics/LinkLock.h"

namespace motion {

/// Linear actuator between two markers on two rigid bodies
/// The distance between the two markers changes in time following a user-provided function.
class MotionApi MotionLinkLinActuator : public MotionLinkLockLock {
  public:
    MotionLinkLinActuator();
    MotionLinkLinActuator(const MotionLinkLinActuator& other);
    virtual ~MotionLinkLinActuator() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLinkLinActuator* Clone() const override { return new MotionLinkLinActuator(*this); }

    /// 设置 actuation function of time d(t).
    void SetActuatorFunction(std::shared_ptr<MotionFunction> mf) { dist_funct = mf; }

    /// 获取 actuation function of time d(t).
    std::shared_ptr<MotionFunction> GetActuatorFunction() const { return dist_funct; }

    /// 设置一个 constant distance offset.
    /// This value may be required to prevent the singular configuration where the two markers coincide (d = 0).  If the
    /// mechanism can reach such a configuration, set a positive offset large enough to ensure that d(t) + offset > 0 at
    /// all times.
    void SetDistanceOffset(double mset) { offset = mset; }

    /// 获取 value of the distance offset.
    double GetDistanceOffset() const { return offset; }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

  private:
    /// Updates motion laws, marker positions, etc.
    virtual void UpdateTime(double mytime) override;

    std::shared_ptr<MotionFunction> dist_funct;  ///< distance function
    double offset;                           ///< distance offset
};

MOTION_CLASS_VERSION(MotionLinkLinActuator, 0)

}  // end namespace motion

#endif
