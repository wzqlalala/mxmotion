#ifndef MOTION_MODALASSEMBLY_H
#define MOTION_MODALASSEMBLY_H

#include "motion/modal/ApiModal.h"
#include "motion/modal/ModalDamping.h"
#include "motion/modal/EigenvalueSolver.h"
#include "motion/physics/Assembly.h"
#include "motion/solver/VariablesGeneric.h"
#include <complex>

namespace motion {
namespace modal {



/// 类： assemblies of items, for example MotionBody, MotionLink, MotionMesh, etc.
/// This supports component mode synthesis (CMS) to do substructuring, hence an assembly becomes a "modal body"
/// where many "internal" DOFs of 有限元s will be reduced to few modal modes that are superimposed 
/// to the motion of a floating frame (for small deflections). Some nodes can be selected as "boundary nodes"
/// to allow connecting this modal assembly to external joints and forces.

class MotionApiModal MotionModalAssembly : public MotionAssembly {
  public:
    MotionModalAssembly();
    MotionModalAssembly(const MotionModalAssembly& other);
    ~MotionModalAssembly();

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionModalAssembly* Clone() const override { return new MotionModalAssembly(*this); }

    /// Assignment operator for MotionModalAssembly.
    MotionModalAssembly& operator=(MotionModalAssembly other);

    /// Set true to ignore the dofs of all the "internal" bodies, meshes, etc. (those added with AddInternal() )
    /// and just use the "boundary" bodies, meshes, etc. (those normally added via Add() ).
    /// Set false to consider all internal bodies, meshes etc. as normal items in a normal assembly. 
    void SetModalMode(bool mmodal) {
        this->is_modal = mmodal; 

        this->Setup();
    }

    bool IsModalMode() {
        return this->is_modal;
    }

    /// For a floating assembly the lowest computed modes are the 6 rigid body modes (freq ~ 0):
    /// they must be excluded from the reduction basis, otherwise the reduced model has no elastic
    /// content. Set a threshold [Hz] (> 0) to discard leading modes below it during
    /// SwitchModalReductionON(); remember to ask for n_modes + 6 eigenmodes in the settings.
    /// Default: -1 = keep all computed modes.
    void SetReductionDiscardModesBelow(double threshold_Hz) { reduction_discard_below_Hz = threshold_Hz; }
    double GetReductionDiscardModesBelow() const { return reduction_discard_below_Hz; }

    ///【截断频率】丢弃高于 threshold_Hz 的模态（GUI AutoFlex 面板"截断频率"直通；
    /// 在缩减基装配前截断，modal_M/K 同步缩小）。<=0 = 不截断。低于一阶弹性模态时抛异常。
    void SetModeCutoffAboveHz(double threshold_Hz) { mode_cutoff_above_Hz = threshold_Hz; }
    double GetModeCutoffAboveHz() const { return mode_cutoff_above_Hz; }

    ///【残余矢量模态】在固定界面主模态基础上增广静力残余柔度矢量模态（Residual Vector Modes），
    /// 补偿高频模态截断引起的局部惯性/界面柔度损失。默认 false 保持常规 Craig-Bampton 模态分析。
    void SetResidualVectorMode(bool enable) { use_residual_vectors = enable; }
    bool GetResidualVectorMode() const { return use_residual_vectors; }
    int GetN_residual_modes() const { return n_residual_modes; }

    /// Compute the undamped modes for the current assembly.
    /// Later you can fetch results via Get_modes_V(), Get_modes_frequencies() etc.
    /// Usually done for the assembly in full mode, but can be done also SwitchModalReductionON()
    bool ComputeModes(const MotionModalSolveUndamped& n_modes_settings); ///< int as n. of lower modes to keep, or a full MotionModalSolveUndamped

    /// Compute the undamped modes from M and K matrices. Later you can fetch results via Get_modes_V() etc.
    bool ComputeModesExternalData(MotionSparseMatrix& mM, MotionSparseMatrix& mK, MotionSparseMatrix& full_Cq, 
        const MotionModalSolveUndamped& n_modes_settings); ///< int as the n. of lower modes to keep, or a full MotionModalSolveUndamped

    /// Compute the damped modes for the entire assembly. 
    /// Expect complex eigenvalues/eigenvectors if damping is used. 
    /// Later you can fetch results via Get_modes_V(), Get_modes_frequencies(), Get_modes_damping_ratios() etc.
    /// Usually done for the assembly in full mode, but can be done also after SwitchModalReductionON()
    bool ComputeModesDamped(const MotionModalSolveDamped& n_modes_settings); ///< int as the n. of lower modes to keep, or a full MotionModalSolveDamped

