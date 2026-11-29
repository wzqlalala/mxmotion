#ifndef MOTION_EIGENVALUESOLVER_H
#define MOTION_EIGENVALUESOLVER_H

#include "motion/modal/ApiModal.h"
#include "motion/core/Matrix.h"
#include <complex>

namespace motion {

// Forward references
class MotionDirectSolverLScomplex;
class MotionDirectSolverLS;
    
namespace modal {



/// Class for passing basic settings to the Solve() function of the various 求解器s 
class MotionApiModal MotionEigenvalueSolverSettings {
public:
    // parameter constructor: only the first parameter is mandatory 
    MotionEigenvalueSolverSettings(
        int m_nmodes,              ///< optional: n. of desired lower eigenvalues. If =0, return all eigenvalues.
        int max_iters = 500,       ///< upper limit for the number of iterations. If too low might not converge.
        double mtolerance = 1e-10, ///< tolerance for the iterative 求解器. 
        bool mverbose = false,     ///< turn to true to see some diagnostic.
        std::complex<double> msigma = 1e-5       ///< for shift&invert. Too small gives ill conditioning (no convergence). Too large misses rigid body modes.
    ) :
        n_modes(m_nmodes),
        max_iterations(max_iters),
        tolerance(mtolerance),
        verbose(mverbose),
        sigma(msigma)
    {};

    virtual ~MotionEigenvalueSolverSettings() {};

    int n_modes = 10;
    double tolerance = 1e-10;   ///< tolerance for the iterative 求解器. 
    std::complex<double> sigma = 1e-5;        ///< for shift&invert. Too small gives ill conditioning (no convergence). Too large misses rigid body modes.
    int max_iterations = 500;   ///< upper limit for the number of iterations. If too low might not converge.
    bool verbose = false;       ///< turn to true to see some diagnostic.
};

//---------------------------------------------------------------------------------------------



/// Base interface class for eigen求解器s for the undamped
/// constrained generalized problem (-wsquare*M + K)*x = 0  s.t. Cq*x = 0
/// Children classes can implement this in different ways, overridding Solve()
class MotionApiModal MotionGeneralizedEigenvalueSolver {
public:
    virtual ~MotionGeneralizedEigenvalueSolver() {};

    /// Solve the constrained eigenvalue problem (-wsquare*M + K)*x = 0 s.t. Cq*x = 0
    /// If n_modes=0, return all eigenvalues, otherwise only the first lower n_modes. 
    virtual bool Solve(
        const MotionSparseMatrix& M,  ///< input M matrix, n_v x n_v
        const MotionSparseMatrix& K,  ///< input K matrix, n_v x n_v  
        const MotionSparseMatrix& Cq, ///< input Cq matrix of constraint jacobians, n_c x n_v
        MotionMatrixDynamic<std::complex<double>>& V,    ///< output matrix n x n_v with eigenvectors as columns, will be resized
        MotionVectorDynamic<std::complex<double>>& eig,  ///< output vector with n eigenvalues, will be resized.
        MotionVectorDynamic<double>& freq,  ///< output vector with n frequencies [Hz], as f=w/(2*PI), will be resized.
        MotionEigenvalueSolverSettings settings = 0   ///< optional: settings for the 求解器, or n. of desired lower eigenvalues. If =0, return all eigenvalues.
    ) const = 0;
};

/// Solves the undamped constrained eigenvalue problem with the Krylov-Schur iterative method.
/// This is an efficient method to compute only the lower n modes, ex. when there are so many degreees of 
/// freedom that it would make a full solution impossible.
/// It uses an iterative method and it exploits the sparsity of the matrices.
class MotionApiModal MotionGeneralizedEigenvalueSolverKrylovSchur : public MotionGeneralizedEigenvalueSolver {
public:
    virtual ~MotionGeneralizedEigenvalueSolverKrylovSchur() {};

