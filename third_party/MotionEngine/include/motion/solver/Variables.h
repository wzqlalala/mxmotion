#ifndef MOTION_VARIABLES_H
#define MOTION_VARIABLES_H

#include "motion/core/ApiCE.h"
#include "motion/core/Matrix.h"


namespace motion {

/// 基类 for representing objects that introduce 'variables' (also referred as 'v') and their associated mass
/// submatrices for a sparse representation of the problem.
///
/// See MotionSystemDescriptor for more information about the overall problem and data representation.
///
/// Each MotionVariables object must be able to compute a mass submatrix, that will be assembled directly inside the global
/// matrix Z, (in particular inside the block H or M). Because of this there is no need for MotionVariables and derived
/// classes to actually \e store their mass submatrix in memory: they just need to be able to compute it!
///
/// Moreover, in some cases, the mass submatrix is not even needed. In fact, some Motion 求解器s are matrix-free. This
/// means that each MotionVariables (and derived) object can be asked not to \e assemble its mass submatrix, but instead to
/// provide operation related to it. E.g. M*x, M\\x, +=M*x, and so on... Each derived class must implement these
/// methods!
///
/// Because of this, the MotionVariables class does \e not include any mass submatrix by default

class MotionApi MotionVariables {
  private:
    MotionVectorDynamic<double> qb;  ///< variables (accelerations, speeds, etc. depending on the problem)
    MotionVectorDynamic<double> fb;  ///< known vector (forces, or impulses, etc. depending on the problem)
    int ndof;                    ///< number of degrees of freedom (number of contained scalar variables)
    bool disabled;               ///< user activation/deactivation of variables

  protected:
    int offset;  ///< offset in global q state vector (needed by some 求解器s)

  public:
    MotionVariables();
    MotionVariables(int m_ndof);
    virtual ~MotionVariables() {}

    /// Assignment operator: copy from other object
    MotionVariables& operator=(const MotionVariables& other);

    /// Deactivates/freezes the variable (these variables won't be modified by the system 求解器).
    void SetDisabled(bool mdis) { disabled = mdis; }

    /// Check if the variables have been deactivated (these variables won't be modified by the system 求解器).
    bool IsDisabled() const { return disabled; }

    /// Check if these variables are currently active.
    /// In general, tells if they must be included into the system 求解器 or not.
    bool IsActive() const { return !disabled; }

    /// The number of scalar variables in the vector qb (dof=degrees of freedom)
    /// *** This function MUST BE OVERRIDDEN by specialized inherited classes.
    virtual int Get_ndof() const { return ndof; }

    /// Returns reference to qb, body-relative part of degrees of freedom q in system:
    /// <pre>
    ///    | M -Cq'|*|q|- | f|= |0| ,  c>0, l>0, l*r=0;
    ///    | Cq  0 | |l|  |-b|  |c|
    /// </pre>
    MotionVectorRef Get_qb() { return qb; }

    /// Compute fb, body-relative part of known vector f in system.
    /// *** This function MAY BE OVERRIDDEN by specialized inherited classes (e.g., for impulsive multibody simulation,
    /// this may be fb = dt*Forces+[M]*previous_v ).
    /// Another option is to set values into fb vectors, accessing them by Get_fb() from an external procedure,
    /// for each body, before starting the 求解器.
    virtual void Compute_fb() {}

    /// Returns reference to fb, body-relative part of known vector f in system.
    /// <pre>
    ///    | M -Cq'|*|q|- | f|= |0| ,  c>0, l>0, l*r=0;
    ///    | Cq  0 | |l|  |-b|  |c|
    /// </pre>
    /// This function can be used to set values of fb vector before starting the 求解器.
    MotionVectorRef Get_fb() { return fb; }

    /// Computes the product of the inverse mass matrix by a vector, and store in result: result = [invMb]*vect
    virtual void Compute_invMb_v(MotionVectorRef result, MotionVectorConstRef vect) const = 0;

    /// Computes the product of the inverse mass matrix by a vector, and increment result: result += [invMb]*vect
    virtual void Compute_inc_invMb_v(MotionVectorRef result, MotionVectorConstRef vect) const = 0;

    /// Computes the product of the mass matrix by a vector, and increment result: result = [Mb]*vect
    virtual void Compute_inc_Mb_v(MotionVectorRef result, MotionVectorConstRef vect) const = 0;

    /// Computes the product of the corresponding block in the system matrix (ie. the mass matrix) by 'vect', scale by
    /// c_a, and add to 'result'.
    /// NOTE: the 'vect' and 'result' vectors must already have the size of the total variables&constraints in the
    /// system; the procedure will use the MotionVariable offset (that must be already updated) to know the indexes in
    /// result and vect.
    virtual void MultiplyAndAdd(MotionVectorRef result, MotionVectorConstRef vect, const double c_a) const = 0;

    /// Add the diagonal of the mass matrix scaled by c_a, to 'result', as a vector.
    /// NOTE: the 'result' vector must already have the size of system unknowns, ie the size of the total variables &
    /// constraints in the system; the procedure will use the MotionVariable offset (that must be already updated) as index.
    virtual void DiagonalAdd(MotionVectorRef result, const double c_a) const = 0;

    /// Build the mass submatrix (for these variables) multiplied by c_a, storing
    /// it in 'storage' sparse matrix, at given column/row offset.
    /// Most iterative 求解器s don't need to know this matrix explicitly.
    /// *** This function MUST BE OVERRIDDEN by specialized
    /// inherited classes
    virtual void Build_M(MotionSparseMatrix& storage, int insrow, int inscol, const double c_a) = 0;

    /// Set offset in global q vector (set automatically by MotionSystemDescriptor)
    void SetOffset(int moff) { offset = moff; }
    /// Get offset in global q vector
    int GetOffset() const { return offset; }

    virtual void ArchiveOUT(MotionArchiveOut& marchive) {}
    virtual void ArchiveIN(MotionArchiveIn& marchive) {}
};

}  // end namespace motion

#endif
