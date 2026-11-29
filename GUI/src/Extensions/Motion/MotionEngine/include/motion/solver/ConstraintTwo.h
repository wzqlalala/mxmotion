#ifndef MOTION_CONSTRAINTTWO_H
#define MOTION_CONSTRAINTTWO_H

#include "motion/solver/Constraint.h"
#include "motion/solver/Variables.h"

namespace motion {

/// This class implements the functionality for a constraint between a COUPLE of TWO objects of type MotionVariables(), and
/// defines two constraint matrices, whose column number automatically matches the number of elements in variables
/// vectors.
/// Before starting the 求解器 one must provide the proper values in constraints (and update them if necessary), i.e.
/// must set at least the c_i and b_i values, and jacobians.

class MotionApi MotionConstraintTwo : public MotionConstraint {
  protected:
    MotionVariables* variables_a;  ///< The first  constrained object
    MotionVariables* variables_b;  ///< The second constrained object

  public:
    /// 默认构造函数
    MotionConstraintTwo() : variables_a(NULL), variables_b(NULL) {}

    /// 拷贝构造函数
    MotionConstraintTwo(const MotionConstraintTwo& other);

    virtual ~MotionConstraintTwo() {}

    /// Assignment operator: copy from other object
    MotionConstraintTwo& operator=(const MotionConstraintTwo& other);

    /// Access jacobian vector.
    virtual MotionRowVectorRef Get_Cq_a() = 0;

    /// Access jacobian vector.
    virtual MotionRowVectorRef Get_Cq_b() = 0;

    /// Access auxiliary vector (ex: used by iterative 求解器s).
    virtual MotionVectorRef Get_Eq_a() = 0;
    
    /// Access auxiliary vector (ex: used by iterative 求解器s).
    virtual MotionVectorRef Get_Eq_b() = 0;

    /// Access the first variable object.
    MotionVariables* GetVariables_a() { return variables_a; }
    
    /// Access the second variable object.
    MotionVariables* GetVariables_b() { return variables_b; }

    /// Set references to the constrained objects, each of MotionVariables type,
    /// automatically creating/resizing jacobians if needed.
    virtual void SetVariables(MotionVariables* mvariables_a, MotionVariables* mvariables_b) = 0;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

}  // end namespace motion

#endif
