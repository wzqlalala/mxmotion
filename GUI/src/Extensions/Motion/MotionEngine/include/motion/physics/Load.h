#ifndef MOTION_LOAD_H
#define MOTION_LOAD_H

#include "motion/physics/Loader.h"
#include "motion/physics/LoaderU.h"
#include "motion/physics/LoaderUV.h"
#include "motion/physics/LoaderUVW.h"
#include "motion/physics/Object.h"
#include "motion/solver/KblockGeneric.h"
#include "motion/solver/SystemDescriptor.h"
#include "motion/timestepper/State.h"

namespace motion {

/// 工具函数 class for storing jacobian matrices.
/// This is automatically managed by the MotionLoad, if needed
/// (ie. for stiff loads)

class MotionApi MotionLoadJacobians {
  public:
    MotionKblockGeneric KRM;        ///< sum of K,R,M, with pointers to sparse variables
    MotionMatrixDynamic<double> K;  ///< dQ/dx
    MotionMatrixDynamic<double> R;  ///< dQ/dv
    MotionMatrixDynamic<double> M;  ///< dQ/da
    bool dirty = true;
    MotionState cached_x;
    MotionStateDelta cached_w;
    MotionState scratch_x_inc;
    MotionStateDelta scratch_delta;
    MotionVectorDynamic<double> scratch_Q0;
    MotionVectorDynamic<double> scratch_Q1;

    /// Set references to the constrained objects, each of MotionVariables type,
    /// automatically creating/resizing K matrix if needed.
    void SetVariables(std::vector<MotionVariables*> mvariables);
};

// -----------------------------------------------------------------------------

/// 基类 for loads.
/// This class can be inherited to implement applied loads to bodies,
/// finite elements, etc.
/// A load is an object that might wrap one or more MotionLoader objects, whose
/// value is dependent.
/// It implements functionalities to perform automatic differentiation of
/// the load so it optionally can 计算 jacobian (the tangent stiffness
/// matrix of the load) that can be used in implicit integrators, statics, etc.

class MotionApi MotionLoadBase : public MotionObj {
  protected:
    MotionLoadJacobians* jacobians;

    void EnsureJacobiansEvaluated();

  public:
    MotionLoadBase();
    MotionLoadBase(const MotionLoadBase& other);

    virtual ~MotionLoadBase();

    /// 获取 number of DOFs affected by this load (position part)
    virtual int LoadGet_ndof_x() = 0;

    /// 获取 number of DOFs affected by this load (speed part)
    virtual int LoadGet_ndof_w() = 0;

    /// Gets all the current DOFs packed in a single vector (position part)
    virtual void LoadGetStateBlock_x(MotionState& mD) = 0;

    /// Gets all the current DOFs packed in a single vector (speed part)
    virtual void LoadGetStateBlock_w(MotionStateDelta& mD) = 0;

    /// Increment a packed state (ex. as obtained by LoadGetStateBlock_x()) by a given packed state-delta.
    /// Compute: x_new = x + dw. Ex. this is called by the BDF numerical differentiation routine that computes jacobian
    /// in the default ComputeJacobian() fallback, if not overriding ComputeJacobian() with an analytical form.
    virtual void LoadStateIncrement(const MotionState& x, const MotionStateDelta& dw, MotionState& x_new) = 0;

    /// Number of coordinates in the interpolated field, ex=3 for a
    /// tetrahedron finite element or a cable, = 1 for a thermal problem, etc.
    virtual int LoadGet_field_ncoords() = 0;

    /// Compute Q, the generalized load(s).
    /// Where Q is stored depends on children classes.
    /// Called automatically at each Update().
    virtual void ComputeQ(MotionState* state_x,      ///< state position to evaluate Q
                          MotionStateDelta* state_w  ///< state speed to evaluate Q
                          ) = 0;