    /// Solve the constrained eigenvalue problem (-wsquare*M + K)*x = 0 s.t. Cq*x = 0
    /// If n_modes=0, return all eigenvalues, otherwise only the first lower n_modes. 
    virtual bool Solve(
        const MotionSparseMatrix& M,  ///< input M matrix, n_v x n_v
        const MotionSparseMatrix& K,  ///< input K matrix, n_v x n_v  
        const MotionSparseMatrix& Cq, ///< input Cq matrix of constraint jacobians, n_c x n_v
        MotionMatrixDynamic<std::complex<double>>& V,    ///< output matrix n x n_v with eigenvectors as columns, will be resized
        MotionVectorDynamic<std::complex<double>>& eig,  ///< output vector with n eigenvalues, will be resized.
        MotionVectorDynamic<double>& freq,  ///< output vector with n frequencies [Hz], as f=w/(2*PI), will be resized.
        MotionEigenvalueSolverSettings settings = 0   ///< optional: settings for the 求解器, or n. of desired lower eigenvalues. If =0, return all eigenvalues.
    ) const override;

};

/// Solves the undamped constrained eigenvalue problem with the Lanczos iterative method. 
/// It assumes that K and M matrices are symmetric, hence a real eigenvalue problem.
/// This is an efficient method to compute only the lower n modes, ex. when there are so many degreees of 
/// freedom that it would make a full solution impossible.
/// It uses an iterative method and it exploits the sparsity of the matrices.
class MotionApiModal MotionGeneralizedEigenvalueSolverLanczos : public MotionGeneralizedEigenvalueSolver {
public:
    virtual ~MotionGeneralizedEigenvalueSolverLanczos() {};

    /// Solve the constrained eigenvalue problem (-wsquare*M + K)*x = 0 s.t. Cq*x = 0
    /// If n_modes=0, return all eigenvalues, otherwise only the first lower n_modes. 
    virtual bool Solve(
        const MotionSparseMatrix& M,  ///< input M matrix, n_v x n_v
        const MotionSparseMatrix& K,  ///< input K matrix, n_v x n_v  
        const MotionSparseMatrix& Cq, ///< input Cq matrix of constraint jacobians, n_c x n_v
        MotionMatrixDynamic<std::complex<double>>& V,    ///< output matrix n x n_v with eigenvectors as columns, will be resized
        MotionVectorDynamic<std::complex<double>>& eig,  ///< output vector with n eigenvalues, will be resized.
        MotionVectorDynamic<double>& freq,  ///< output vector with n frequencies [Hz], as f=w/(2*PI), will be resized.
        MotionEigenvalueSolverSettings settings = 0   ///< optional: settings for the 求解器, or n. of desired lower eigenvalues. If =0, return all eigenvalues.
    ) const  override;

};


//---------------------------------------------------------------------------------------------


/// 类： computing eigenvalues/eigenvectors for the undamped constrained system.
/// It dispatches the settings to some 求解器 of MotionGeneralizedEigenvalueSolver class.
/// It handles multiple runs of the 求解器 if one wants to find specific ranges of frequencies.
/// Finally it guarantees that eigenvalues are sorted in the appropriate order of increasing frequency.
class MotionApiModal MotionModalSolveUndamped {
public:
    struct MotionFreqSpan {
    public:
        int nmodes = 1;
        double freq = 1e-5;
    };

    /// Constructor for the case of N lower modes.
    /// Ex.
    ///  MotionModalSolveUndamped(7);
    /// finds first 7 lowest modes, using default settings (i.e. the MotionGeneralizedEigenvalueSolverLanczos).
    /// Ex. 
    ///  MotionModalSolveUndamped(5, 1e-5, 500, 1e-10, false, MotionGeneralizedEigenvalueSolverKrylovSchur());
    /// finds first 5 lowest modes using the MotionGeneralizedEigenvalueSolverKrylovSchur() 求解器.
    MotionModalSolveUndamped(
        int n_lower_modes,         ///< n of lower modes
        double base_freq = 1e-5,   ///< frequency to whom the nodes are clustered. Use 1e-5 to get n lower modes. As sigma in shift&invert, as: sigma = -pow(base_freq * MOTION_2PI, 2). Too small gives ill conditioning (no convergence). Too large misses rigid body modes.
        int max_iters = 500,       ///< upper limit for the number of iterations. If too low might not converge.
        double mtolerance = 1e-10, ///< tolerance for the iterative 求解器. 
        bool mverbose = false,     ///< turn to true to see some diagnostic.
        const MotionGeneralizedEigenvalueSolver& asolver = MotionGeneralizedEigenvalueSolverLanczos() /// 求解器 to use (default Lanczos)
    ) :
        freq_spans({ {n_lower_modes, base_freq } }),
        max_iterations(max_iters),
        tolerance(mtolerance),
        verbose(mverbose),
        msolver(asolver)
    {};

