#ifndef MOTION_CONSTRAINTTHREEGENERIC_H
#define MOTION_CONSTRAINTTHREEGENERIC_H

#include "motion/solver/ConstraintThree.h"
#include "motion/solver/Variables.h"

namespace motion {

/// This class is inherited by the base MotionConstraintThree(),
/// which is a base for triple constraints. So here this class implements
/// the functionality for a constraint between a TRHEE
/// objects of type MotionVariables(), with generic number of scalar
/// variables each (ex.MotionVariablesGeneric() or MotionVariablesBody() )
/// and defines three jacobian matrices, whose column number automatically
/// matches the number of elements in variables vectors.
///  Before starting the 求解器 one must provide the proper
/// values in constraints (and update them if necessary), i.e.
/// must set at least the c_i and b_i values, and jacobians.

class MotionApi MotionConstraintThreeGeneric : public MotionConstraintThree {
  protected:
    MotionRowVectorDynamic<double> Cq_a;  ///< The [Cq_a] jacobian of the constraint
    MotionRowVectorDynamic<double> Cq_b;  ///< The [Cq_b] jacobian of the constraint
    MotionRowVectorDynamic<double> Cq_c;  ///< The [Cq_c] jacobian of the constraint

    // Auxiliary data: will be used by iterative constraint 求解器s:

    MotionVectorDynamic<double> Eq_a;  ///< The [Eq_a] product [Eq_a]=[invM_a]*[Cq_a]'
    MotionVectorDynamic<double> Eq_b;  ///< The [Eq_a] product [Eq_b]=[invM_b]*[Cq_b]'
    MotionVectorDynamic<double> Eq_c;  ///< The [Eq_a] product [Eq_c]=[invM_b]*[Cq_c]'

  public:
    /// 默认构造函数
    MotionConstraintThreeGeneric();

    /// Construct and immediately set references to variables
    MotionConstraintThreeGeneric(MotionVariables* mvariables_a, MotionVariables* mvariables_b, MotionVariables* mvariables_c);

    /// 拷贝构造函数
    MotionConstraintThreeGeneric(const MotionConstraintThreeGeneric& other);

    virtual ~MotionConstraintThreeGeneric() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionConstraintThreeGeneric* Clone() const override { return new MotionConstraintThreeGeneric(*this); }

    /// Assignment operator: copy from other object
    MotionConstraintThreeGeneric& operator=(const MotionConstraintThreeGeneric& other);

    /// Access jacobian vector.
    virtual MotionRowVectorRef Get_Cq_a() override { return Cq_a; }
    /// Access jacobian vector.
    virtual MotionRowVectorRef Get_Cq_b() override { return Cq_b; }
    /// Access jacobian vector.
    virtual MotionRowVectorRef Get_Cq_c() override { return Cq_c; }

    /// Access auxiliary vector (ex: used by iterative 求解器s).
    virtual MotionVectorRef Get_Eq_a() override { return Eq_a; }
    /// Access auxiliary vector (ex: used by iterative 求解器s).
    virtual MotionVectorRef Get_Eq_b() override { return Eq_b; }
    /// Access auxiliary vector (ex: used by iterative 求解器s).
    virtual MotionVectorRef Get_Eq_c() override { return Eq_c; }

    /// Set references to the constrained objects, each of MotionVariables type,
    /// automatically creating/resizing jacobians if needed.
    virtual void SetVariables(MotionVariables* mvariables_a, MotionVariables* mvariables_b, MotionVariables* mvariables_c) override;

    /// This function updates the following auxiliary data:
    ///  - the Eq_a and Eq_b and Eq_c  matrices
    ///  - the g_i product
    /// This is often called by 求解器s at the beginning
    /// of the solution process.
    /// Most often, inherited classes won't need to override this.
    virtual void Update_auxiliary() override;

    ///  This function must computes the product between
    /// the row-jacobian of this constraint '[Cq_i]' and the
    /// vector of variables, 'v'. that is    CV=[Cq_i]*v
    ///  This is used for some iterative 求解器s.
    virtual double Compute_Cq_q() override;

    ///  This function must increment the vector of variables
    /// 'v' with the quantity [invM]*[Cq_i]'*deltal,that is
    ///   v+=[invM]*[Cq_i]'*deltal  or better: v+=[Eq_i]*deltal
    ///  This is used for some iterative 求解器s.
    virtual void Increment_q(const double deltal) override;

    /// Computes the product of the corresponding block in the
    /// system matrix by 'vect', and add to 'result'.
    /// NOTE: the 'vect' vector must already have
    /// the size of the total variables&constraints in the system; the procedure
    /// will use the MotionVariable offsets (that must be already updated) to know the
    /// indexes in result and vect;
    virtual void MultiplyAndAdd(double& result, const MotionVectorDynamic<double>& vect) const override;

    /// Computes the product of the corresponding transposed blocks in the
    /// system matrix (ie. the TRANSPOSED jacobian matrix C_q') by 'l', and add to 'result'.
    /// NOTE: the 'result' vector must already have
    /// the size of the total variables&constraints in the system; the procedure
    /// will use the MotionVariable offsets (that must be already updated) to know the
    /// indexes in result and vect;
    virtual void MultiplyTandAdd(MotionVectorDynamic<double>& result, double l) override;

    /// Puts the three jacobian parts into the 'insrow' row of a sparse matrix,
    /// where both portions of the jacobian are shifted in order to match the
    /// offset of the corresponding MotionVariable.
    virtual void Build_Cq(MotionSparseMatrix& storage, int insrow) override;
    virtual void Build_CqT(MotionSparseMatrix& storage, int inscol) override;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

}  // end namespace motion

#endif
