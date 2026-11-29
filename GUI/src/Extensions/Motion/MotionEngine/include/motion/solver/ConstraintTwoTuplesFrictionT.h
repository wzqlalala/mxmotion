#ifndef MOTION_CONSTRAINTTWOTUPLESFRICTIONT_H
#define MOTION_CONSTRAINTTWOTUPLESFRICTIONT_H

#include "motion/solver/ConstraintTwoTuples.h"

namespace motion {

/// This is enough to use dynamic_casting<> to detect all template types
/// from MotionConstraintTwoTuplesFrictionT
class MotionApi MotionConstraintTwoTuplesFrictionTall {};

/// 基类 for friction constraints between two objects,
/// each represented by a tuple of MotionVariables objects.
/// This constraint cannot be used alone. It must be used together with
/// a MotionConstraintTwoTuplesContactN

template <class Ta, class Tb>
class MotionApi MotionConstraintTwoTuplesFrictionT : public MotionConstraintTwoTuples<Ta, Tb>,
                                             public MotionConstraintTwoTuplesFrictionTall {
  public:
    /// 默认构造函数
    MotionConstraintTwoTuplesFrictionT() { this->mode = CONSTRAINT_FRIC; }

    /// 拷贝构造函数
    MotionConstraintTwoTuplesFrictionT(const MotionConstraintTwoTuplesFrictionT& other)
        : MotionConstraintTwoTuples<Ta, Tb>(other) {}

    virtual ~MotionConstraintTwoTuplesFrictionT() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionConstraintTwoTuplesFrictionT* Clone() const override { return new MotionConstraintTwoTuplesFrictionT(*this); }

    /// Assignment operator: copy from other object
    MotionConstraintTwoTuplesFrictionT& operator=(const MotionConstraintTwoTuplesFrictionT& other) {
        if (&other == this)
            return *this;

        // copy parent class data
        MotionConstraintTwoTuples<Ta, Tb>::operator=(other);

        return *this;
    }

    /// Indicate whether or not this constraint is linear.
    virtual bool IsLinear() const override { return false; }

    /// The constraint is satisfied?
    virtual double Violation(double mc_i) override { return 0; }
};

}  // end namespace motion

#endif