    /// Perform modal reduction on this assembly, from the current "full" ("boundary"+"internal") assembly.
    /// - An undamped modal analysis will be done on the full assembly with  nodes. 
    /// - The "internal" nodes will be replaced by n_modes modal coordinates.
    void SwitchModalReductionON(
        const MotionModalSolveUndamped& n_modes_settings, ///< int as the n. of lower modes to keep, or a full MotionModalSolveUndamped
        const MotionModalDamping& damping_model = MotionModalDampingNone());   ///< a damping model to use for the reduced model

    /// Perform modal reduction on this assembly that contains only the "boundary" nodes, whereas
    /// the "internal" nodes have been modeled only in an external FEA software with the 
    /// full ("boundary"+"internal") modes. 
    /// - with an external FEA software, the full assembly is modeled with "boundary"+"internal" nodes.
    /// - with an external FEA software, the M mass matrix and the K stiffness matrix are saved to disk. 
    /// - in Motion, M and K and Cq constraint jacobians (if any) are load from disk and stored in MotionSparseMatrix objects
    /// - in Motion, only boundary nodes are added to a MotionModalAssembly
    /// - in Motion, run this function passing such M and K matrices: a modal analysis will be done on K and M
    /// Note that the size of M (and K) must be at least > n_boundary_coords_w. 
    void SwitchModalReductionON(MotionSparseMatrix& full_M, MotionSparseMatrix& full_K, MotionSparseMatrix& full_Cq, 
        const MotionModalSolveUndamped& n_modes_settings,  ///< int as the n. of lower modes to keep, or a full MotionModalSolveUndamped
        const MotionModalDamping& damping_model = MotionModalDampingNone());    ///< a damping model to use for the reduced model


    /// For displaying modes, you can use the following function. It sets the state of this subassembly
    /// (both boundary and inner items) using the n-th eigenvector multiplied by a "amplitude" factor * sin(phase). 
    /// If you increment the phase during an animation, you will see the n-ht mode 
    /// oscillating on the screen. 
    /// It works also if in IsModalMode(). The mode shape is added to the state snapshot that was taken when doing the
    /// last ComputeModes() or ComputeModesDamped().
    void SetFullStateWithModeOverlay(int n_mode, double phase, double amplitude);

    /// For displaying the deformation using internal nodes, you can use the following function. Works only if IsModalMode().
    /// It sets the state of the internal nodes of this subassembly using the current state of the modal coordinates q
    /// given the computed eigenvalues: x=V*q , then it overlays s to the state snapshot x0 stored last time one called a modal analysis.
    /// This is not necessary, but useful during animations, in fact the internal nodes would be completely neglected if IsModalMode() ; but
    /// calling this function one can update their changing positions for 可视化, stress recovery, etc.
    void SetInternalStateWithModes(bool full_update);


    /// Resets the state of this subassembly (both boundary and inner items) to the state snapshot that 
    /// was taken when doing the last ComputeModes() or ComputeModesDamped().
    void SetFullStateReset();


    /// Computes the 'local' increment of the subassembly (increment of configuration respect 
    /// to the x0 snapshot configuration, in local reference),
    /// and also gets the speed in local reference.
    void GetStateLocal(MotionStateDelta& Dx_local, MotionStateDelta& v_local);


    /// Optimization flag. Default true: when in modal reduced mode, during simulations the internal (discarded) 
    /// nodes are updated anyway by superposition of modal shapes etc., for 可视化 or postprocessing reasons.
    /// In sake of high CPU performance, if no interest in 可视化/postprocessing, one can disable this setting to false.
    void SetInternalNodesUpdate(bool mflag);


protected:
    /// Resize modal matrices and hook up the variables to the  M K R block for the 求解器. To be used all times
    /// the n. of modes of modal reduction (n_modes_coords_w) is changed.
    void SetupModalData(int nmodes_reduction);

public:
    /// 获取 number of modal coordinates. Use SwitchModalReductionOn() to change it.
    int Get_n_modes_coords_w() { return n_modes_coords_w; }

    /// 缩减后借用既有变量块装配外力切线，所有权和创建时机仍由装配控制。
    friend MotionVariablesGenericDiagonalMass* ModalVariablesOf(MotionModalAssembly& assembly) {
        return assembly.modal_variables;
    }

    /// Access the vector of modal coordinates
    MotionVectorDynamic<>& Get_modal_q() { return modal_q; }
    /// Access the vector of time derivative of modal coordinates (speeds)
    MotionVectorDynamic<>& Get_modal_q_dt()  { return modal_q_dt; }
    /// Access the vector of 2nd time derivative of modal coordinates (accelerations)
    MotionVectorDynamic<>& Get_modal_q_dtdt()  { return modal_q_dtdt; }
    
