#ifndef MOTION_MODALDAMPING_H
#define MOTION_MODALDAMPING_H

#include "motion/modal/ApiModal.h"
#include "motion/physics/Assembly.h"
#include <complex>

namespace motion {
namespace modal {

// forward reference
class MotionModalAssembly;

/// 基类 for damping models of modal reduced assemblies.
/// Children classes provide specialized damping models.
/// These classes are used as arguments in MotionModalAssembly::SwitchModalReductionON(...) to define
/// which approach is used in order to build the damping matrix for the modal-reduced assembly.
class MotionApiModal MotionModalDamping {
public:
    virtual ~MotionModalDamping() {};

    // child class inherits this. They must 计算 reduced R. 
    virtual void ComputeR(MotionModalAssembly& assembly,
        const MotionMatrixDynamic<>& modal_M, 
        const MotionMatrixDynamic<>& modal_K, 
        const MotionMatrixDynamic<>& Psi, 
        MotionMatrixDynamic<>& modal_R) const = 0;
};

/// 类： no damping model
class MotionApiModal MotionModalDampingNone : public MotionModalDamping {
public:
    virtual void ComputeR(MotionModalAssembly& assembly, 
        const MotionMatrixDynamic<>& modal_M, 
        const MotionMatrixDynamic<>& modal_K, 
        const MotionMatrixDynamic<>& Psi, 
        MotionMatrixDynamic<>& modal_R)  const {

        modal_R.setZero(modal_M.rows(), modal_M.cols());
    }
};

/// 类： simple Rayleigh damping model
///     R^ = alpha*M^ + beta*K^ 
/// where M^ and K^ are the reduced matrices, both for boundary nodes and modal coords.
class MotionApiModal MotionModalDampingRayleigh : public MotionModalDamping {
public:
    /// Construct from the two coefficients in  R^ = alpha*M^ + beta*K^ 
    MotionModalDampingRayleigh(double malpha, double mbeta) : alpha(malpha), beta(mbeta) {};
    double alpha = 0;
    double beta = 0;

    virtual void ComputeR(MotionModalAssembly& assembly, 
        const MotionMatrixDynamic<>& modal_M, 
        const MotionMatrixDynamic<>& modal_K, 
        const MotionMatrixDynamic<>& Psi, 
        MotionMatrixDynamic<>& modal_R) const {

        modal_R = alpha * modal_M + beta * modal_K;
    }
};

/// 类： setting the damping via N damping factors z_i of the internal mode coordinates.
///  R^ = [Rbb Rbm ]     
///       [Rmb Rmm ]    
/// with Rmm=diag { 2 z_1 w_1, 2 z_2 w_2, ..., 2 z_i w_i },  Rbb= 0,  Rbm = 0, Rmb = 0.
/// Note that for boundary nodes, zero damping is used.
class MotionApiModal MotionModalDampingFactorRmm : public MotionModalDamping {
public:
    /// Construct from the z_i in coefficients in  Rmm=diag { 2 z_1 w_1, 2 z_2 w_2, ..., 2 z_i w_i } 
    MotionModalDampingFactorRmm(MotionVectorDynamic<> factors) : damping_factors(factors) {};
    
    MotionVectorDynamic<> damping_factors;

    virtual void ComputeR(MotionModalAssembly& assembly,
        const MotionMatrixDynamic<>& modal_M,
        const MotionMatrixDynamic<>& modal_K,
        const MotionMatrixDynamic<>& Psi,
        MotionMatrixDynamic<>& modal_R) const;
};

/// 类： setting the damping via N damping factors z_i of the internal mode coordinates
/// and alpha-beta Rayleigh damping for the boundary nodes, assuming 
///  R^ = [Rbb Rbm ]     
///       [Rmb Rmm ]    
/// with Rmm=diag { 2 z_1 w_1, 2 z_2 w_2, ..., 2 z_i w_i },  
/// Rbb= alpha*Mbb + beta*Kbb,  Rbm = 0, Rmb = 0.
class MotionApiModal MotionModalDampingFactorRayleigh : public MotionModalDampingFactorRmm {
public:
    /// Construct from the z_i in coefficients in  Rmm=diag { 2 z_1 w_1, 2 z_2 w_2, ..., 2 z_i w_i } 
    /// for modes, and from alpha-beta Rayleight coefficients for boundary nodes
    MotionModalDampingFactorRayleigh(MotionVectorDynamic<> factors, double malpha, double mbeta) : 
        MotionModalDampingFactorRmm(factors), alpha(malpha), beta(mbeta) {};

