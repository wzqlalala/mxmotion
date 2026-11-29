#pragma once

#include "motion/multicore/DataManager.h"
#include "motion/math/MulticoreMath.h"

namespace motion {

/// @addtogroup 多核_constraint
/// @{

/// Unilateral (contact) constraints.
class MOTION_MULTICORE_API MotionConstraintRigidRigid {
  public:
    MotionConstraintRigidRigid();
    ~MotionConstraintRigidRigid() {}

    void Setup(MotionMulticoreDataManager* dm);
    void Project(real* gamma);
    void Project_Single(int index, real* gamma);
    void host_Project_single(int index, vec2* ids, real3* friction, real* cohesion, real* gamma);

    void func_Project_normal(int index, const vec2* ids, const real* cohesion, real* gam);
    void func_Project_sliding(int index, const vec2* ids, const real3* fric, const real* cohesion, real* gam);
    void func_Project_spinning(int index, const vec2* ids, const real3* fric, real* gam);
    void Dx(const DynamicVector<real>& x, DynamicVector<real>& output);
    void D_Tx(const DynamicVector<real>& x, DynamicVector<real>& output);

    /// Compute the vector of corrections.
    void Build_b();
    /// Compute the diagonal compliance matrix.
    void Build_E();
    /// Compute the jacobian matrix, no allocation is performed here,
    /// GenerateSparsity should take care of that.
    void Build_D();
    void Build_s();
    /// Fill-in the non zero entries in the bilateral jacobian with ones.
    /// This operation is sequential.
    void GenerateSparsity();

    int offset;

  protected:
    custom_vector<bool2> contact_active_pairs;

    real inv_h;     ///< reciprocal of time step, 1/h
    real inv_hpa;   ///< 1 / (h+a)
    real inv_hhpa;  ///< 1 / h*(h+a)

    custom_vector<real3_int> rotated_point_a, rotated_point_b;
    custom_vector<quaternion> quat_a, quat_b;

    MotionMulticoreDataManager* data_manager;  ///< Pointer to the system's data manager
};

/// @} 多核_constraint

} // end namespace motion