    /// 类：用于 be used as a callback interface for computing a custom 
    /// force F applied to the modal coordinates. Assuming F has size= n_modes_coords_w,
    /// A derived class must implement evaluate().
    class MotionApiModal CustomForceModalCallback {
      public:
        virtual ~CustomForceModalCallback() {}

        /// Compute the custom force vector applied on the modal coordinates, at the specified configuration.
        virtual void evaluate(  MotionVectorDynamic<>& computed_custom_F_modal, //< compute F here, size= n_modes_coords_w
                                const MotionModalAssembly& link  ///< associated modal assembly
                                ) = 0;
    };

    /// Specify the optional callback object for computing a custom modal force.
    void RegisterCallback_CustomForceModal(std::shared_ptr<CustomForceModalCallback> mcallback) { m_custom_F_modal_callback = mcallback; }

    /// 类：用于 be used as a callback interface for computing a custom 
    /// force F applied to the full (not reduced) coordinates; when in reduced mode, this force
    /// will be applied with an automatic transformation to the reduced coordinates. 
    /// Assuming F has size= n_boundary_coords_w + n_internal_coords_w.
    /// A derived class must implement evaluate().
    class MotionApiModal CustomForceFullCallback {
      public:
        virtual ~CustomForceFullCallback() {}

        /// Compute the custom force vector applied on the full coordinates, at the specified configuration.
        virtual void evaluate(  MotionVectorDynamic<>& computed_custom_F_full, //< compute F here, size= n_boundary_coords_w + n_internal_coords_w
                                const MotionModalAssembly& link  ///< associated modal assembly
                                ) = 0;
    };

    /// Specify the optional callback object for computing a custom force acting on the full (not reduced) coordinates.
    void RegisterCallback_CustomForceFull(std::shared_ptr<CustomForceFullCallback> mcallback) { m_custom_F_full_callback = mcallback; }


    /// Access the current value of vector of custom applied forces to modal coordinates. 
    /// Use a CustomForceModalCallback to change it.
    MotionVectorDynamic<>& Get_custom_F_modal()  { return custom_F_modal; }
    /// Access the current value of vector of custom applied forces to original coordinates.
    /// Use a CustomForceFullCallback to change it.
    MotionVectorDynamic<>& Get_custom_F_full()  { return custom_F_full; }

    /// Access the modal mass matrix - read only
    const MotionMatrixDynamic<>& Get_modal_M() const { return modal_M; }
    /// Access the modal stiffness matrix - read only
    const MotionMatrixDynamic<>& Get_modal_K() const { return modal_K; }
    /// Access the modal damping matrix - read only
    const MotionMatrixDynamic<>& Get_modal_R() const { return modal_R; }
    /// Access the Psi matrix as in v_full = Psi * v_reduced, also {v_boundary; v_internal} = Psi * {v_boundary; v_modes} 
    /// Hence Psi contains the "static modes" and the selected "dynamic modes", as in
    /// Psi = [I, 0; Psi_s, Psi_d]  where Psi_d is the matrix of the selected eigenvectors after SwitchModalReductionON().
    const MotionMatrixDynamic<>& Get_modal_Psi() const { return Psi; }
    ///【诊断】缩减后的边界重力预投影（排查用，事后移除）
    const MotionMatrixDynamic<>& Get_modal_F_gravity_dirs() const { return modal_F_gravity_dirs; }
    /// Access the snapshot of initial state of the full assembly just at the beginning of SwitchModalReductionON()
    const MotionVectorDynamic<>& Get_assembly_x0() const { return assembly_x0; }


    // Use the following function to access results of ComputeModeDamped() or ComputeModes(): 

    /// Access the modal eigenvectors, if previously computed. 
    /// Read only. Use one of the ComputeModes() functions to set it.
    const MotionMatrixDynamic<std::complex<double>>& Get_modes_V() const { return modes_V; }

    /// Access the modal eigenvalues, if previously computed.
    /// Read only. Use one of the ComputeModes() functions to set it.
    const MotionVectorDynamic<std::complex<double>>& Get_modes_eig() const { return modes_eig; }

    /// 获取一个 vector of (undamped) modal natural frequencies [Hz], if previously computed.
    /// Read only. Use one of the ComputeModes() functions to set it.
    const MotionVectorDynamic<double>& Get_modes_frequencies() const { return this->modes_freq; }

    /// 获取一个 vector of modal damping ratios = damping/critical_damping, if previously computed.
    /// Read only. Use one of the ComputeModes() functions to set it.
    const MotionVectorDynamic<double>& Get_modes_damping_ratios() const { return this->modes_damping_ratio; }

    /// Access the snapshot of initial state of the assembly at the moment of the analysis.
    /// Read only. Use one of the ComputeModes() functions to set it.
    const MotionVectorDynamic<>& Get_modes_assembly_x0() const { return modes_assembly_x0; }


