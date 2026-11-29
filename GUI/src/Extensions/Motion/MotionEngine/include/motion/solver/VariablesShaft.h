#ifndef MOTION_VARIABLESSHAFT_H
#define MOTION_VARIABLESSHAFT_H

#include "motion/solver/Variables.h"

namespace motion {

class MotionShaft;

/// Specialized class for representing a 1-DOF item for a system, that is
/// a shaft, with inertia and associated variable (rotational speed)

class MotionApi MotionVariablesShaft : public MotionVariables {
  private:
    MotionShaft* m_shaft;      ///< associated shaft element
    double m_inertia;      ///< shaft inertia
    double m_inv_inertia;  ///< inverse of shaft inertia value

  public:
    MotionVariablesShaft() : MotionVariables(1), m_shaft(NULL), m_inertia(1), m_inv_inertia(1) {}
    virtual ~MotionVariablesShaft() {}

    /// Assignment operator: copy from other object
    MotionVariablesShaft& operator=(const MotionVariablesShaft& other);

    /// The number of scalar variables in the vector qb
    /// (dof=degrees of freedom)
    virtual int Get_ndof() const override { return 1; }

    /// 获取 inertia associated with rotation of the shaft
    double GetInertia() const { return m_inertia; }

    /// 获取 inverse of the inertia associated with rotation of the shaft
    double GetInvInertia() const { return m_inv_inertia; }

    /// 设置 inertia associated with rotation of the shaft
    void SetInertia(double inertia);

    MotionShaft* GetShaft() { return m_shaft; }
    void SetShaft(MotionShaft* shaft) { m_shaft = shaft; }

    /// Computes the product of the inverse mass matrix by a
    /// vector, and set in result: result = [invMb]*vect
    virtual void Compute_invMb_v(MotionVectorRef result, MotionVectorConstRef vect) const override;

    /// Computes the product of the inverse mass matrix by a
    /// vector, and increment result: result += [invMb]*vect
    virtual void Compute_inc_invMb_v(MotionVectorRef result, MotionVectorConstRef vect) const override;

    /// Computes the product of the mass matrix by a
    /// vector, and set in result: result = [Mb]*vect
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
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override {
        // version number
        marchive.VersionWrite<MotionVariablesShaft>();
        // serialize parent class
        MotionVariables::ArchiveOUT(marchive);
        // serialize all member data:
        marchive << MOTION_NVP(m_inertia);
    }

    /// Method to allow de-serialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override {
        // version number
        /*int version =*/ marchive.VersionRead<MotionVariablesShaft>();
        // deserialize parent class
        MotionVariables::ArchiveIN(marchive);
        // stream in all member data:
        marchive >> MOTION_NVP(m_inertia);
        SetInertia(m_inertia);
    }
};

}  // end namespace motion

#endif
