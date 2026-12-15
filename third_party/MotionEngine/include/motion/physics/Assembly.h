#ifndef MOTION_ASSEMBLY_H
#define MOTION_ASSEMBLY_H

#include <cmath>
#include "motion/fea/Mesh.h"
#include "motion/physics/BodyAuxRef.h"
#include "motion/physics/Shaft.h"
#include "motion/physics/LinksAll.h"

namespace motion {

/// 类： assemblies of items, for example MotionBody, MotionLink, MotionMesh, etc.
/// Note that an assembly can be added to another assembly, to create a tree-like hierarchy.
/// All positions of rigid bodies, FEA nodes, etc. are assumed with respect to the absolute frame.

class MotionApi MotionAssembly : public MotionPhysicsItem {
  public:
    MotionAssembly();
    MotionAssembly(const MotionAssembly& other);
    ~MotionAssembly();

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionAssembly* Clone() const override { return new MotionAssembly(*this); }

    /// 赋值运算符 for MotionAssembly.
    MotionAssembly& operator=(MotionAssembly other);

    //
    // CONTAINER FUNCTIONS
    //

    /// Removes all inserted items: bodies, links, etc.
    void Clear();

    // Do not add the same item multiple times; also, do not remove items which haven't ever been added!
    // This will most often cause an assert() failure in debug mode.
    // Note. adding/removing items to the assembly doesn't call Update() automatically.

    /// Attach a body to this assembly.
    void AddBody(std::shared_ptr<MotionBody> body);

    //装配柔性体
    void AddFlex(const std::shared_ptr<MotionBody>& flex);

    /// Attach a shaft to this assembly.
    void AddShaft(std::shared_ptr<MotionShaft> shaft);

    /// Attach a link to this assembly.
    void AddLink(std::shared_ptr<MotionLinkBase> link);

    /// Attach a mesh to this assembly.
    void AddMesh(std::shared_ptr<fea::MotionMesh> mesh);

    /// Attach a MotionPhysicsItem object that is not a body, link, or mesh.
    void AddOtherPhysicsItem(std::shared_ptr<MotionPhysicsItem> item);

    /// Attach an arbitrary MotionPhysicsItem (e.g. MotionBody, MotionParticles, MotionLink, etc.) to the assembly.
    /// It will take care of adding it to the proper list of bodies, links, meshes, or generic physic item. (i.e. it
    /// calls AddBody(), AddShaft(), AddLink(), AddMesh(), or AddOtherPhysicsItem()). Note, you cannot call Add() during
    /// an Update (i.e. items like particle generators that are already inserted in the assembly cannot call this)
    /// because not thread safe; instead, use AddBatch().
    void Add(std::shared_ptr<MotionPhysicsItem> item);

    /// Items added in this way are added like in the Add() method, but not instantly,
    /// they are simply queued in a batch of 'to add' items, that are added automatically
    /// at the first Setup() call. This is thread safe.
    void AddBatch(std::shared_ptr<MotionPhysicsItem> item);

    /// If some items are queued for addition in the assembly, using AddBatch(), this will
    /// effectively add them and clean the batch. Called automatically at each Setup().
    void FlushBatch();

    /// Remove a body from this assembly.
    void RemoveBody(std::shared_ptr<MotionBody> body);
    /// Remove a shaft from this assembly.
    void RemoveShaft(std::shared_ptr<MotionShaft> shaft);
    /// Remove a link from this assembly.
    void RemoveLink(std::shared_ptr<MotionLinkBase> link);
    /// Remove a mesh from the assembly.
    void RemoveMesh(std::shared_ptr<fea::MotionMesh> mesh);
    /// Remove a MotionPhysicsItem object that is not a body or a link
    void RemoveOtherPhysicsItem(std::shared_ptr<MotionPhysicsItem> item);
    /// Remove arbitrary MotionPhysicsItem that was added to the assembly.
    void Remove(std::shared_ptr<MotionPhysicsItem> item);

    /// Remove all bodies from this assembly.
    void RemoveAllBodies();
    /// Remove all shafts from this assembly.
    void RemoveAllShafts();
    /// Remove all links from this assembly.
    void RemoveAllLinks();
    /// Remove all meshes from this assembly.
    void RemoveAllMeshes();
    /// Remove all physics items  not in the body, link, or mesh lists.
    void RemoveAllOtherPhysicsItems();

