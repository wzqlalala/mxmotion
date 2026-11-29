#ifndef MOTION_VARIABLESNODE_H
#define MOTION_VARIABLESNODE_H

#include "motion/solver/Variables.h"

namespace motion {

/// Specialized class for representing a 3-DOF item for a system, that is a 3D point node, with mass matrix and
/// associate variables (a 3 element vector, ex.speed)

class MotionApi MotionVariablesNode : public MotionVariables {
  private:
    void* user_data;  ///< user-specified data
    double mass;      ///< mass value

  public:
    MotionVariablesNode();
    virtual ~MotionVariablesNode() {}

    /// Assignment operator: copy from other object
    MotionVariablesNode& operator=(const MotionVariablesNode& other);

    /// 获取 mass associated with translation of node
    double GetNodeMass() const { return mass; }

    /// 设置 mass associated with translation of node
    void SetNodeMass(const double mmass) { mass = mmass; }

    /// The number of scalar variables in the vector qb (dof=degrees of freedom)
    virtual int Get_ndof() const override { return 3; }

    void* GetUserData() { return this->user_data; }
    void SetUserData(void* mdata) { this->user_data = mdata; }

    /// Computes the product of the inverse mass matrix by a vector, and set in result: result = [invMb]*vect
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
    /// Optimized: doesn't fill unneeded elements except mass.
    virtual void Build_M(MotionSparseMatrix& storage, int insrow, int inscol, const double c_a) override;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

}  // end namespace motion

#endif
