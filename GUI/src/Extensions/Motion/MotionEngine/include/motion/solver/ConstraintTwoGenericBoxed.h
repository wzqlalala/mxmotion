#ifndef MOTION_CONSTRAINTTWOGENERICBOXED_H
#define MOTION_CONSTRAINTTWOGENERICBOXED_H

#include "motion/solver/ConstraintTwoGeneric.h"

namespace motion {

/// This class is inherited from the base MotionConstraintTwoGeneric,
/// which can be used for most pairwise constraints, and adds the
/// feature that the multiplier must be
///        l_min < l < l_max
/// that is, the multiplier is 'boxed'.
/// Note that, if l_min = 0 and l_max = infinite, this can work
/// also as an unilateral constraint..
///  Before starting the 求解器 one must provide the proper
/// values in constraints (and update them if necessary), i.e.
/// must set at least the c_i and b_i values, and jacobians.

class MotionApi MotionConstraintTwoGenericBoxed : public MotionConstraintTwoGeneric {
  protected:
    double l_min;
    double l_max;

  public:
    /// 默认构造函数
    MotionConstraintTwoGenericBoxed() : l_min(-1), l_max(1) {}

    /// Construct and immediately set references to variables
    MotionConstraintTwoGenericBoxed(MotionVariables* mvariables_a, MotionVariables* mvariables_b);

    /// 拷贝构造函数
    MotionConstraintTwoGenericBoxed(const MotionConstraintTwoGenericBoxed& other);

    virtual ~MotionConstraintTwoGenericBoxed() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionConstraintTwoGenericBoxed* Clone() const override { return new MotionConstraintTwoGenericBoxed(*this); }

    /// Assignment operator: copy from other object
    MotionConstraintTwoGenericBoxed& operator=(const MotionConstraintTwoGenericBoxed& other);

    /// Set lower/upper limit for the multiplier.
    void SetBoxedMinMax(double mmin, double mmax);

    /// 获取 lower limit for the multiplier
    double GetBoxedMin() { return l_min; }

    /// 获取 upper limit for the multiplier
    double GetBoxedMax() { return l_max; }

    /// For iterative 求解器s: project the value of a possible
    /// 'l_i' value of constraint reaction onto admissible orthant/set.
    /// This 'boxed implementation overrides the default do-nothing case.
    virtual void Project() override;

    /// Given the residual of the constraint computed as the
    /// linear map  mc_i =  [Cq]*q + b_i + cfm*l_i , returns the
    /// violation of the constraint, considering inequalities, etc.
    virtual double Violation(double mc_i) override;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

}  // end namespace motion

#endif