    /// 获取 list of bodies.
    const std::vector<std::shared_ptr<MotionBody>>& Get_bodylist() const { return bodylist; }
    /// 获取独立存储的柔性体列表。
    const std::vector<std::shared_ptr<MotionBody>>& Get_flexlist() const { return flexlist; }
    /// 获取 list of shafts.
    const std::vector<std::shared_ptr<MotionShaft>>& Get_shaftlist() const { return shaftlist; }
    /// 获取 list of links.
    const std::vector<std::shared_ptr<MotionLinkBase>>& Get_linklist() const { return linklist; }
    /// 获取 list of meshes.
    const std::vector<std::shared_ptr<fea::MotionMesh>>& Get_meshlist() const { return meshlist; }
    /// 获取 list of physics items that are not in the body or link lists.
    const std::vector<std::shared_ptr<MotionPhysicsItem>>& Get_otherphysicslist() const { return otherphysicslist; }

    /// Search a body by its name.
    std::shared_ptr<MotionBody> SearchBody(const char* name);
    //通过名字查找柔性体
     std::shared_ptr<MotionBody> SearchFlex(const char* name);
    /// Search a body by its ID
    std::shared_ptr<MotionBody> SearchBodyID(int bodyID);
    /// Search a shaft by its name.
    std::shared_ptr<MotionShaft> SearchShaft(const char* name);
    /// Search a link by its name.
    std::shared_ptr<MotionLinkBase> SearchLink(const char* name);
    /// Search a mesh by its name.
    std::shared_ptr<fea::MotionMesh> SearchMesh(const char* name);
    /// Search from other MotionPhysics items (not bodies, links, or meshes) by name.
    std::shared_ptr<MotionPhysicsItem> SearchOtherPhysicsItem(const char* name);
    /// Search a marker by its name.
    std::shared_ptr<MotionMarker> SearchMarker(const char* name);
    /// Search a marker by its unique ID.
    std::shared_ptr<MotionMarker> SearchMarker(int markID);
    /// Search an item (body, link or other MotionPhysics items) by name.
    std::shared_ptr<MotionPhysicsItem> Search(const char* name);

    //
    // STATISTICS
    //

    /// 获取 number of active bodies (so, excluding those that are sleeping or are fixed to ground).
    int GetNbodies() const { return nbodies; }
    /// 获取 number of bodies that are in sleeping mode (excluding fixed bodies).
    int GetNbodiesSleeping() const { return nbodies_sleep; }
    /// 获取 number of bodies that are fixed to ground.
    int GetNbodiesFixed() const { return nbodies_fixed; }
    /// 获取 total number of bodies added to the assembly, including the grounded and sleeping bodies.
    int GetNbodiesTotal() const { return nbodies + nbodies_fixed + nbodies_sleep; }

    /// 获取 number of shafts.
    int GetNshafts() const { return nshafts; }
    /// 获取 number of shafts that are in sleeping mode (excluding fixed shafts).
    int GetNshaftsSleeping() const { return nshafts_sleep; }
    /// 获取 number of shafts that are fixed to ground.
    int GetNshaftsFixed() const { return nshafts_fixed; }
    /// 获取 total number of shafts added to the assembly, including the grounded and sleeping shafts.
    int GetNshaftsTotal() const { return nshafts + nshafts_fixed + nshafts_sleep; }

    /// 获取 number of links.
    int GetNlinks() const { return nlinks; }

    /// 获取 number of meshes.
    int GetNmeshes() const { return nmeshes; }

    /// 获取 number of other physics items (other than bodies, links, or meshes).
    int GetNphysicsItems() const { return nphysicsitems; }

