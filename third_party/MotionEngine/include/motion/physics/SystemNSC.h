#ifndef MOTION_SYSTEM_NSC_H
#define MOTION_SYSTEM_NSC_H

#include "motion/physics/System.h"

namespace motion {

/// Class for a 物理系统 in which contact is modeled using a non-smooth
/// (complementarity-based) method.
class MotionApi MotionSystemNSC : public MotionSystem {

  public:
    /// Create a 物理系统.
    /// If init_sys is false, the collision system oand solver are not initialized.
    MotionSystemNSC(bool init_sys = true);

    /// 拷贝构造函数
    MotionSystemNSC(const MotionSystemNSC& other);

    /// 析构函数
    virtual ~MotionSystemNSC() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionSystemNSC* Clone() const override { return new MotionSystemNSC(*this); }

    /// 返回 contact method supported by this system.
    virtual MotionContactMethod GetContactMethod() const override final { return MotionContactMethod::NSC; }

    /// Replace the 接触容器.
    virtual void SetContactContainer(std::shared_ptr<MotionContactContainer> container) override;

    // SERIALIZATION

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

MOTION_CLASS_VERSION(MotionSystemNSC, 0)

}  // end namespace motion

#endif
