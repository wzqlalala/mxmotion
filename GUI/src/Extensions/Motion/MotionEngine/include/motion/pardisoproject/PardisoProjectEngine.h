#ifndef MOTION_PARDISOPROJECTENGINE_H
#define MOTION_PARDISOPROJECTENGINE_H

#include "motion/core/Matrix.h"
#include "motion/pardisoproject/ApiPardisoProject.h"


namespace motion {

/// @addtogroup pardisoproject_module
/// @{

/// Wrapper class for the PardisoProject direct linear solver.
/// This solver is not appropriate for VI and complementarity problems.
/// \warning {[WARNING for DEVELOPERS]: please consider that the solver does not handle C-like arrays so the matrices have to be set to one-indexed format manually.
/// Appropriate instructions have been put to avoid passing back the matrix in one-indexed state when not possible}

class MotionApiPardisoProject MotionPardisoProjectEngine {
  public:
    enum parproj_SYM {
        STRUCTURAL_SYMMETRIC = 1, ///< real and structurally symmetric, supernode pivoting
        SYMMETRIC_POSDEF = 2, ///< real and symmetric positive definite
        SYMMETRIC_GENERAL = -2, ///< real and symmetric indefinite, diagonal or Bunch-Kaufman pivoting
        UNSYMMETRIC = 11 ///< real and nonsymmetric, complete supernode pivoting
    };

    enum parproj_PHASE {
        END = -1,
        ANALYZE = 11,
        ANALYZE_FACTORIZE = 12,
        FACTORIZE = 22,
        SOLVE = 33,
        FACTORIZE_SOLVE = 23,
        COMPLETE = 13,
        SELECTED_INVERSION = -22
    };

    MotionPardisoProjectEngine(parproj_SYM symmetry);
    ~MotionPardisoProjectEngine();

    /// 设置 problem matrix and the right-hand side.
    void SetProblem(const MotionSparseMatrix& Z, MotionVectorRef rhs, MotionVectorRef sol);

    /// 设置 problem matrix.
    void SetMatrix(const MotionSparseMatrix& Z, bool isZeroIndexed = true);
    void SetMatrix(int n, int *ia, int *ja, double *a, bool isZeroIndexed = true);

    /// 设置一个 new value for symmetry. \warning{This function triggers a Reinit()}
    void SetMatrixSymmetry(parproj_SYM symmetry);

    /// 设置 right-hand side vector.
    /// Note that it is the caller's responsibility to ensure that the size is appropriate.
    void SetRhsVector(MotionVectorRef b);
    void SetRhsVector(double* b);

    /// 设置 solution vector.
    /// Note that it is the caller's responsibility to ensure that the size is appropriate.
    void SetSolutionVector(MotionVectorRef x);
    void SetSolutionVector(double* x);

    /// Submit job to PardisoProject.
    int PardisoProjectCall(parproj_PHASE job_call);

    /// Check if the input matrix is in the appropriate form.
    int CheckMatrix(bool print=true);

    /// Check if the rhs vector is in the appropriate form.
    int CheckRhsVectors(bool print=true);

    /// Check if the input matrix has appropriate properties.
    int CheckMatrixStats(bool print=true);

    /// 返回 value of the i-th IPARM coefficient; consider that is in zero-indexed format.
    int GetIPARM(int id) const { return iparm[id]; };
    /// 设置 value of the i-th IPARM coefficient; consider that is in zero-indexed format.
    void SetIPARM(int id, int val){ iparm[id] = val; };

    /// 返回 value of the i-th DPARM coefficient; consider that is in zero-indexed format.
    double GetDPARM(int id) const { return dparm[id]; };
    /// 设置 value of the i-th DPARM coefficient; consider that is in zero-indexed format.
    void SetDPARM(int id, int val){ dparm[id] = val; };

    /// 返回 value of the error flag.
    int GetLastError() {return error;};

    /// 设置 index of the underlying arrays to zero-indexed.
    void SetZeroIndexedFormat();
    /// 设置 index of the underlying arrays to one-indexed.
    void SetOneIndexedFormat();

    /// 设置 solver type. \p directsparse = true for direct sparse solver, false for multi-recursive iterative solver.  \warning{This function triggers a Reinit()}
    void SetSolverType(bool directsparse = true);

    /// Reinitialize the solver (e.g. when a new symmetry option is set)
    void Reinit();

    /// 设置 message level verbosity (0: no messages, 1:print stats). (Default: 0)
    void SetMessageLevel(int msglvl);

    /// 设置 maximum number of numerical factorizations.
    void SetMaxNumericalFactorization(int maxfct){ maxfct = maxfct; };

    /// 设置 maximum number of numerical factorizations.
    void GetSchurComplement(MotionSparseMatrix& Z, int nrows);

  protected:
    /// Shift the matrix indeces of the internal matrix arrays of a value of \p val
    void shiftMatrixIndices(int* ext_ia, int* ext_ja, double* ext_a, int ext_n, int val, bool isOneIndexed);

    /// Shift the matrix indeces of a value of \p val
    void shiftInternalMatrixIndices(int val);

    /// Get internal arrays of sparse matrix
    bool getMatrixInternalArrays(MotionSparseMatrix& sparseMat, int** ext_ia, int** ext_ja, double** ext_a);

  private:

    bool matOneIndexedFormat = false;

    /* RHS and solution vectors. */
    double   *b, *x;
    int      nrhs = 1;          /* Number of right hand sides. */

    /* Internal solver memory pointer pt,                  */
    /* 32-bit: int pt[64]; 64-bit: long int pt[64]         */
    /* or void *pt[64] should be OK on both architectures  */ 
    void     *pt[64];

    /* Pardiso control parameters. */
    int      iparm[64];
    double   dparm[64];
    int      solver = 0;            /* Solver type: 0: sparse direct solver; 1: multi-recursive iterative solver*/
    int      maxfct = 1;            /* Maximum number of numerical factorizations in memory.*/
    int      mnum = 1;              /* Which factorization to use. */
    int      error = 0;             /* Initialize error flag */
    int      msglvl = 0;            /* Print statistical information  */

    /* Number of processors. */
    int      num_procs;

    /* Auxiliary variables. */
    char    *var;
    int      i;

    double   ddum;              /* Double dummy */
    int      idum;              /* Integer dummy. */
    
    // Matrix variables
    int    n = 0;
    int    *ia;
    int    *ja;
    double  *a;

    parproj_SYM symmetry;

};

/// @} pardisoproject_module

}  // end of namespace motion

#endif