    /// Compute the K=-dQ/dx, R=-dQ/dv , M=-dQ/da jacobians.
    /// If possible, override this with an analytical jacobian.
    /// Note the sign that is flipped because assuming Q a right hand side, and dQ/d... at left hand side!
    /// Called automatically at each Update().
    virtual void ComputeJacobian(MotionState* state_x,       ///< state position to evaluate jacobians
                                 MotionStateDelta* state_w,  ///< state speed to evaluate jacobians
                                 MotionMatrixRef mK,         ///< result -dQ/dx
                                 MotionMatrixRef mR,         ///< result -dQ/dv
                                 MotionMatrixRef mM          ///< result -dQ/da
                                 ) = 0;

    /// Access the jacobians (if any, i.e. if this is a stiff load)
    MotionLoadJacobians* GetJacobians() {
        EnsureJacobiansEvaluated();
        return this->jacobians;
    }

    /// Create the jacobian loads if needed, and also
    /// set the MotionVariables referenced by the sparse KRM block.
    virtual void CreateJacobianMatrices() = 0;

    /// Update: this is called at least at each time step.
    /// - It recomputes the generalized load Q vector(s)
    /// - It recomputes the jacobian(s) K,R,M in case of stiff load
    /// Q and jacobians assumed evaluated at the current state.
    /// Jacobian structures are automatically allocated if needed.
    virtual void Update(double time);

    /// Report if this is load is stiff. If so, InjectKRMmatrices will provide
    /// the jacobians of the load.
    virtual bool IsStiff() = 0;

    //
    // Functions for interfacing to the state bookkeeping and solver
    //

    /// Adds the internal loads Q (pasted at global nodes offsets) into
    /// a global vector R, multiplied by a scaling factor c, as
    ///   R += forces * c
    virtual void LoadIntLoadResidual_F(MotionVectorDynamic<>& R, double c) = 0;

    /// Increment a vector R with a term that has M multiplied a given vector w:
    ///    R += c*M*w   also  R += c*(-dQ/da)*w
    /// Not needed (ex. override to {} ) if no M is involved, ex. no inertial effects.
    virtual void LoadIntLoadResidual_Mv(MotionVectorDynamic<>& R,        ///< result: the R residual, R += c*M*v
                                        const MotionVectorDynamic<>& w,  ///< the w vector
                                        double c                     ///< scaling factor
                                        ) = 0;

    /// Tell to a system descriptor that there are item(s) of type
    /// MotionKblock in this object (for further passing it to a solver)
    virtual void InjectKRMmatrices(MotionSystemDescriptor& mdescriptor);

    /// Adds the current stiffness K and damping R and mass M matrices in encapsulated
    /// MotionKblock item(s), if any. The K, R, M matrices are added with scaling
    /// values Kfactor, Rfactor, Mfactor.
    virtual void KRMmatricesLoad(double Kfactor, double Rfactor, double Mfactor);
};

// -----------------------------------------------------------------------------

/// 类： a load acting on a single MotionLoadable item, via MotionLoader objects.
/// There are various MotionLoader interfaces ready to use, that can be used
/// as 'building blocks'. These are especially important for creating loads
/// that are distributed on surfaces, lines, volumes, since some MotionLoaders implement quadrature.
/// Create them as MotionLoad< MotionLoaderPressure > my_load(...); for example.

template <class Tloader>
class MotionLoad : public MotionLoadBase {
  public:
    Tloader loader;

    MotionLoad(std::shared_ptr<typename Tloader::type_loadable> mloadable) : loader(mloadable) {}

    virtual ~MotionLoad() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionLoad* Clone() const override { return new MotionLoad(*this); }

    virtual int LoadGet_ndof_x() override;
    virtual int LoadGet_ndof_w() override;
    virtual void LoadGetStateBlock_x(MotionState& mD) override;
    virtual void LoadGetStateBlock_w(MotionStateDelta& mD) override;
    virtual void LoadStateIncrement(const MotionState& x, const MotionStateDelta& dw, MotionState& x_new) override;
    virtual int LoadGet_field_ncoords() override;