    //
    // CONTAINER FUNCTIONS
    //

    /// Removes all inserted items: bodies, links, etc., both boundary and internal.
    void Clear();

    /// Attach an internal body to this assembly.
    void AddInternalBody(std::shared_ptr<MotionBody> body);

    /// Attach an internal link to this assembly.
    void AddInternalLink(std::shared_ptr<MotionLinkBase> link);

    /// Attach an internal mesh to this assembly.
    void AddInternalMesh(std::shared_ptr<fea::MotionMesh> mesh);

    /// Attach an internal MotionPhysicsItem object that is not a body, link, or mesh.
    void AddInternalOtherPhysicsItem(std::shared_ptr<MotionPhysicsItem> item);

    /// Attach an arbitrary internal MotionPhysicsItem (e.g. MotionBody, MotionParticles, MotionLink, etc.) to the assembly.
    /// It will take care of adding it to the proper list of internal bodies, links, meshes, or generic
    /// physic item. 
    void AddInternal(std::shared_ptr<MotionPhysicsItem> item);


    /// Remove an internal body from this assembly.
    void RemoveInternalBody(std::shared_ptr<MotionBody> body);
    /// Remove an internal link from this assembly.
    void RemoveInternalLink(std::shared_ptr<MotionLinkBase> link);
    /// Remove an internal mesh from the assembly.
    void RemoveInternalMesh(std::shared_ptr<fea::MotionMesh> mesh);
    /// Remove an internal MotionPhysicsItem object that is not a body or a link
    void RemoveInternalOtherPhysicsItem(std::shared_ptr<MotionPhysicsItem> item);
    /// Remove an internal arbitrary MotionPhysicsItem that was added to the assembly.
    void RemoveInternal(std::shared_ptr<MotionPhysicsItem> item);

    /// Remove all internal bodies from this assembly.
    void RemoveAllInternalBodies();
    /// Remove all internal links from this assembly.
    void RemoveAllInternalLinks();
    /// Remove all meshes from this assembly.
    void RemoveAllInternalMeshes();
    /// Remove all physics items  not in the body, link, or mesh lists.
    void RemoveAllInternalOtherPhysicsItems();

    /// 获取 list of internal bodies.
    const std::vector<std::shared_ptr<MotionBody>>& Get_internal_bodylist() const { return internal_bodylist; }
    /// 获取 list of internal links.
    const std::vector<std::shared_ptr<MotionLinkBase>>& Get_internal_linklist() const { return internal_linklist; }
    /// 获取 list of internal meshes.
    const std::vector<std::shared_ptr<fea::MotionMesh>>& Get_internal_meshlist() const { return internal_meshlist; }
    /// 获取 list of internal physics items that are not in the body or link lists.
    const std::vector<std::shared_ptr<MotionPhysicsItem>>& Get_internal_otherphysicslist() const { return internal_otherphysicslist; }

    //
    // STATISTICS
    //

    /// 获取 number of internal bodies 
    int GetN_internal_bodies() const { return n_internal_bodies; }
    /// 获取 number of internal links.
    int GetN_internal_links() const { return n_internal_links; }
    /// 获取 number of internal meshes.
    int GetN_internal_meshes() const { return n_internal_meshes; }
    /// 获取 number of other internal physics items (other than bodies, links, or meshes).
    int GetN_internal_physicsItems() const { return n_internal_physicsitems; }

    /// 获取 number of internal coordinates (considering 7 coords for rigid bodies because of the 4 dof of quaternions).
    int GetN_internal_coords() const { return n_internal_coords; }
    /// 获取 number of internal degrees of freedom of the assembly.
    int GetN_internal_dof() const { return n_internal_dof; }
    /// 获取 number of internal scalar constraints added to the assembly, including constraints on quaternion norms because of the 4 dof of quaternions.
    int GetN_internal_doc() const { return n_internal_doc; }
    /// 获取 number of internal system variables (coordinates plus the constraint multipliers, in case of quaternions).
    int GetN_internal_sysvars() const { return n_internal_sysvars; }
    /// 获取 number of internal coordinates (considering 6 coords for rigid bodies, 3 transl.+3rot.)
    int GetN_internal_coords_w() const { return n_internal_coords_w; }
    /// 获取 number of internal scalar constraints added to the assembly.
    int GetN_internal_doc_w() const { return n_internal_doc_w; }
    /// 获取 number of internal scalar constraints added to the assembly (only bilaterals).
    int GetN_internal_doc_w_C() const { return n_internal_doc_w_C; }
    /// 获取 number of internal scalar constraints added to the assembly (only unilaterals).
    int GetN_internal_doc_w_D() const { return n_internal_doc_w_D; }
    /// 获取 number of internal system variables (coordinates plus the constraint multipliers).
    int GetN_internal_sysvars_w() const { return n_internal_sysvars_w; }