    /// 获取 number of coordinates (considering 7 coords for rigid bodies because of the 4 dof of quaternions).
    int GetNcoords() const { return ncoords; }
    /// 获取 number of degrees of freedom of the assembly.
    int GetNdof() const { return ndof; }
    /// 获取 number of scalar constraints added to the assembly, including constraints on quaternion norms.
    int GetNdoc() const { return ndoc; }
    /// 获取 number of system variables (coordinates plus the constraint multipliers, in case of quaternions).
    int GetNsysvars() const { return nsysvars; }
    /// 获取 number of coordinates (considering 6 coords for rigid bodies, 3 transl.+3rot.)
    int GetNcoords_w() const { return ncoords_w; }
    /// 获取 number of scalar constraints added to the assembly.
    int GetNdoc_w() const { return ndoc_w; }
    /// 获取 number of scalar constraints added to the assembly (only bilaterals).
    int GetNdoc_w_C() const { return ndoc_w_C; }
    /// 获取 number of scalar constraints added to the assembly (only unilaterals).
    int GetNdoc_w_D() const { return ndoc_w_D; }
    /// 获取 number of system variables (coordinates plus the constraint multipliers).
    int GetNsysvars_w() const { return nsysvars_w; }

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
    virtual void Update(double mytime, bool update_assets = true) override;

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

    // Old bookkeeping system - to be removed soon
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

    //
    // SERIALIZATION
    //

    /// Writes the hierarchy of contained bodies, markers, etc. in ASCII
    /// readable form, mostly for debugging purposes. Level is the tab spacing at the left.
    void ShowHierarchy(MotionStreamOutAscii& m_file, int level = 0) const;

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive) override;

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive) override;

    // SWAP FUNCTION

    /// Swap the contents of the two provided MotionAssembly objects.
    /// Implemented as a friend (as opposed to a member function) so classes with a MotionAssembly member can use ADL when
    /// implementing their own swap.
    friend void swap(MotionAssembly& first, MotionAssembly& second);

  protected:
    virtual void SetupInitial() override;

    std::vector<std::shared_ptr<MotionBody>> bodylist;                 ///< list of rigid bodies
    std::vector<std::shared_ptr<MotionBody>> flexlist;                 ///< 柔性体
    std::vector<std::shared_ptr<MotionShaft>> shaftlist;               ///< list of 1-D shafts
    std::vector<std::shared_ptr<MotionLinkBase>> linklist;             ///< list of joints (links)
    std::vector<std::shared_ptr<fea::MotionMesh>> meshlist;            ///< list of meshes
    std::vector<std::shared_ptr<MotionPhysicsItem>> otherphysicslist;  ///< list of other physics objects
    std::vector<std::shared_ptr<MotionPhysicsItem>> batch_to_insert;   ///< list of items to insert at once

    // Statistics:
    int nbodies;        ///< 两个列表中活动刚体和柔性体的总数
    int nbodies_sleep;  ///< number of bodies that are sleeping
    int nbodies_fixed;  ///< number of bodies that are fixed
    int nshafts;        ///< number of shafts (currently active)
    int nshafts_sleep;  ///< number of shafts that are sleeping
    int nshafts_fixed;  ///< number of shafts that are fixed
    int nlinks;         ///< number of links
    int nmeshes;        ///< number of meshes
    int nphysicsitems;  ///< number of other physics items

    int ncoords;     ///< number of scalar coordinates (including 4th dimension of quaternions) for all active bodies
    int ndoc;        ///< number of scalar constraints (including constr. on quaternions)
    int nsysvars;    ///< number of variables (coords+lagrangian mult.), i.e. = ncoords+ndoc  for all active bodies
    int ncoords_w;   ///< number of scalar coordinates when using 3 rot. dof. per body;  for all active bodies
    int ndoc_w;      ///< number of scalar constraints  when using 3 rot. dof. per body;  for all active bodies
    int nsysvars_w;  ///< number of variables when using 3 rot. dof. per body; i.e. = ncoords_w+ndoc_w
    int ndof;        ///< number of degrees of freedom, = ncoords-ndoc =  ncoords_w-ndoc_w ,
    int ndoc_w_C;    ///< number of scalar constraints C, when using 3 rot. dof. per body (excluding unilaterals)
    int ndoc_w_D;    ///< number of scalar constraints D, when using 3 rot. dof. per body (only unilaterals)

    friend class MotionSystem;
    friend class MotionSystemMulticore;
    friend class MotionSystemDistributed;
};

MOTION_CLASS_VERSION(MotionAssembly, 0)

}  // end namespace motion

#endif