    /// Compute Q, the generalized load.
    /// Q is stored in the wrapped MotionLoader.
    /// Called automatically at each Update().
    virtual void ComputeQ(MotionState* state_x,      ///< state position to evaluate Q
                          MotionStateDelta* state_w  ///< state speed to evaluate Q
                          ) override;

    /// Compute jacobians (default fallback).
    /// Uses a numerical differentiation for computing K, R, M jacobians, if stiff load.
    /// If possible, override this with an analytical jacobian.
    /// Compute the K=-dQ/dx, R=-dQ/dv , M=-dQ/da jacobians.
    /// Note the sign that is flipped because assuming Q a right hand side, and dQ/d... at left hand side!
    /// Called automatically at each Update().
    virtual void ComputeJacobian(MotionState* state_x,       ///< state position to evaluate jacobians
                                 MotionStateDelta* state_w,  ///< state speed to evaluate jacobians
                                 MotionMatrixRef mK,         ///< result -dQ/dx
                                 MotionMatrixRef mR,         ///< result -dQ/dv
                                 MotionMatrixRef mM          ///< result -dQ/da
                                 ) override;

    virtual void LoadIntLoadResidual_F(MotionVectorDynamic<>& R, double c) override;

    /// Default fallback: compute jacobians via ComputeJacobian(), then use  M=-dQ/da  to do R += c*M*w.
    /// If possible, override this to bypass jacobian computation, if analytical expression c*M*w is known.
    /// Not needed (ex. override to {} ) if no M is involved, ex. no inertial effects.
    virtual void LoadIntLoadResidual_Mv(MotionVectorDynamic<>& R,        ///< result: the R residual, R += c*M*w
                                        const MotionVectorDynamic<>& w,  ///< the w vector
                                        double c                     ///< scaling factor
                                        ) override;

    /// Default: load is stiff if the loader is stiff. Override if needed.
    virtual bool IsStiff() override { return loader.IsStiff(); }

    /// Create the jacobian loads if needed, and also
    /// set the MotionVariables referenced by the sparse KRM block.
    virtual void CreateJacobianMatrices() override;
};

// -----------------------------------------------------------------------------

/// Loads acting on a single MotionLoadable item.
/// Differently form MotionLoad, this does not use the MotionLoader interface,
/// so one must inherit from this and implement ComputeQ() directly.
/// The ComputeQ() must write the generalized forces Q into the "load_Q" vector of this object.

class MotionApi MotionLoadCustom : public MotionLoadBase {
  public:
    std::shared_ptr<MotionLoadable> loadable;
    MotionVectorDynamic<> load_Q;

    MotionLoadCustom(std::shared_ptr<MotionLoadable> mloadable);

    virtual ~MotionLoadCustom() {}

    virtual int LoadGet_ndof_x() override;
    virtual int LoadGet_ndof_w() override;
    virtual void LoadGetStateBlock_x(MotionState& mD) override;
    virtual void LoadGetStateBlock_w(MotionStateDelta& mD) override;
    virtual void LoadStateIncrement(const MotionState& x, const MotionStateDelta& dw, MotionState& x_new) override;
    virtual int LoadGet_field_ncoords() override;

    /// Compute jacobians (default fallback).
    /// Uses a numerical differentiation for computing K, R, M jacobians, if stiff load.
    /// If possible, override this with an analytical jacobian.
    /// Compute the K=-dQ/dx, R=-dQ/dv , M=-dQ/da jacobians.
    /// Note the sign that is flipped because assuming Q a right hand side, and dQ/d... at left hand side!
    /// Called automatically at each Update().
    virtual void ComputeJacobian(MotionState* state_x,       ///< state position to evaluate jacobians
                                 MotionStateDelta* state_w,  ///< state speed to evaluate jacobians
                                 MotionMatrixRef mK,         ///< result -dQ/dx
                                 MotionMatrixRef mR,         ///< result -dQ/dv
                                 MotionMatrixRef mM          ///< result -dQ/da
                                 ) override;

