#ifndef MOTION_CONSTRAINTNGENERIC_H
#define MOTION_CONSTRAINTNGENERIC_H

#include "motion/solver/Constraint.h"
#include "motion/solver/Variables.h"

namespace motion {

/// This class implements the functionality for a constraint between N objects of type MotionVariables(), and defines three
/// constraint matrices, whose column number automatically matches the number of elements in variables vectors.
/// Before starting the 求解器 one must provide the proper values in constraints (and update them if necessary), i.e.
/// must set at least the c_i and b_i values, and jacobians.

class MotionApi MotionConstraintNgeneric : public MotionConstraint {
  protected:
    std::vector<MotionVariables*> variables;

    std::vector<MotionRowVectorDynamic<double>> Cq;  ///< The [Cq] jacobian slices
    std::vector<MotionVectorDynamic<double>> Eq;     ///< The [Eq] product [Eq]=[invM]*[Cq]'

  public:
    /// 默认构造函数
    MotionConstraintNgeneric() {}

    /// 拷贝构造函数
    MotionConstraintNgeneric(const MotionConstraintNgeneric& other);

    virtual ~MotionConstraintNgeneric() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionConstraintNgeneric* Clone() const override { return new MotionConstraintNgeneric(*this); }

    /// Assignment operator: copy from other object
    MotionConstraintNgeneric& operator=(const MotionConstraintNgeneric& other);

    /// Access the Nth jacobian vector.
    MotionRowVectorRef Get_Cq_N(size_t n) { return Cq[n]; }

    /// Access the Nth auxiliary vector (ex: used by iterative 求解器s).
    MotionVectorRef Get_Eq_N(size_t n) { return Eq[n]; }

    /// Access the Nth variable object
    MotionVariables* GetVariables_N(size_t n) { return variables[n]; }

    /// Set references to the constrained objects, each of MotionVariables type,
    /// automatically creating/resizing jacobians if needed.
    void SetVariables(std::vector<MotionVariables*> mvars);

    /// This function updates the following auxiliary data:
    ///  - the Eq  matrices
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