    /// 获取 number of boundary bodies 
    int GetN_boundary_bodies() const { return n_boundary_bodies; }
    /// 获取 number of boundary links.
    int GetN_boundary_links() const { return n_boundary_links; }
    /// 获取 number of boundary meshes.
    int GetN_boundary_meshes() const { return n_boundary_meshes; }
    /// 获取 number of other boundary physics items (other than bodies, links, or meshes).
    int GetN_boundary_physicsItems() const { return n_boundary_physicsitems; }

    /// 获取 number of boundary coordinates (considering 7 coords for rigid bodies because of the 4 dof of quaternions).
    int GetN_boundary_coords() const { return n_boundary_coords; }
    /// 获取 number of boundary degrees of freedom of the assembly.
    int GetN_boundary_dof() const { return n_boundary_dof; }
    /// 获取 number of boundary scalar constraints added to the assembly, including constraints on quaternion norms because of the 4 dof of quaternions.
    int GetN_boundary_doc() const { return n_boundary_doc; }
    /// 获取 number of boundary system variables (coordinates plus the constraint multipliers, in case of quaternions).
    int GetN_boundary_sysvars() const { return n_boundary_sysvars; }
    /// 获取 number of boundary coordinates (considering 6 coords for rigid bodies, 3 transl.+3rot.)
    int GetN_boundary_coords_w() const { return n_boundary_coords_w; }
    /// 获取 number of boundary scalar constraints added to the assembly.
    int GetN_boundary_doc_w() const { return n_boundary_doc_w; }
    /// 获取 number of boundary scalar constraints added to the assembly (only bilaterals).
    int GetN_boundary_doc_w_C() const { return n_boundary_doc_w_C; }
    /// 获取 number of boundary scalar constraints added to the assembly (only unilaterals).
    int GetN_boundary_doc_w_D() const { return n_boundary_doc_w_D; }
    /// 获取 number of boundary system variables (coordinates plus the constraint multipliers).
    int GetN_boundary_sysvars_w() const { return n_boundary_sysvars_w; }


    //
    // OTHER FUNCTIONS
    //

    /// Dump the  M mass matrix, K damping matrix, R damping matrix, Cq constraint jacobian
    /// matrix (at the current configuration) for this subassembly,
    /// Assumes the rows/columns of the matrices are ordered as the MotionVariable objects used in this assembly, 
    /// first the all the "boundary" variables then all the "inner" variables (or modal variables if switched to modal assembly).
    /// The name of the files will be [path]_M.dat [path]_K.dat [path]_R.dat [path]_Cq.dat 
    /// Might throw MotionException if file can't be saved.
    void DumpSubassemblyMatrices(bool save_M, bool save_K, bool save_R, bool save_Cq, const char* path);

    /// Compute the mass matrix of the subassembly. 
    /// Assumes the rows/columns of the matrix are ordered as the MotionVariable objects used in this assembly, 
    /// first the all the "boundary" itvariablesems then all the "inner" variables (or modal variables if switched to modal assembly).
    void GetSubassemblyMassMatrix(MotionSparseMatrix* M);    ///< fill this system mass matrix

    /// Compute the stiffness matrix of the subassembly, i.e. the jacobian -dF/dq where F are stiff loads.
    /// Assumes the rows/columns of the matrix are ordered as the MotionVariable objects used in this assembly, 
    /// first the all the "boundary" variables then all the "inner" variables (or modal variables if switched to modal assembly).
    /// Note that not all loads provide a jacobian, as this is optional in their implementation.
    void GetSubassemblyStiffnessMatrix(MotionSparseMatrix* K);    ///< fill this system stiffness matrix

    /// Compute the stiffness matrix of the subassembly, i.e. the jacobian -dF/dv where F are stiff loads.
    /// Assumes the rows/columns of the matrix are ordered as the MotionVariable objects used in this assembly, 
    /// first the all the "boundary" variables then all the "inner" variables (or modal variables if switched to modal assembly).
    /// Note that not all loads provide a jacobian, as this is optional in their implementation.
    void GetSubassemblyDampingMatrix(MotionSparseMatrix* R);    ///< fill this system damping matrix

    /// Compute the constraint jacobian matrix of the subassembly, i.e. the jacobian
    /// Cq=-dC/dq where C are constraints (the lower left part of the KKT matrix).
    /// Assumes the columns of the matrix are ordered as the MotionVariable objects used in this assembly, 
    /// i.e. first the all the "boundary" variables then all the "inner" variables (or modal variables if switched to modal assembly),
    /// and assumes the rows of the matrix are ordered as the constraints used in this assembly, i.e. first the boundary and then the inner.
    void GetSubassemblyConstraintJacobianMatrix(MotionSparseMatrix* Cq);  ///< fill this system damping matrix