    virtual void LoadIntLoadResidual_F(MotionVectorDynamic<>& R, double c) override;

    /// Default fallback: compute jacobians via ComputeJacobian(), then use  M=-dQ/da  to do R += c*M*w.
    /// If possible, override this to bypass jacobian computation, if analytical expression c*M*w is known.
    /// Not needed (ex. override to {} ) if no M is involved, ex. no inertial effects.
    virtual void LoadIntLoadResidual_Mv(MotionVectorDynamic<>& R,        ///< result: the R residual, R += c*M*w
                                        const MotionVectorDynamic<>& w,  ///< the w vector
                                        double c                     ///< scaling factor
                                        ) override;

    /// Create the jacobian loads if needed, and also
    /// set the MotionVariables referenced by the sparse KRM block.
    virtual void CreateJacobianMatrices() override;

    /// Access the generalized load vector Q.
    virtual MotionVectorDynamic<>& GetQ() { return load_Q; }

  protected:
    void ComputeJacobianNumeric(MotionState* state_x, MotionStateDelta* state_w, bool compute_R);
};

// -----------------------------------------------------------------------------

/// Loads acting on multiple MotionLoadable items.
/// One must inherit from this and implement ComputeQ() directly. The ComputeQ() must
/// write the generalized forces Q into the "load_Q" vector of this object.
/// Given that multiple MotionLoadable objects are referenced here, their sub-forces Q are
/// assumed appended in sequence in the "load_Q" vector, in the same order that has been
/// used in the std::vector "mloadables" for MotionLoadCustomMultiple creation.
/// The same applies for the order of the sub-matrices of jacobians K,R etc.

class MotionApi MotionLoadCustomMultiple : public MotionLoadBase {
  public:
    std::vector<std::shared_ptr<MotionLoadable>> loadables;
    MotionVectorDynamic<> load_Q;

    MotionLoadCustomMultiple(std::vector<std::shared_ptr<MotionLoadable>>& mloadables);
    MotionLoadCustomMultiple(std::shared_ptr<MotionLoadable> mloadableA, std::shared_ptr<MotionLoadable> mloadableB);
    MotionLoadCustomMultiple(std::shared_ptr<MotionLoadable> mloadableA,
                         std::shared_ptr<MotionLoadable> mloadableB,
                         std::shared_ptr<MotionLoadable> mloadableC);

    virtual ~MotionLoadCustomMultiple() {}

    virtual int LoadGet_ndof_x() override;
    virtual int LoadGet_ndof_w() override;
    virtual void LoadGetStateBlock_x(MotionState& mD) override;
    virtual void LoadGetStateBlock_w(MotionStateDelta& mD) override;
    virtual void LoadStateIncrement(const MotionState& x, const MotionStateDelta& dw, MotionState& x_new) override;
    virtual int LoadGet_field_ncoords() override;

    /// Compute jacobians (default fallback).
    /// Compute the K=-dQ/dx, R=-dQ/dv , M=-dQ/da jacobians.
    /// Uses a numerical differentiation for computing K, R, M jacobians, if stiff load.
    /// If possible, override this with an analytical jacobian.
    /// NOTE: Given that multiple MotionLoadable objects are referenced here, sub-matrices of mK,mR are
    /// assumed pasted in i,j block-positions where i,j reflect the same order that has been
    /// used in the std::vector "mloadables" at MotionLoadCustomMultiple creation.
    /// Called automatically at each Update().
    virtual void ComputeJacobian(MotionState* state_x,       ///< state position to evaluate jacobians
                                 MotionStateDelta* state_w,  ///< state speed to evaluate jacobians
                                 MotionMatrixRef mK,         ///< result -dQ/dx
                                 MotionMatrixRef mR,         ///< result -dQ/dv
                                 MotionMatrixRef mM          ///< result -dQ/da
                                 ) override;

