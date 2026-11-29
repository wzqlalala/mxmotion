#ifndef MOTION_VARIABLESGENERIC_H
#define MOTION_VARIABLESGENERIC_H

#include "motion/solver/Variables.h"

namespace motion {

/// Specialized class for representing a N-DOF item for a system, that is an item with mass matrix and associate
/// variables. The main difference from the base class MotionVariables is that the base class does not create any mass
/// matrix, while this minimal specialization at least creates a NxN mass matrix. Of course a generic (uncompressed) NxN
/// matrix is used. This means that, for example, this class could  be used for 3D rigid bodies if N=6, however it would
/// be better to implement a more optimized class which does not create a full 6x6 matrix (since only few elements on
/// the diagonal would be different from 0 in case of rigid bodies), so use the MotionVariablesBody in this case..

class MotionApi MotionVariablesGeneric : public MotionVariables {
  private:
    MotionMatrixDynamic<double> Mmass;
    MotionMatrixDynamic<double> inv_Mmass;
    int ndof;

  public:
    MotionVariablesGeneric(int m_ndof = 1);
    virtual ~MotionVariablesGeneric() {}

    /// Assignment operator: copy from other object
    MotionVariablesGeneric& operator=(const MotionVariablesGeneric& other);

    /// Access the inertia matrix
    MotionMatrixDynamic<>& GetMass() { return Mmass; }

    /// Access the inverted inertia matrix
    MotionMatrixDynamic<>& GetInvMass() { return inv_Mmass; }

    /// The number of scalar variables in the vector qb (dof=degrees of freedom)
    virtual int Get_ndof() const override { return this->ndof; }

    /// Computes the product of the inverse mass matrix by a vector, and add to result: result = [invMb]*vect
    virtual void Compute_invMb_v(MotionVectorRef result, MotionVectorConstRef vect) const override;

    /// Computes the product of the inverse mass matrix by a vector, and increment result: result += [invMb]*vect
    virtual void Compute_inc_invMb_v(MotionVectorRef result, MotionVectorConstRef vect) const override;

    /// Computes the product of the mass matrix by a vector, and set in result: result = [Mb]*vect
    virtual void Compute_inc_Mb_v(MotionVectorRef result, MotionVectorConstRef vect) const override;

    /// Computes the product of the corresponding block in the system matrix (ie. the mass matrix) by 'vect', scale by
    /// c_a, and add to 'result'.
    /// NOTE: the 'vect' and 'result' vectors must already have the size of the total variables&constraints in the
    /// system; the procedure will use the MotionVariable offsets (that must be already updated) to know the indexes in
    /// result and vect.
    virtual void MultiplyAndAdd(MotionVectorRef result, MotionVectorConstRef vect, const double c_a) const override;

    /// Add the diagonal of the mass matrix scaled by c_a, to 'result'.
    /// NOTE: the 'result' vector must already have the size of system unknowns, ie the size of the total variables &
    /// constraints in the system; the procedure will use the MotionVariable offset (that must be already updated) as index.
    virtual void DiagonalAdd(MotionVectorRef result, const double c_a) const override;

    /// Build the mass matrix (for these variables) scaled by c_a, storing
    /// it in 'storage' sparse matrix, at given column/row offset.
    /// Note, most iterative 求解器s don't need to know mass matrix explicitly.
    virtual void Build_M(MotionSparseMatrix& storage, int insrow, int inscol, const double c_a) override;
};

}  // end namespace motion

#endif