    /// Constructor for the case of multiple spans of frequency analysis
    /// ex. MotionModalSolveUndamped({{10,1e-5,},{5,40}} , 500) ;
    /// finds first 10 lower modes, then 5 modes closest to 40 Hz, etc., using
    /// multiple runs of the 求解器. Closest mean that some could be higher than 40Hz,
    /// others can be lower.
    /// Another example: suppose you want the 5 lowest modes, then you also are
    /// interested in 1 high frequency mode whose frequency is already know approximately, 
    /// ex. 205 Hz, then you can do MotionModalSolveUndamped({{5,1e-5,},{1,205}}, ...).
    /// Note about overlapping ranges: if n-th run finds frequencies up to X Hz, and the (n+1)-th run finds some
    /// frequency with Y Hz where Y < X, then such Y mode(s) is discarded. 
    MotionModalSolveUndamped(
        std::vector< MotionFreqSpan > mfreq_spans, ///< vector of {nmodes,freq}_i , will provide first nmodes_i starting at freq_i per each i vector entry
        int max_iters = 500,       ///< upper limit for the number of iterations. If too low might not converge.
        double mtolerance = 1e-10, ///< tolerance for the iterative 求解器. 
        bool mverbose = false,     ///< turn to true to see some diagnostic.
        const MotionGeneralizedEigenvalueSolver& asolver = MotionGeneralizedEigenvalueSolverLanczos() /// 求解器 to use (default Lanczos)
    ) :
        freq_spans(mfreq_spans),
        max_iterations(max_iters),
        tolerance(mtolerance),
        verbose(mverbose),
        msolver(asolver)
    {};

    virtual ~MotionModalSolveUndamped() {};

    /// Solve the constrained eigenvalue problem (-wsquare*M + K)*x = 0 s.t. Cq*x = 0
    /// 返回 n. of found modes, where n is not necessarily n_lower_modes (or the sum of MotionFreqSpan::nmodes if multiple spans) 
    virtual int Solve(
        const MotionSparseMatrix& M,  ///< input M matrix, n_v x n_v
        const MotionSparseMatrix& K,  ///< input K matrix, n_v x n_v  
        const MotionSparseMatrix& Cq, ///< input Cq matrix of constraint jacobians, n_c x n_v
        MotionMatrixDynamic<std::complex<double>>& V,    ///< output matrix n x n_v with eigenvectors as columns, will be resized
        MotionVectorDynamic<std::complex<double>>& eig,  ///< output vector with n eigenvalues, will be resized.
        MotionVectorDynamic<double>& freq   ///< output vector with n frequencies [Hz], as f=w/(2*PI), will be resized.
    ) const;


    std::vector< MotionFreqSpan > freq_spans;
    double tolerance = 1e-10;   ///< tolerance for the iterative 求解器. 
    int max_iterations = 500;   ///< upper limit for the number of iterations. If too low might not converge.
    bool verbose = false;       ///< turn to true to see some diagnostic.
    const MotionGeneralizedEigenvalueSolver& msolver; 
};



//---------------------------------------------------------------------------------------------
//---------------------------------------------------------------------------------------------



/// Base interface class for eigen求解器s for the damped dynamic problem 
/// ie. the quadratic eigenvalue problem  (lambda^2*M + lambda*R + K)*x = 0
/// also (-w^2*M + i*w*R + K)*x = 0,  with complex w (where w.length() = undamped nat.freq)
/// Children classes can implement this in different ways, overridding Solve()
class MotionApiModal MotionQuadraticEigenvalueSolver {
public:
    virtual ~MotionQuadraticEigenvalueSolver() {};

    /// Solve the quadratic eigenvalue problem (lambda^2*M + lambda*R + K)*x = 0 s.t. Cq*x = 0
    /// If n_modes=0, return all eigenvalues, otherwise only the first lower n_modes. 
    virtual bool Solve(
        const MotionSparseMatrix& M,  ///< input M matrix
        const MotionSparseMatrix& R,  ///< input R matrix
        const MotionSparseMatrix& K,  ///< input K matrix
        const MotionSparseMatrix& Cq, ///< input Cq matrix of constraint jacobians
        MotionMatrixDynamic<std::complex<double>>& V,    ///< output matrix with eigenvectors as columns, will be resized
        MotionVectorDynamic<std::complex<double>>& eig,  ///< output vector with eigenvalues (real part not zero if some damping), will be resized
        MotionVectorDynamic<double>& freq,  ///< output vector with n undamped frequencies [Hz], as f=w/(2*PI), will be resized.
        MotionVectorDynamic<double>& damping_ratio,  ///< output vector with n damping rations r=damping/critical_damping.
        MotionEigenvalueSolverSettings settings = 0   ///< optional: settings for the 求解器, or n. of desired lower eigenvalues. If =0, return all eigenvalues.
    ) const = 0;
};

/// Solves the eigenvalue problem with a direct method: first does LU factorization of Cq jacobians
/// to find the null space, then solves the problem using the direct  Eigen::EigenSolver.
/// Note: since intermediate dense matrices are built, the performance is acceptable only for small-sized problems.
/// Note: since the method is direct, all eigenvalues are computed, regardless of n_modes, but only lower n_modes are returned.
class MotionApiModal MotionQuadraticEigenvalueSolverNullspaceDirect : public MotionQuadraticEigenvalueSolver {
public:
    virtual ~MotionQuadraticEigenvalueSolverNullspaceDirect() {};

