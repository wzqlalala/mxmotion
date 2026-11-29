#pragma once

#include <cstdlib>
#include <cfloat>
#include <memory>
#include <algorithm>

#include "motion/physics/System.h"
#include "motion/physics/Body.h"
#include "motion/physics/BodyAuxRef.h"
#include "motion/physics/Shaft.h"
#include "motion/physics/LinkMotorLinearSpeed.h"
#include "motion/physics/LinkMotorRotationSpeed.h"

#include "motion/math/MulticoreMath.h"

#include "motion/multicore/physics/3DOFContainer.h"
#include "motion/multicore/DataManager.h"
#include "motion/multicore/MulticoreDefines.h"
#include "motion/multicore/Settings.h"
#include "motion/multicore/Measures.h"

namespace motion {

class MotionMulticoreDataManager;
class settings_container;

/// @addtogroup 多核_physics
/// @{

/// 基类 for Motion::Multicore systems.
class MOTION_MULTICORE_API MotionSystemMulticore : public MotionSystem {

  public:
    MotionSystemMulticore();
    MotionSystemMulticore(const MotionSystemMulticore& other);
    virtual ~MotionSystemMulticore();

    virtual bool Integrate_Y() override;
    virtual void AddBody(std::shared_ptr<MotionBody> newbody) override;
    virtual void AddShaft(std::shared_ptr<MotionShaft> shaft) override;
    virtual void AddLink(std::shared_ptr<MotionLinkBase> link) override;
    virtual void AddOtherPhysicsItem(std::shared_ptr<MotionPhysicsItem> newitem) override;

    void ClearForceVariables();
    virtual void Update();
    virtual void UpdateBilaterals();
    virtual void UpdateLinks();
    virtual void UpdateOtherPhysics();
    virtual void UpdateRigidBodies();
    virtual void UpdateShafts();
    virtual void UpdateMotorLinks();
    virtual void Update3DOFBodies();
    void RecomputeThreads();

    virtual MotionBody* NewBody() override;
    virtual MotionBodyAuxRef* NewBodyAuxRef() override;

    virtual void AddMaterialSurfaceData(std::shared_ptr<MotionBody> newbody) = 0;
    virtual void UpdateMaterialSurfaceData(int index, MotionBody* body) = 0;
    virtual void Setup() override;
    virtual void SetCollisionSystemType(collision::MotionCollisionSystemType type) override;

    /// Change the default composition laws for contact surface materials
    /// (coefficient of friction, cohesion, compliance, etc.).
    virtual void SetMaterialCompositionStrategy(std::unique_ptr<MotionMaterialCompositionStrategy>&& strategy) override;

    virtual void PrintStepStats();
    unsigned int GetNumBodies();
    unsigned int GetNumShafts();
    unsigned int GetNumContacts();
    unsigned int GetNumBilaterals();

    /// 返回 time (in seconds) spent for computing the time step.
    virtual double GetTimerStep() const override;

    /// 返回 time (in seconds) for time integration, within the time step.
    virtual double GetTimerAdvance() const override;

    /// 返回 time (in seconds) for the solver, within the time step.
    /// Note that this time excludes any calls to the solver's Setup function.
    virtual double GetTimerLSsolve() const override;

    /// 返回 time (in seconds) for the solver Setup phase, within the time step.
    virtual double GetTimerLSsetup() const override;

    /// 返回 time (in seconds) for calculating/loading Jacobian information, within the time step.
    virtual double GetTimerJacobian() const override;

    /// 返回 time (in seconds) for runnning the collision detection step, within the time step.
    virtual double GetTimerCollision() const override;

    /// 返回 time (in seconds) for system setup, within the time step.
    virtual double GetTimerSetup() const override { return 0; }

    /// 返回 time (in seconds) for updating auxiliary data, within the time step.
    virtual double GetTimerUpdate() const override;

    /// Calculate current body AABBs.
    void CalculateBodyAABB();

    /// Calculate cummulative contact forces for all bodies in the system.
    /// Note that this function must be explicitly called by the user at each time where
    /// calls to GetContactableForce or ContactableTorque are made.
    virtual void CalculateContactForces() {}

    /// 返回 resultant applied force on the specified body.
    /// This resultant force includes all external applied loads acting on the body (from gravity, loads, springs,
    /// etc). However, this does *not* include any constraint forces. In particular, contact forces are not included if
    /// using the NSC formulation, but are included when using the SMC formulation.
    virtual MotionVector<> GetBodyAppliedForce(MotionBody* body) override;

    /// 返回 resultant applied torque on the specified body.
    /// This resultant torque includes all external applied loads acting on the body (from gravity, loads, springs,
    /// etc). However, this does *not* include any constraint forces. In particular, contact torques are not included if
    /// using the NSC formulation, but are included when using the SMC formulation.
    virtual MotionVector<> GetBodyAppliedTorque(MotionBody* body) override;

    /// 获取 contact force on the body with specified id.
    /// Note that ComputeContactForces must be called prior to calling this function
    /// at any time where reporting of contact forces is desired.
    virtual real3 GetBodyContactForce(uint body_id) const = 0;

    /// 获取 contact torque on the body with specified id.
    /// Note that ComputeContactForces must be called prior to calling this function
    /// at any time where reporting of contact torques is desired.
    virtual real3 GetBodyContactTorque(uint body_id) const = 0;

