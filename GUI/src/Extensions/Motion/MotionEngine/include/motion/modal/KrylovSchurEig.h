#ifndef MOTION_KRYLOVSCHUREIG_H
#define MOTION_KRYLOVSCHUREIG_H

#include "motion/modal/ApiModal.h"
#include "motion/core/Matrix.h"
#include "motion/solver/DirectSolverLS.h"
#include "motion/solver/DirectSolverLScomplex.h"
#include <complex>

namespace motion {
namespace modal {


/// Generic A*x callback.
/// Inherit from this class to define how to compute A*x
class MotionApiModal callback_Ax {
public:
    // Inherit this. It must compute A*x. How A is stored (full, sparse, factorised, etc. ) is up to you.
    virtual void compute(MotionVectorDynamic<std::complex<double>>& A_x,    ///< output: result of A*x. Assume already sized.
        const MotionVectorDynamic<std::complex<double>>& x          ///< input:  x in A*x
    ) {};

    virtual ~callback_Ax() {};
};


//
// Ready-to-use callbacks for the most relevant cases: sparse matrices, generalized, shift&invert:
//

/// The callback to be used for "A*x"  where for shift&invert is: A = (As - sigma Bs)/Bs , 
/// so A*x = (As - sigma Bs)/(Bs*x), just like a linear system with coefficient matrix (As - sigma Bs) and known rhs  Bs*x
/// 
class MotionApiModal callback_Ax_sparse_shiftinvert : public callback_Ax {
    public:
    callback_Ax_sparse_shiftinvert(
            const motion::MotionSparseMatrix& mA,
            const motion::MotionSparseMatrix& mB,
            double shift,
            MotionDirectSolverLS* mlinear_solver = 0   ///< optional direct 求解器/factorization. Default is MotionSolverSparseQR
        );

	~callback_Ax_sparse_shiftinvert();

	void compute(motion::MotionVectorDynamic<std::complex<double>>& A_x,     ///< output: result of A*x
		const motion::MotionVectorDynamic<std::complex<double>>& x  ///< input:  x in A*x
	) override;

	MotionDirectSolverLS* linear_solver;
	motion::MotionSparseMatrix Bd;
	float default_solver;

    double sigma;
};

/// The callback to be used for "A*x"  where for shift&invert is: A = (As - sigma Bs)/Bs , with COMPLEX sigma shift,
/// so A*x = (As - sigma Bs)/(Bs*x), just like a linear system with coefficient matrix (As - sigma Bs) and known rhs  Bs*x
/// 
class MotionApiModal callback_Ax_sparse_complexshiftinvert : public callback_Ax {
    public:
    callback_Ax_sparse_complexshiftinvert(
            const motion::MotionSparseMatrix& mA,
            const motion::MotionSparseMatrix& mB,
            std::complex<double> shift,
            MotionDirectSolverLScomplex* mlinear_solver = 0  ///< optional direct 求解器/factorization. Default is MotionSolverSparseComplexQR
        );

    ~callback_Ax_sparse_complexshiftinvert();

    void compute(   motion::MotionVectorDynamic<std::complex<double>>& A_x,     ///< output: result of A*x
                    const motion::MotionVectorDynamic<std::complex<double>>& x  ///< input:  x in A*x
    ) override;

	MotionDirectSolverLScomplex* linear_solver;
    Eigen::SparseMatrix<std::complex<double>, Eigen::ColMajor> Bd;
	float default_solver;
    std::complex<double> sigma;
};



/// Compute (complex) eigenvalues and eigenvectors
/// using the Krylov-Schur algorithm. 
/// Adapted from Matlab code at  https://github.com/dingxiong/KrylovSchur
/// Use one of the motion::modal::callback_Ax provided above depending on the type
/// of problem that you must solve.

class  MotionApiModal MotionKrylovSchurEig  {
public:
    
    // Construct and compute results, returned in v and eig.
    MotionKrylovSchurEig(
        MotionMatrixDynamic<std::complex<double>>& v,   ///< output matrix with eigenvectors as columns, will be resized 
        MotionVectorDynamic<std::complex<double>>& eig, ///< output vector with eigenvalues (real part not zero if some damping), will be resized 
        bool& isC,									///< 0 = k-th eigenvalue is real, 1= k-th and k-th+1 are complex conjugate pairs
        bool& flag,									///< 0 = has converged, 1 = hasn't converged 
        int& nc,									///< number of converged eigenvalues
        int& ni,									///< number of used iterations
        callback_Ax* Ax_function,					///< 计算 A*x operation, assuming standard eigenvalue problem A*v=lambda*v. 
        MotionVectorDynamic<std::complex<double>>& v1,  ///< initial approx of eigenvector, or random
        const int n,								///< size of A
        const int k,								///< number of needed eigenvalues
        const int m,								///< Krylov restart threshold (largest dimension of krylov subspace)
        const int maxIt,							///< max iteration number
        const double tol							///< tolerance
    );
};


}  // end namespace modal

}  // end namespace motion

#endif