    /// Solve the quadratic eigenvalue problem (lambda^2*M + lambda*R + K)*x = 0 s.t. Cq*x = 0
    /// If n_modes=0, return all eigenvalues, otherwise only the first lower n_modes. 
    virtual bool Solve(
        const MotionSparseMatrix& M, ///< input M matrix
        const MotionSparseMatrix& R, ///< input R matrix
        const MotionSparseMatrix& K, ///< input K matrix
        const MotionSparseMatrix& Cq,   ///< input Cq matrix of constraint jacobians
        MotionMatrixDynamic<std::complex<double>>& V,    ///< output matrix with eigenvectors as columns, will be resized
        MotionVectorDynamic<std::complex<double>>& eig,  ///< output vector with complex eigenvalues (real part not zero if some damping), will be resized
        MotionVectorDynamic<double>& freq,  ///< output vector with n frequencies [Hz], as f=w/(2*PI), will be resized.
        MotionVectorDynamic<double>& damping_ratio,  ///< output vector with n damping rations r=damping/critical_damping.
        MotionEigenvalueSolverSettings settings = 0   ///< optional: settings for the 求解器, or n. of desired lower eigenvalues. If =0, return all eigenvalues.
    ) const override;
};


/// Solves the eigenvalue problem with the Krylov-Schur iterative method.
/// This is an efficient method to compute only the lower n modes, ex. when there are so many degreees of 
/// freedom that it would make a full solution impossible.
/// It uses an iterative method and it exploits the sparsity of the matrices.
class MotionApiModal MotionQuadraticEigenvalueSolverKrylovSchur : public MotionQuadraticEigenvalueSolver {
public:
    /// Default: uses Eigen::SparseQR as factorization for the shift&invert, 
    /// otherwise pass a custom complex sparse 求解器 for faster factorization (ex. MotionSolverComplexPardisoMKL)
    MotionQuadraticEigenvalueSolverKrylovSchur(MotionDirectSolverLScomplex* mlinear_solver = 0);

    virtual ~MotionQuadraticEigenvalueSolverKrylovSchur() {};

    /// Solve the quadratic eigenvalue problem (lambda^2*M + lambda*R + K)*x = 0 s.t. Cq*x = 0
    /// Returns only the first lower n_modes. If n_modes=0, it return all eigenvalues (performance warning)
    virtual bool Solve(
        const MotionSparseMatrix& M, ///< input M matrix
        const MotionSparseMatrix& R, ///< input R matrix
        const MotionSparseMatrix& K, ///< input K matrix
        const MotionSparseMatrix& Cq,   ///< input Cq matrix of constraint jacobians
        MotionMatrixDynamic<std::complex<double>>& V,    ///< output matrix with eigenvectors as columns, will be resized
        MotionVectorDynamic<std::complex<double>>& eig,  ///< output vector with complex eigenvalues (real part not zero if some damping), will be resized
        MotionVectorDynamic<double>& freq,  ///< output vector with n frequencies [Hz], as f=w/(2*PI), will be resized.
        MotionVectorDynamic<double>& damping_ratio,  ///< output vector with n damping rations r=damping/critical_damping.
        MotionEigenvalueSolverSettings settings = 0   ///< optional: settings for the 求解器, or n. of desired lower eigenvalues. 
    ) const override;

    MotionDirectSolverLScomplex* linear_solver;
};





//---------------------------------------------------------------------------------------------


/// 类： computing eigenvalues/eigenvectors for the DAMPED constrained system.
/// It dispatches the settings to some 求解器 of MotionQuadraticEigenvalueSolver class.
/// It handles multiple runs of the 求解器 if one wants to find specific ranges of frequencies.
/// Finally it guarantees that eigenvalues are sorted in the appropriate order of increasing eigenvalue modulus.
class MotionApiModal MotionModalSolveDamped {
public:
    struct MotionFreqSpan {
    public:
        int nmodes = 1;
        double freq = 1e-5;
    };