    //
    // PHYSICS ITEM INTERFACE
    //

    /// 设置 pointer to the parent MotionSystem() and
    /// also add to new collision system / remove from old coll.system
    virtual void SetSystem(MotionSystem* m_system) override;

    virtual void SyncCollisionModels() override;

    /// Counts the number of bodies, links, and meshes.
    /// Computes the offsets of object states in the global state.
    /// Assumes that this->offset_x this->offset_w this->offset_L are already set
    /// as starting point for offsetting all the contained sub objects.
    virtual void Setup() override;

    /// Updates all the auxiliary data and children of
    /// bodies, forces, links, given their current state.
    virtual void Update(bool update_assets = true) override;

    /// Set zero speed (and zero accelerations) in state, without changing the position.
    virtual void SetNoSpeedNoAcceleration() override;

    /// 获取 number of scalar coordinates (ex. dim of position vector)
    virtual int GetDOF() override { return GetNcoords(); }
    /// 获取 number of scalar coordinates of variables derivatives (ex. dim of speed vector)
    virtual int GetDOF_w() override { return GetNcoords_w(); }
    /// 获取 number of scalar constraints, if any, in this item
    virtual int GetDOC() override { return GetNdoc_w(); }
    /// 获取 number of scalar constraints, if any, in this item (only bilateral constr.)
    virtual int GetDOC_c() override { return GetNdoc_w_C(); }
    /// 获取 number of scalar constraints, if any, in this item (only unilateral constr.)
    virtual int GetDOC_d() override { return GetNdoc_w_D(); }

    // (override/implement interfaces for global state vectors, see MotionPhysicsItem for comments.)
    virtual void IntStateGather(const unsigned int off_x,
                                MotionState& x,
                                const unsigned int off_v,
                                MotionStateDelta& v,
                                double& T) override;
    virtual void IntStateScatter(const unsigned int off_x,
                                 const MotionState& x,
                                 const unsigned int off_v,
                                 const MotionStateDelta& v,
                                 const double T,
                                 bool full_update) override;
    virtual void IntStateGatherAcceleration(const unsigned int off_a, MotionStateDelta& a) override;
    virtual void IntStateScatterAcceleration(const unsigned int off_a, const MotionStateDelta& a) override;
    virtual void IntStateGatherReactions(const unsigned int off_L, MotionVectorDynamic<>& L) override;
    virtual void IntStateScatterReactions(const unsigned int off_L, const MotionVectorDynamic<>& L) override;
    virtual void IntStateIncrement(const unsigned int off_x,
                                   MotionState& x_new,
                                   const MotionState& x,
                                   const unsigned int off_v,
                                   const MotionStateDelta& Dv) override;
    virtual void IntStateGetIncrement(const unsigned int off_x,
                                   const MotionState& x_new,
                                   const MotionState& x,
                                   const unsigned int off_v,
                                   MotionStateDelta& Dv) override;
    virtual void IntLoadResidual_F(const unsigned int off, MotionVectorDynamic<>& R, const double c) override;
    virtual void IntLoadResidual_Mv(const unsigned int off,
                                    MotionVectorDynamic<>& R,
                                    const MotionVectorDynamic<>& w,
                                    const double c) override;
    virtual void IntLoadResidual_CqL(const unsigned int off_L,
                                     MotionVectorDynamic<>& R,
                                     const MotionVectorDynamic<>& L,
                                     const double c) override;
    virtual void IntLoadConstraint_C(const unsigned int off,
                                     MotionVectorDynamic<>& Qc,
                                     const double c,
                                     bool do_clamp,
                                     double recovery_clamp) override;
    virtual void IntLoadConstraint_Ct(const unsigned int off, MotionVectorDynamic<>& Qc, const double c) override;
    virtual void IntToDescriptor(const unsigned int off_v,
                                 const MotionStateDelta& v,
                                 const MotionVectorDynamic<>& R,
                                 const unsigned int off_L,
                                 const MotionVectorDynamic<>& L,
                                 const MotionVectorDynamic<>& Qc) override;
    virtual void IntFromDescriptor(const unsigned int off_v,
                                   MotionStateDelta& v,
                                   const unsigned int off_L,
                                   MotionVectorDynamic<>& L) override;

    virtual void InjectVariables(MotionSystemDescriptor& mdescriptor) override;

    virtual void InjectConstraints(MotionSystemDescriptor& mdescriptor) override;
    virtual void ConstraintsLoadJacobians() override;

