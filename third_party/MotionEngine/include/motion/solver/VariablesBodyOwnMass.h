#ifndef MOTION_VARIABLESBODYOWNMASS_H
#define MOTION_VARIABLESBODYOWNMASS_H

#include "motion/solver/VariablesBody.h"

namespace motion {

/// Specialized class for representing a 6-DOF item for a system, that is a 3D rigid body, with mass matrix and
/// associate variables (a 6 element vector, ex.speed) Differently from the 'naive' implementation MotionVariablesGeneric,
/// here a full 6x6 mass matrix is not built, since only the 3x3 inertia matrix and the mass value are enough.

class MotionApi MotionVariablesBodyOwnMass : public MotionVariablesBody {
  private:
    MotionMatrix33<double> inertia;      ///< 3x3 inertia matrix
    double mass;                     ///< mass value
    MotionMatrix33<double> inv_inertia;  ///< inverse inertia matrix
    double inv_mass;                 ///< inverse of mass value

  public:
    MotionVariablesBodyOwnMass();
    virtual ~MotionVariablesBodyOwnMass() {}

    /// Assignment operator: copy from other object
    MotionVariablesBodyOwnMass& operator=(const MotionVariablesBodyOwnMass& other);

    /// 获取 mass associated with translation of body
    virtual double GetBodyMass() const override { return mass; }

    /// Access the 3x3 inertia matrix
    virtual MotionMatrix33<>& GetBodyInertia() override { return inertia; }
    virtual const MotionMatrix33<>& GetBodyInertia() const override { return inertia; }

    /// Access the 3x3 inertia matrix inverted
    virtual MotionMatrix33<>& GetBodyInvInertia() override { return inv_inertia; }
    virtual const MotionMatrix33<>& GetBodyInvInertia() const override { return inv_inertia; }

    /// 设置 inertia matrix
    void SetBodyInertia(const MotionMatrix33<>& minertia);

    /// 设置 mass associated with translation of body
    void SetBodyMass(const double mmass);

    /// Computes the product of the inverse mass matrix by a vector, and set in result: result = [invMb]*vect
    virtual void Compute_invMb_v(MotionVectorRef result, MotionVectorConstRef vect) const override;

    /// Computes the product of the inverse mass matrix by a vector, and increment result: result += [invMb]*vect
    virtual void Compute_inc_invMb_v(MotionVectorRef result, MotionVectorConstRef vect) const override;

    /// Computes the product of the mass matrix by a vector, and set in result: result = [Mb]*vect
    virtual void Compute_inc_Mb_v(MotionVectorRef result, MotionVectorConstRef vect) const override;

    /// Computes the product of the corresponding block in the system matrix (ie. the mass matrix) by 'vect', scale by
    /// c_a, and add to 'result'.
    /// NOTE: the 'vect' and 'result' vectors must already have the size of the total  variables&constraints in the
    /// system; the procedure will use the MotionVariable offsets (that must be already updated) to know the indexes in
    /// result and vect.
    virtual void MultiplyAndAdd(MotionVectorRef result, MotionVectorConstRef vect, const double c_a) const override;

    /// Add the diagonal of the mass matrix scaled by c_a, to 'result'.
    /// NOTE: the 'result' vector must already have the size of system unknowns, ie the size of the total
    /// variables&constraints in the system; the procedure will use the MotionVariable offset (that must be already updated)
    /// as index.
    virtual void DiagonalAdd(MotionVectorRef result, const double c_a) const override;

    /// Build the mass matrix (for these variables) scaled by c_a, storing
    /// it in 'storage' sparse matrix, at given column/row offset.
    /// Note, most iterative 求解器s don't need to know mass matrix explicitly.
    /// Optimized: doesn't fill unneeded elements except mass and 3x3 inertia.
    virtual void Build_M(MotionSparseMatrix& storage, int insrow, int inscol, const double c_a) override;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;
};

}  // end namespace motion

#endif