    virtual void ComputeR(MotionModalAssembly& assembly,
        const MotionMatrixDynamic<>& modal_M,
        const MotionMatrixDynamic<>& modal_K,
        const MotionMatrixDynamic<>& Psi,
        MotionMatrixDynamic<>& modal_R) const;

    double alpha;
    double beta;
};

/// 类： setting the damping via N damping factors z_i for all the modes
/// of the subassembly, where assembly n.modes = (boundary coords+internal modes)
///  R^ = V'^-1 * Dd * V^-1  
/// with Dd=diag { 2 z_1 w_1, 2 z_2 w_2, ..., 2 z_i w_i },  
/// and V = eigenvectors of (M^, K^). Note there can be more z_i than in the case of
/// MotionModalDampingFactorRmm, ex. if one has 2 dynamic modes and 6 static modes, here you can have 8 z_i. 
class MotionApiModal MotionModalDampingFactorAssembly : public MotionModalDamping {
public:
    /// Construct from the z_i in coefficients in  Rmm=diag { 2 z_1 w_1, 2 z_2 w_2, ..., 2 z_i w_i } 
    /// for modes, and from alpha-beta Rayleight coefficients for boundary nodes
    MotionModalDampingFactorAssembly(MotionVectorDynamic<> factors) : damping_factors(factors) {}

    virtual void ComputeR(MotionModalAssembly& assembly,
        const MotionMatrixDynamic<>& modal_M,
        const MotionMatrixDynamic<>& modal_K,
        const MotionMatrixDynamic<>& Psi,
        MotionMatrixDynamic<>& modal_R) const;

    MotionVectorDynamic<> damping_factors;
};


/// 类： damping as reduction of the original damping matrix via the eigenvectors of the undamped assembly, 
/// i.e. the same eigenvectors used for reducing M and K as M^ = Psi'*M*Psi etc, as:
///    R^ = Psi'*R*Psi  
/// where Psi contains static and real-valued eigenmodes of the undamped assembly. Simple but not always good. 
class MotionApiModal MotionModalDampingReductionR : public MotionModalDamping {
public:
    /// Constructor for most cases, where you want to use the R matrix of the (not reduced) assembly.
    MotionModalDampingReductionR(MotionModalAssembly& massembly);

    /// Constructor for the case where you want to pass an R matrix from an external source: R=Rcustom.
    /// The Rcustom matrix must be of proper size, a square matrix of size (n_boundary_coords_w + n_internal_coords_w)
    MotionModalDampingReductionR(MotionSparseMatrix& Rcustom) {
        full_R = Rcustom;  
    }

    virtual void ComputeR(MotionModalAssembly& assembly,
        const MotionMatrixDynamic<>& modal_M,
        const MotionMatrixDynamic<>& modal_K,
        const MotionMatrixDynamic<>& Psi,
        MotionMatrixDynamic<>& modal_R) const {

        modal_R = Psi.transpose() * full_R * Psi;
    }

    MotionSparseMatrix full_R;
};


/// 类： damping defined with an user-defined matrix that could be obtained via external
/// tools such as Matlab or FEA. This is the most generic case.
///    R^ = Rcustom  
/// where Rcustom is a square matrix of size (n_boundary_coords_w + n_modes_coords_w)
class MotionApiModal MotionModalDampingCustom : public MotionModalDamping {
public:
    /// Constructor where you pass a custom damping matrix Rcustom, related to the coordinates of the already reduced assembly. 
    /// The Rcustom matrix must be of proper size, i.e. a square matrix of size (n_boundary_coords_w + n_modes_coords_w)
    MotionModalDampingCustom(MotionSparseMatrix& Rcustom) {
        reduced_R = Rcustom;
    }

    virtual void ComputeR(MotionModalAssembly& assembly,
        const MotionMatrixDynamic<>& modal_M,
        const MotionMatrixDynamic<>& modal_K,
        const MotionMatrixDynamic<>& Psi,
        MotionMatrixDynamic<>& modal_R) const {

        modal_R = reduced_R;
    }

    MotionSparseMatrix reduced_R;
};





}  // end namespace modal

}  // end namespace motion

#endif