    virtual void InjectKRMmatrices(MotionSystemDescriptor& mdescriptor) override;
    virtual void KRMmatricesLoad(double Kfactor, double Rfactor, double Mfactor) override;

    // Old bookkeeping system 
    /*
    virtual void VariablesFbReset() override;
    virtual void VariablesFbLoadForces(double factor = 1) override;
    virtual void VariablesQbLoadSpeed() override;
    virtual void VariablesFbIncrementMq() override;
    virtual void VariablesQbSetSpeed(double step = 0) override;
    virtual void VariablesQbIncrementPosition(double step) override;
    virtual void ConstraintsBiReset() override;
    virtual void ConstraintsBiLoad_C(double factor = 1, double recovery_clamp = 0.1, bool do_clamp = false) override;
    virtual void ConstraintsBiLoad_Ct(double factor = 1) override;
    virtual void ConstraintsBiLoad_Qc(double factor = 1) override;
    virtual void ConstraintsFbLoadForces(double factor = 1) override;
    virtual void ConstraintsFetch_react(double factor = 1) override;
    */

    //
    // SERIALIZATION
    //

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

    // SWAP FUNCTION

    /// Swap the contents of the two provided MotionAssembly objects.
    /// Implemented as a friend (as opposed to a member function) so classes with a MotionModalAssembly member can use ADL when
    /// implementing their own swap.
    friend void swap(MotionModalAssembly& first, MotionModalAssembly& second);

  private:
    virtual void SetupInitial() override;

    Eigen::Matrix3d GetModalTranslationRotation() const;
    void AddModalTransportInertia(MotionVectorDynamic<>& force) const;

    // list of BOUNDARY items: [no data, just use the bodylist. linklist etc. in parent MotionAssembly class.]

    // list of INTERNAL items:
    std::vector<std::shared_ptr<MotionBody>> internal_bodylist;                 ///< list of rigid bodies
    std::vector<std::shared_ptr<MotionLinkBase>> internal_linklist;             ///< list of joints (links)
    std::vector<std::shared_ptr<fea::MotionMesh>> internal_meshlist;            ///< list of meshes
    std::vector<std::shared_ptr<MotionPhysicsItem>> internal_otherphysicslist;  ///< list of other physics objects

    //【共旋修正】参考接口体（bodylist 首个边界体）在缩减时刻的位姿。大转角机构下
    // 内部节点重构（x0+Ψ·Δ 切线线性，连杆转 0.5rad → 焊接孔漂 ~10mm）与模态重力
    // 投影（预算列基于 t=0 姿态，体转过去后投影错向持续注能 → 低阶模态指数发散）
    // 都需按当前姿态共旋。无边界体（自由漂浮）不启用。
    MotionQuaternion<double> modal_refRot0{1, 0, 0, 0};
    MotionVector<double> modal_refPos0{0, 0, 0};
    bool modal_corotate_valid = false;
    bool modal_corotate_inertia = false;

    // MODAL:
    MotionVariablesGenericDiagonalMass* modal_variables;
    MotionVectorDynamic<> modal_q;
    MotionVectorDynamic<> modal_q_dt;
    MotionVectorDynamic<> modal_q_dtdt;

    MotionVectorDynamic<> custom_F_modal;
    MotionVectorDynamic<> custom_F_full;
    std::shared_ptr<CustomForceModalCallback> m_custom_F_modal_callback;
    std::shared_ptr<CustomForceFullCallback> m_custom_F_full_callback;

    MotionKblockGeneric   modal_Hblock;
    MotionMatrixDynamic<> modal_M;
    MotionMatrixDynamic<> modal_K;
    MotionMatrixDynamic<> modal_R;
    MotionMatrixDynamic<> Psi; //***TODO*** maybe prefer sparse Psi matrix, especially for upper blocks...
    MotionMatrixDynamic<> modal_F_gravity_dirs; ///< per-axis gravity pre-projection (n_red x 3): col = Psi'*(M*e_axis); runtime combined with current G_acc so Set_G_acc may happen after reduction
    MotionState           assembly_x0;      // state snapshot of full not reduced assembly at the time of SwitchModalReductionON()

    // Results of eigenvalue analysis like ComputeModes() or ComputeModesDamped(): 
    MotionMatrixDynamic<std::complex<double>> modes_V;             // eigenvectors
    MotionVectorDynamic<std::complex<double>> modes_eig;           // eigenvalues
    MotionVectorDynamic<double>               modes_freq;          // frequencies
    MotionVectorDynamic<double>               modes_damping_ratio; // damping ratio
    MotionState                               modes_assembly_x0;   // state snapshot of assembly at the time of eigenvector computation

    

    // Statistics:
    