    /// Constructor for the case of N lower modes.
    /// Ex.
    ///  MotionModalSolveDamped(7); 
    /// finds first 7 lowest damped modes, using default settings (i.e. the MotionQuadraticEigenvalueSolverNullspaceDirect 求解器).
    /// Ex. 
    ///  MotionModalSolveDamped(5, 1e-5, 500, 1e-10, false, MotionQuadraticEigenvalueSolverKrylovSchur()); 
    /// finds first 5 lowest damped modes using the MotionQuadraticEigenvalueSolverKrylovSchur() 求解器.
    MotionModalSolveDamped(
        int n_lower_modes,         ///< n of lower modes
        double base_freq = 1e-5,   ///< frequency to whom the nodes are clustered. Use 1e-5 to get n lower modes. As sigma in shift&invert, as: sigma = -pow(base_freq * MOTION_2PI, 2). Too small gives ill conditioning (no convergence). Too large misses rigid body modes.
        int max_iters = 500,       ///< upper limit for the number of iterations. If too low might not converge.
        double mtolerance = 1e-10, ///< tolerance for the iterative 求解器. 
        bool mverbose = false,     ///< turn to true to see some diagnostic.
        const MotionQuadraticEigenvalueSolver& asolver = MotionQuadraticEigenvalueSolverNullspaceDirect() /// 求解器 to use (default: direct, null-space based)
    ) :
        freq_spans({ {n_lower_modes, base_freq } }),
        max_iterations(max_iters),
        tolerance(mtolerance),
        verbose(mverbose),
        msolver(asolver)
    {};

    /// Constructor for the case of multiple spans of frequency analysis
    /// ex. MotionModalSolveDamped({{10,1e-5,},{5,40}} , 500);
    /// finds first 10 lower modes, then 5 modes closest to 40 Hz, etc., using
    /// multiple runs of the 求解器. Closest mean that some could be higher than 40Hz,
    /// others can be lower.
    /// Another example: suppose you want the 5 lowest modes, then you also are
    /// interested in 1 high frequency mode whose frequency is already know approximately, 
    /// ex. 205 Hz, then you can do MotionGeneralizedEigenvalueSolverGeneric({{5,1e-5,},{1,205}}, ...).
    /// Note about overlapping ranges: if n-th run finds frequencies up to X Hz, and the (n+1)-th run finds some
    /// frequency with Y Hz where Y < X, then such Y mode(s) is discarded. 
    MotionModalSolveDamped(
        std::vector< MotionFreqSpan > mfreq_spans, ///< vector of {nmodes,freq}_i , will provide first nmodes_i starting at freq_i per each i vector entry
        int max_iters = 500,       ///< upper limit for the number of iterations. If too low might not converge.
        double mtolerance = 1e-10, ///< tolerance for the iterative 求解器. 
        bool mverbose = false,     ///< turn to true to see some diagnostic.
        const MotionQuadraticEigenvalueSolver& asolver = MotionQuadraticEigenvalueSolverNullspaceDirect() /// 求解器 to use (default: direct, null-space based)
    ) :
        freq_spans(mfreq_spans),
        max_iterations(max_iters),
        tolerance(mtolerance),
        verbose(mverbose),
        msolver(asolver)
    {};

    virtual ~MotionModalSolveDamped() {};

    /// Solve the constrained eigenvalue problem (-wsquare*M + K)*x = 0 s.t. Cq*x = 0
    /// 返回 n. of found modes, where n is not necessarily n_lower_modes (or the sum of MotionFreqSpan::nmodes if multiple spans) 
    virtual int Solve(
        const MotionSparseMatrix& M,  ///< input M matrix, n_v x n_v
        const MotionSparseMatrix& R,  ///< input R matrix, n_v x n_v  
        const MotionSparseMatrix& K,  ///< input K matrix, n_v x n_v  
        const MotionSparseMatrix& Cq, ///< input Cq matrix of constraint jacobians, n_c x n_v
        MotionMatrixDynamic<std::complex<double>>& V,    ///< output matrix n x n_v with eigenvectors as columns, will be resized
        MotionVectorDynamic<std::complex<double>>& eig,  ///< output vector with n eigenvalues, will be resized.
        MotionVectorDynamic<double>& freq,               ///< output vector with n frequencies [Hz], as f=w/(2*PI), will be resized.
        MotionVectorDynamic<double>& damp_ratios         ///< output vector with n damping ratios, will be resized.
    ) const;


    std::vector< MotionFreqSpan > freq_spans;
    double tolerance = 1e-10;   ///< tolerance for the iterative 求解器. 
    int max_iterations = 500;   ///< upper limit for the number of iterations. If too low might not converge.
    bool verbose = false;       ///< turn to true to see some diagnostic.
    const MotionQuadraticEigenvalueSolver& msolver;
};





}  // end namespace modal

}  // end namespace motion

#endif
