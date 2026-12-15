#ifndef MOTION_LINKMASK_H
#define MOTION_LINKMASK_H

#include <cmath>
#include <vector>

#include "motion/core/Math.h"
#include "motion/solver/ConstraintTwoBodies.h"

namespace motion {

/// Mask structure for N scalar constraint equations between two bodies.
class MotionApi MotionLinkMask {
  protected:
    std::vector<MotionConstraintTwoBodies*> constraints;  ///< array of pointers to 'n' scalar constraints

  public:
    int nconstr;  ///< number of scalar constraint equations.

    /// Build a link mask with no constraints.
    MotionLinkMask();

    /// Build a link mask with a default array of mnconstr constraints of class MotionConstraintTwoBodies().
    MotionLinkMask(int mnconstr);

    /// 拷贝构造函数
    MotionLinkMask(const MotionLinkMask& source);

    /// 析构函数
    virtual ~MotionLinkMask();

    /// 赋值运算符.
    MotionLinkMask& operator=(const MotionLinkMask& other);

    /// Set references to variables of two connected bodies to all
    /// constraints at once, therefore also sets all the constraints as active.
    void SetTwoBodiesVariables(MotionVariables* var1, MotionVariables* var2);

    /// Obtain the reference to the i-th scalar constraint data in the collection link mask.
    MotionConstraintTwoBodies& Constr_N(int i) {
        assert((i >= 0) && (i < nconstr));
        return *constraints[i];
    }

    /// 工具函数: to change the size of the mask, reallocating constraints
    /// (all of type MotionConstraintTwo).
    /// No action if newnconstr == nconstr
    void ResetNconstr(int newnconstr);

    /// 添加 MotionConstraintTwoBodies to mask (NOTE: later, the constraint will
    /// be automatically deleted when the mask will be deleted)
    void AddConstraint(MotionConstraintTwoBodies* aconstr);

    /// To compare two masks, return true if equal
    bool IsEqual(MotionLinkMask& mask2);

    // 获取 number of removed degrees of freedom (n.of constraints)

    /// Count both bilaterals and unilaterals
    int GetMaskDoc();
    /// Count only bilaterals
    int GetMaskDoc_c();
    /// Count only unilaterals
    int GetMaskDoc_d();

    /// 获取 i-th active scalar constraint (not active constr. won't be considered)
    MotionConstraintTwoBodies* GetActiveConstrByNum(int mnum);

    /// Sets some active constraints as redundant.
    int SetActiveRedundantByArray(int* mvector, int mcount);

    /// Set lock =ON for constraints which were disabled because redundant
    int RestoreRedundant();

    /// If SetAllDisabled(true), all the constraints are temporarily turned
    /// off (inactive) at once, because marked as 'disabled'. Return n.of changed
    int SetAllDisabled(bool mdis);

    /// If SetAllBroken(true), all the constraints are temporarily turned
    /// off (broken) at once, because marked as 'broken'. Return n.of changed.
    int SetAllBroken(bool mdis);

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive);

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive);
};

MOTION_CLASS_VERSION(MotionLinkMask, 0)

// -----------------------------------------------------------------------------

/// Specialized MotionLinkMask class, for constraint equations of the MotionLinkLock link.
class MotionApi MotionLinkMaskLF : public MotionLinkMask {
  public:
    /// Create a MotionLinkMaskLF which has 7 scalar constraints of
    /// class MotionConstraintTwoBodies(). This is useful in case it must
    /// be used for the MotionLinkLock link.
    MotionLinkMaskLF();
    MotionLinkMaskLF(const MotionLinkMaskLF& other) : MotionLinkMask(other) {}

    /// 赋值运算符.
    MotionLinkMaskLF& operator=(const MotionLinkMaskLF& other);

    /// 设置一个ll mask data at once
    void SetLockMask(bool x, bool y, bool z, bool e0, bool e1, bool e2, bool e3);

    /// Obtain the reference to specific scalar constraint data
    /// in the collection of this link mask.
    MotionConstraintTwoBodies& Constr_X() { return *constraints[0]; }
    MotionConstraintTwoBodies& Constr_Y() { return *constraints[1]; }
    MotionConstraintTwoBodies& Constr_Z() { return *constraints[2]; }
    MotionConstraintTwoBodies& Constr_E0() { return *constraints[3]; }
    MotionConstraintTwoBodies& Constr_E1() { return *constraints[4]; }
    MotionConstraintTwoBodies& Constr_E2() { return *constraints[5]; }
    MotionConstraintTwoBodies& Constr_E3() { return *constraints[6]; }

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

MOTION_CLASS_VERSION(MotionLinkMaskLF, 0)

}  // end namespace motion

#endif