    /// 获取 contact force on the specified body.
    /// Note that ComputeContactForces must be called prior to calling this function
    /// at any time where reporting of contact forces is desired.
    real3 GetBodyContactForce(std::shared_ptr<MotionBody> body) const { return GetBodyContactForce(body->GetId()); }

    /// 获取 contact torque on the specified body.
    /// Note that ComputeContactForces must be called prior to calling this function
    /// at any time where reporting of contact torques is desired.
    real3 GetBodyContactTorque(std::shared_ptr<MotionBody> body) const { return GetBodyContactTorque(body->GetId()); }

    settings_container* GetSettings();

    /// 设置 number of OpenMP threads used by Motion itself, Eigen, and the collision detection system.
    /// <pre>
    ///  num_threads_motion    - used for all OpenMP constructs and thrust algorithms in Motion::Multicore.
    ///  num_threads_collision - Ignored.  Motion::Multicore sets num_threads_collision = num_threads_motion.
    ///  num_threads_eigen     - used in the Eigen sparse direct solvers and a few linear algebra operations.
    ///                          Note that Eigen enables multi-threaded execution only under certain size conditions.
    ///                          See the Eigen documentation.
    ///                          If passing 0, then num_threads_eigen = num_threads_motion.
    /// </pre>
    /// By default, num_threads_motion is set to omp_get_num_procs() and num_threads_eigen is set to 1.
    virtual void SetNumThreads(int num_threads_motion,
                               int num_threads_collision = 0,
                               int num_threads_eigen = 0) override;

    /// Enable dynamic adjustment of number of threads between the specified limits.
    /// The initial number of threads is set to min_threads.
    void EnableThreadTuning(int min_threads, int max_threads);

    /// Calculate the (linearized) bilateral constraint violations.
    /// 返回 maximum constraint violation.
    double CalculateConstraintViolation(std::vector<double>& cvec);

    MotionMulticoreDataManager* data_manager;

    int current_threads;

  protected:
    double old_timer, old_timer_cd;
    bool detect_optimal_threads;

    int detect_optimal_bins;
    std::vector<double> timer_accumulator, cd_accumulator;
    uint frame_threads, frame_bins, counter;
    std::vector<MotionLink*>::iterator it;

  private:
    std::vector<MotionLinkMotorLinearSpeed*> linmotorlist;
    std::vector<MotionLinkMotorRotationSpeed*> rotmotorlist;
};

//====================================================================================================

/// Multicore system using non-smooth contact (complementarity-based) method.
class MOTION_MULTICORE_API MotionSystemMulticoreNSC : public MotionSystemMulticore {

  public:
    MotionSystemMulticoreNSC();
    MotionSystemMulticoreNSC(const MotionSystemMulticoreNSC& other);

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionSystemMulticoreNSC* Clone() const override { return new MotionSystemMulticoreNSC(*this); }

    void ChangeSolverType(SolverType type);
    void Initialize();

    virtual MotionContactMethod GetContactMethod() const override { return MotionContactMethod::NSC; }
    virtual void AddMaterialSurfaceData(std::shared_ptr<MotionBody> newbody) override;
    virtual void UpdateMaterialSurfaceData(int index, MotionBody* body) override;

    void Add3DOFContainer(std::shared_ptr<Ch3DOFContainer> container);

    virtual void SetContactContainer(collision::MotionCollisionSystemType type) override;
    virtual void SetContactContainer(std::shared_ptr<MotionContactContainer> container) override;

    void CalculateContactForces() override;
    real CalculateKineticEnergy();
    real CalculateDualObjective();

    virtual real3 GetBodyContactForce(uint body_id) const override;
    virtual real3 GetBodyContactTorque(uint body_id) const override;
    using MotionSystemMulticore::GetBodyContactForce;
    using MotionSystemMulticore::GetBodyContactTorque;

    virtual void AssembleSystem();
    virtual void SolveSystem();
};

//====================================================================================================

/// Multicore system using smooth contact (penalty-based) method.
class MOTION_MULTICORE_API MotionSystemMulticoreSMC : public MotionSystemMulticore {

  public:
    MotionSystemMulticoreSMC();
    MotionSystemMulticoreSMC(const MotionSystemMulticoreSMC& other);

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionSystemMulticoreSMC* Clone() const override { return new MotionSystemMulticoreSMC(*this); }

    virtual MotionContactMethod GetContactMethod() const override { return MotionContactMethod::SMC; }
    virtual void AddMaterialSurfaceData(std::shared_ptr<MotionBody> newbody) override;
    virtual void UpdateMaterialSurfaceData(int index, MotionBody* body) override;

    virtual void Setup() override;
    virtual void SetCollisionSystemType(collision::MotionCollisionSystemType type) override;
    virtual void SetContactContainer(collision::MotionCollisionSystemType type) override;
    virtual void SetContactContainer(std::shared_ptr<MotionContactContainer> container) override;

    virtual real3 GetBodyContactForce(uint body_id) const override;
    virtual real3 GetBodyContactTorque(uint body_id) const override;
    using MotionSystemMulticore::GetBodyContactForce;
    using MotionSystemMulticore::GetBodyContactTorque;

    virtual void PrintStepStats() override;

    double GetTimerProcessContact() const {
        return data_manager->system_timer.GetTime("MotionIterativeSolverMulticoreSMC_ProcessContact");
    }
};

/// @} 多核_physics

}  // end namespace motion