    // INTERNAL bodies, meshes etc. are NOT considered in equations of motion. These are
    // used anyway when computing modal analysis for component mode sysnthesis.
    int n_internal_bodies;        ///< number of internal bodies 
    int n_internal_links;         ///< number of internal links
    int n_internal_meshes;        ///< number of internal meshes
    int n_internal_physicsitems;  ///< number of internal other physics items
    int n_internal_coords;        ///< number of internal scalar coordinates (including 4th dimension of quaternions) for all active bodies
    int n_internal_doc;           ///< number of internal scalar constraints (including constr. on quaternions)
    int n_internal_sysvars;       ///< number of internal variables (coords+lagrangian mult.), i.e. = ncoords+ndoc  for all active bodies
    int n_internal_coords_w;      ///< number of internal scalar coordinates when using 3 rot. dof. per body;  
    int n_internal_doc_w;         ///< number of internal scalar constraints  when using 3 rot. dof. per body;  for all active bodies
    int n_internal_sysvars_w;     ///< number of internal variables when using 3 rot. dof. per body; i.e. = n_internal_coords_w+n_internal_doc_w
    int n_internal_dof;           ///< number of internal degrees of freedom, = ncoords-ndoc =  ncoords_w-ndoc_w ,
    int n_internal_doc_w_C;       ///< number of internal scalar constraints C, when using 3 rot. dof. per body (excluding unilaterals)
    int n_internal_doc_w_D;       ///< number of internal scalar constraints D, when using 3 rot. dof. per body (only unilaterals)
    //int n_internal_bodies_sleep;  ///< number of internal bodies that are sleeping
    //int n_internal_bodies_fixed;  ///< number of internal bodies that are fixed
    
    // BOUNDARY bodies, meshes etc.: those of the parent class MotionAssembly.
    int n_boundary_bodies;        ///< number of boundary bodies 
    int n_boundary_links;         ///< number of boundary links
    int n_boundary_meshes;        ///< number of boundary meshes
    int n_boundary_physicsitems;  ///< number of boundary other physics items
    int n_boundary_coords;        ///< number of boundary scalar coordinates (including 4th dimension of quaternions) for all active bodies
    int n_boundary_doc;           ///< number of boundary scalar constraints (including constr. on quaternions)
    int n_boundary_sysvars;       ///< number of boundary variables (coords+lagrangian mult.), i.e. = ncoords+ndoc  for all active bodies
    int n_boundary_coords_w;      ///< number of boundary scalar coordinates when using 3 rot. dof. per body;  
    int n_boundary_doc_w;         ///< number of boundary scalar constraints  when using 3 rot. dof. per body;  for all active bodies
    int n_boundary_sysvars_w;     ///< number of boundary variables when using 3 rot. dof. per body; i.e. = n_internal_coords_w+n_internal_doc_w
    int n_boundary_dof;           ///< number of boundary degrees of freedom, = ncoords-ndoc =  ncoords_w-ndoc_w ,
    int n_boundary_doc_w_C;       ///< number of boundary scalar constraints C, when using 3 rot. dof. per body (excluding unilaterals)
    int n_boundary_doc_w_D;       ///< number of boundary scalar constraints D, when using 3 rot. dof. per body (only unilaterals)

    // MODES: represent the motion of the assembly (internal, boundary nodes) 
    int n_modes_coords_w; // number of modes to be used

    /// TOTAL: use the n_coords, n_coords_w, etc. of the parent class.

    bool is_modal;

    bool internal_nodes_update;

    double reduction_discard_below_Hz = -1.0; ///< see SetReductionDiscardModesBelow()
    double mode_cutoff_above_Hz = -1.0;       ///< see SetModeCutoffAboveHz()（截断频率）
    bool use_residual_vectors = false;        ///< see SetResidualVectorMode()
    int n_residual_modes = 0;                 ///< 实际增广保留的残余矢量模态阶数
    //【大转角·边界重力矩动态化】网格总质量和 COM 偏移（体系，相对参考体原点）——
    // 边界力矩行 τ = R·com_offset × m·g 随当前体姿态实时计算（预投影固定不换向
    // → 摆过竖直后仍受正扭矩 → 持续加速转圈，恒定扭矩是大幅摆动注能的根因）
    double modal_grav_total_mass = 0;
    MotionVector<double> modal_grav_com_offset{0, 0, 0};

    // Reference node offsets and translational mass for the co-rotating xyz mesh.
    MotionVectorDynamic<> modal_transport_offsets;
    MotionSparseMatrix modal_transport_mass;

    friend class MotionSystem;
    friend class MotionSystemMulticore;
    friend class MotionSystemDistributed;

  public:
    EIGEN_MAKE_ALIGNED_OPERATOR_NEW
};

}  // end namespace modal

MOTION_CLASS_VERSION(modal::MotionModalAssembly, 0)

}  // end namespace motion

#endif