    virtual void LoadIntLoadResidual_F(MotionVectorDynamic<>& R, double c) override;

    /// Default fallback: compute jacobians via ComputeJacobian(), then use  M=-dQ/da  to do R += c*M*w.
    /// If possible, override this to bypass jacobian computation, if analytical expression c*M*w is known.
    /// Not needed (ex. override to {} ) if no M is involved, ex. no inertial effects.
    virtual void LoadIntLoadResidual_Mv(MotionVectorDynamic<>& R,        ///< result: the R residual, R += c*M*w
                                        const MotionVectorDynamic<>& w,  ///< the w vector
                                        double c                     ///< scaling factor
                                        ) override;

    /// Create the jacobian loads if needed, and also
    /// set the MotionVariables referenced by the sparse KRM block.
    virtual void CreateJacobianMatrices() override;

    /// Access the generalized load vector Q.
    virtual MotionVectorDynamic<>& GetQ() { return load_Q; }

  protected:
    void ComputeJacobianNumeric(MotionState* state_x, MotionStateDelta* state_w, bool compute_R);
};

// =============================================================================
// IMPLEMENTATION OF MotionLoad<Tloader> methods
// =============================================================================

template <class Tloader>
inline int MotionLoad<Tloader>::LoadGet_ndof_x() {
    return this->loader.GetLoadable()->LoadableGet_ndof_x();
}

template <class Tloader>
inline int MotionLoad<Tloader>::LoadGet_ndof_w() {
    return this->loader.GetLoadable()->LoadableGet_ndof_w();
}

template <class Tloader>
inline void MotionLoad<Tloader>::LoadGetStateBlock_x(MotionState& mD) {
    this->loader.GetLoadable()->LoadableGetStateBlock_x(0, mD);
}

template <class Tloader>
inline void MotionLoad<Tloader>::LoadGetStateBlock_w(MotionStateDelta& mD) {
    this->loader.GetLoadable()->LoadableGetStateBlock_w(0, mD);
}

template <class Tloader>
inline void MotionLoad<Tloader>::LoadStateIncrement(const MotionState& x, const MotionStateDelta& dw, MotionState& x_new) {
    this->loader.GetLoadable()->LoadableStateIncrement(0, x_new, x, 0, dw);
}

template <class Tloader>
inline int MotionLoad<Tloader>::LoadGet_field_ncoords() {
    return this->loader.GetLoadable()->Get_field_ncoords();
}

template <class Tloader>
inline void MotionLoad<Tloader>::ComputeQ(MotionState* state_x, MotionStateDelta* state_w) {
    this->loader.ComputeQ(state_x, state_w);
}

template <class Tloader>
inline void MotionLoad<Tloader>::ComputeJacobian(MotionState* state_x,
                                             MotionStateDelta* state_w,
                                             MotionMatrixRef mK,
                                             MotionMatrixRef mR,
                                             MotionMatrixRef mM) {
    double Delta = 1e-8;

    int mrows_w = this->LoadGet_ndof_w();
    int mrows_x = this->LoadGet_ndof_x();

    // compute Q at current speed & position, x_0, v_0
    MotionVectorDynamic<> Q0(mrows_w);
    this->loader.ComputeQ(state_x, state_w);  // Q0 = Q(x, v)
    Q0 = this->loader.Q;

    MotionVectorDynamic<> Q1(mrows_w);
    MotionVectorDynamic<> Jcolumn(mrows_w);
    MotionState state_x_inc(mrows_x, nullptr);
    MotionStateDelta state_delta(mrows_w, nullptr);

    // Compute K=-dQ(x,v)/dx by backward differentiation
    state_delta.setZero(mrows_w, nullptr);

    for (int i = 0; i < mrows_w; ++i) {
        state_delta(i) += Delta;
        this->LoadStateIncrement(*state_x, state_delta,
                                 state_x_inc);         // exponential, usually state_x_inc(i) = state_x(i) + Delta;
        this->loader.ComputeQ(&state_x_inc, state_w);  // Q1 = Q(x+Dx, v)
        Q1 = this->loader.Q;
        state_delta(i) -= Delta;

        Jcolumn = (Q1 - Q0) * (-1.0 / Delta);  // - sign because K=-dQ/dx
        this->jacobians->K.block(0, i, mrows_w, 1) = Jcolumn;
    }
    // Compute R=-dQ(x,v)/dv by backward differentiation
    for (int i = 0; i < mrows_w; ++i) {
        (*state_w)(i) += Delta;
        this->loader.ComputeQ(state_x, state_w);  // Q1 = Q(x, v+Dv)
        Q1 = this->loader.Q;
        (*state_w)(i) -= Delta;

        Jcolumn = (Q1 - Q0) * (-1.0 / Delta);  // - sign because R=-dQ/dv
        this->jacobians->R.block(0, i, mrows_w, 1) = Jcolumn;
    }
}

template <class Tloader>
inline void MotionLoad<Tloader>::LoadIntLoadResidual_F(MotionVectorDynamic<>& R, double c) {
    unsigned int rowQ = 0;
    for (int i = 0; i < this->loader.GetLoadable()->GetSubBlocks(); ++i) {
        if (this->loader.GetLoadable()->IsSubBlockActive(i)) {
            unsigned int moffset = this->loader.GetLoadable()->GetSubBlockOffset(i);
            for (unsigned int row = 0; row < this->loader.GetLoadable()->GetSubBlockSize(i); ++row) {
                R(row + moffset) += this->loader.Q(rowQ) * c;
                ++rowQ;
            }
        }
    }
}

template <class Tloader>
inline void MotionLoad<Tloader>::LoadIntLoadResidual_Mv(MotionVectorDynamic<>& R, const MotionVectorDynamic<>& w, double c) {
    if (!this->jacobians)
        return;
    this->EnsureJacobiansEvaluated();
    // fetch w as a contiguous vector
    MotionVectorDynamic<> grouped_w(this->LoadGet_ndof_w());
    MotionVectorDynamic<> grouped_cMv(this->LoadGet_ndof_w());
    unsigned int rowQ = 0;
    for (int i = 0; i < this->loader.GetLoadable()->GetSubBlocks(); ++i) {
        if (this->loader.GetLoadable()->IsSubBlockActive(i)) {
            unsigned int moffset = this->loader.GetLoadable()->GetSubBlockOffset(i);
            for (unsigned int row = 0; row < this->loader.GetLoadable()->GetSubBlockSize(i); ++row) {
                grouped_w(rowQ) = w(row + moffset);
                ++rowQ;
            }
        }
    }
    // do computation R=c*M*v
    grouped_cMv = c * this->jacobians->M * grouped_w;
    rowQ = 0;
    for (int i = 0; i < this->loader.GetLoadable()->GetSubBlocks(); ++i) {
        if (this->loader.GetLoadable()->IsSubBlockActive(i)) {
            unsigned int moffset = this->loader.GetLoadable()->GetSubBlockOffset(i);
            for (unsigned int row = 0; row < this->loader.GetLoadable()->GetSubBlockSize(i); ++row) {
                R(row + moffset) += grouped_cMv(rowQ) * c;
                ++rowQ;
            }
        }
    }
}

template <class Tloader>
inline void MotionLoad<Tloader>::CreateJacobianMatrices() {
    if (!this->jacobians) {
        // create jacobian structure
        this->jacobians = new MotionLoadJacobians;
        // set variables forsparse KRM block
        std::vector<MotionVariables*> mvars;
        loader.GetLoadable()->LoadableGetVariables(mvars);
        this->jacobians->SetVariables(mvars);
    }
}

}  // end namespace motion

#endif
