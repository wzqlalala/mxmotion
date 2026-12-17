#ifndef MOTION_CONTACT_SMC_H
#define MOTION_CONTACT_SMC_H

#include <cmath>
#include <algorithm>
#include <limits>
#include <stdexcept>
#include <typeinfo>

#include "motion/collision/CollisionModel.h"
#include "motion/collision/ContactGeometry.h"
#include "motion/core/Frame.h"
#include "motion/core/Matrix.h"
#include "motion/solver/KblockGeneric.h"
#include "motion/solver/SystemDescriptor.h"
#include "motion/physics/ContactContainer.h"
#include "motion/physics/Body.h"
#include "motion/physics/BodyAuxRef.h"
#include "motion/physics/ContactTuple.h"
#include "motion/physics/MaterialSurfaceSMC.h"
#include "motion/physics/SystemSMC.h"
#include "motion/timestepper/State.h"

namespace motion {

/// Default implementation of the SMC normal and tangential force calculation.
class MotionDefaultContactForceSMC : public MotionSystemSMC::MotionContactForceSMC {
  public:
    struct Settings {
        double step;
        bool use_material_properties;
        MotionSystemSMC::ContactForceModel contact_model;
        MotionSystemSMC::AdhesionForceModel adhesion_model;
        MotionSystemSMC::TangentialDisplacementModel tangential_model;
        double characteristic_velocity;
        double slip_velocity;
    };

    static Settings CaptureSettings(const MotionSystemSMC& sys) {
        return {sys.GetStep(), sys.UsingMaterialProperties(), sys.GetContactForceModel(),
                sys.GetAdhesionForceModel(), sys.GetTangentialDisplacementModel(),
                sys.GetCharacteristicImpactVelocity(), sys.GetSlipVelocityThreshold()};
    }

    MotionVector<> CalculateForce(const MotionSystemSMC& sys, const MotionVector<>& normal,
        const MotionVector<>& p1, const MotionVector<>& p2, const MotionVector<>& v1, const MotionVector<>& v2,
        const MotionMaterialCompositeSMC& material, double depth, double radius,
        double mass1, double mass2) const override {
        if (depth <= 0)
            return MotionVector<>(0, 0, 0);
        return CalculateForceWithSettings(CaptureSettings(sys), normal, p1, p2, v1, v2,
                                          material, depth, radius, mass1, mass2);
    }

    /// Default SMC force calculation algorithm.
    /// This implementation depends on various settings specified at the MotionSystemSMC level (such as normal force model,
    /// tangential force model, use of material physical properties, etc).
    static MotionVector<> CalculateForceWithSettings(
        const Settings& settings,              ///< immutable containing-system settings
        const MotionVector<>& normal_dir,       ///< normal contact direction (expressed in global frame)
        const MotionVector<>& p1,               ///< most penetrated point on obj1 (expressed in global frame)
        const MotionVector<>& p2,               ///< most penetrated point on obj2 (expressed in global frame)
        const MotionVector<>& vel1,             ///< velocity of contact point on obj1 (expressed in global frame)
        const MotionVector<>& vel2,             ///< velocity of contact point on obj2 (expressed in global frame)
        const MotionMaterialCompositeSMC& mat,  ///< composite material for contact pair
        double delta,                       ///< overlap in normal direction
        double eff_radius,                  ///< effective radius of curvature at contact
        double mass1,                       ///< mass of obj1
        double mass2                        ///< mass of obj2
        ) {
        // Set 接触力 to zero if no penetration.
        if (delta <= 0) {
            return MotionVector<>(0, 0, 0);
        }

        // Extract parameters from containing system
        double dT = settings.step;
        bool use_mat_props = settings.use_material_properties;
        MotionSystemSMC::ContactForceModel contact_model = settings.contact_model;
        MotionSystemSMC::AdhesionForceModel adhesion_model = settings.adhesion_model;
        MotionSystemSMC::TangentialDisplacementModel tdispl_model = settings.tangential_model;
        const bool use_impact = mat.normal_force_law == MotionSMCNormalForceLaw::Impact;

        // Relative velocity at contact
        MotionVector<> relvel = vel2 - vel1;
        double relvel_n_mag = relvel.Dot(normal_dir);
        MotionVector<> relvel_n = relvel_n_mag * normal_dir;
        MotionVector<> relvel_t = relvel - relvel_n;
        double relvel_t_mag = relvel_t.Length();

        // Calculate effective mass
        double eff_mass = mass1 * mass2 / (mass1 + mass2);

        // Calculate stiffness and viscous damping coefficients.
        // All models use the following formulas for normal and tangential forces:
        //     Fn = kn * delta_n - gn * v_n
        //     Ft = kt * delta_t - gt * v_t
        double kn = 0;
        double kt = 0;
        double gn = 0;
        double gt = 0;

        double eps = std::numeric_limits<double>::epsilon();

        switch (contact_model) {
            case MotionSystemSMC::Flores:
                // Currently not implemented.  Fall through to Hooke.
            case MotionSystemSMC::Hooke:
                if (use_mat_props) {
                    double tmp_k = (16.0 / 15) * std::sqrt(eff_radius) * mat.E_eff;
                    double v2 = settings.characteristic_velocity * settings.characteristic_velocity;
                    double loge = (mat.cr_eff < eps) ? std::log(eps) : std::log(mat.cr_eff);
                    loge = (mat.cr_eff > 1 - eps) ? std::log(1 - eps) : loge;
                    double tmp_g = 1 + std::pow(MOTION_PI / loge, 2);
                    kn = tmp_k * std::pow(eff_mass * v2 / tmp_k, 1.0 / 5);
                    kt = kn;
                    gn = std::sqrt(4 * eff_mass * kn / tmp_g);
                    gt = gn;
                } else {
                    kn = mat.kn;
                    kt = mat.kt;
                    gn = eff_mass * mat.gn;
                    gt = eff_mass * mat.gt;
                }

                break;

            case MotionSystemSMC::Hertz:
                if (use_mat_props) {
                    double sqrt_Rd = std::sqrt(eff_radius * delta);
                    double Sn = 2 * mat.E_eff * sqrt_Rd;
                    double St = 8 * mat.G_eff * sqrt_Rd;
                    double loge = (mat.cr_eff < eps) ? std::log(eps) : std::log(mat.cr_eff);
                    double beta = loge / std::sqrt(loge * loge + MOTION_PI * MOTION_PI);
                    kn = (2.0 / 3) * Sn;
                    kt = St;
                    gn = -2 * std::sqrt(5.0 / 6) * beta * std::sqrt(Sn * eff_mass);
                    gt = -2 * std::sqrt(5.0 / 6) * beta * std::sqrt(St * eff_mass);
                } else {
                    double tmp = eff_radius * std::sqrt(delta);
                    kn = tmp * mat.kn;
                    kt = tmp * mat.kt;
                    gn = tmp * eff_mass * mat.gn;
                    gt = tmp * eff_mass * mat.gt;
                }

                break;

            case MotionSystemSMC::PlainCoulomb:
                if (use_mat_props) {
                    double sqrt_Rd = std::sqrt(delta);
                    double Sn = 2 * mat.E_eff * sqrt_Rd;
                    double loge = (mat.cr_eff < eps) ? std::log(eps) : std::log(mat.cr_eff);
                    double beta = loge / std::sqrt(loge * loge + MOTION_PI * MOTION_PI);
                    kn = (2.0 / 3) * Sn;
                    gn = -2 * std::sqrt(5.0 / 6) * beta * std::sqrt(Sn * eff_mass);
                } else {
                    double tmp = std::sqrt(delta);
                    kn = tmp * mat.kn;
                    gn = tmp * mat.gn;
                }

                kt = 0;
                gt = 0;

                {
                    double forceN = use_impact
                        ? EvaluateImpactNormalForce(mat.impact_stiffness, mat.impact_damping,
                                                   mat.impact_exponent, mat.impact_dmax, delta, relvel_n_mag)
                        : kn * delta - gn * relvel_n_mag;
                    if (forceN < 0)
                        forceN = 0;
                    // 静/动摩擦区分：静止用静摩擦 mu_eff，滑动衰减到动摩擦 mu_k_eff（与 tanh(5v) 同速度尺度）
                    const double mu_v = mat.mu_k_eff + (mat.mu_eff - mat.mu_k_eff) * (1.0 - std::tanh(5.0 * relvel_t_mag));
                    double forceT = mu_v * std::tanh(5.0 * relvel_t_mag) * forceN;
                    switch (adhesion_model) {
                        case MotionSystemSMC::AdhesionForceModel::Perko:
                            // Currently not implemented.  Fall through to Constant.
                        case MotionSystemSMC::AdhesionForceModel::Constant:
                            forceN -= mat.adhesion_eff;
                            break;
                        case MotionSystemSMC::AdhesionForceModel::DMT:
                            forceN -= mat.adhesionMultDMT_eff * sqrt(eff_radius);
                            break;
                    }
                    MotionVector<> force = forceN * normal_dir;
                    if (relvel_t_mag >= settings.slip_velocity)
                        force -= (forceT / relvel_t_mag) * relvel_t;

                    return force;
                }
        }

        // Tangential displacement (magnitude)
        double delta_t = 0;
        switch (tdispl_model) {
            case MotionSystemSMC::OneStep:
                delta_t = relvel_t_mag * dT;
                break;
            case MotionSystemSMC::MultiStep:
                //// TODO: implement proper MultiStep mode
                delta_t = relvel_t_mag * dT;
                break;
            default:
                break;
        }

        // Calculate the magnitudes of the normal and tangential 接触力s
        double forceN = use_impact
            ? EvaluateImpactNormalForce(mat.impact_stiffness, mat.impact_damping,
                                       mat.impact_exponent, mat.impact_dmax, delta, relvel_n_mag)
            : kn * delta - gn * relvel_n_mag;
        double forceT = kt * delta_t + gt * relvel_t_mag;

        // If the resulting normal 接触力 is negative, the two shapes are moving
        // away from each other so fast that no 接触力 is generated.
        if (forceN < 0) {
            forceN = 0;
            forceT = 0;
        }

        // Include adhesion force
        switch (adhesion_model) {
            case MotionSystemSMC::AdhesionForceModel::Perko:
                // Currently not implemented.  Fall through to Constant.
            case MotionSystemSMC::AdhesionForceModel::Constant:
                forceN -= mat.adhesion_eff;
                break;
            case MotionSystemSMC::AdhesionForceModel::DMT:
                forceN -= mat.adhesionMultDMT_eff * sqrt(eff_radius);
                break;
        }

        // Coulomb law
        // 静/动摩擦区分钳制：低速上限静摩擦，滑动段衰减到动摩擦
        const double mu_v = mat.mu_k_eff + (mat.mu_eff - mat.mu_k_eff) * (1.0 - std::tanh(5.0 * relvel_t_mag));
        forceT = std::min<double>(forceT, mu_v * std::abs(forceN));

        // Accumulate normal and tangential forces
        MotionVector<> force = forceN * normal_dir;
        if (relvel_t_mag >= settings.slip_velocity)
            force -= (forceT / relvel_t_mag) * relvel_t;

        return force;
    }
};

/// 类： smooth (penalty-based) contact between two generic contactable objects.
/// Ta and Tb are of MotionContactable sub classes.
template <class Ta, class Tb>
class MotionContactSMC : public MotionContactTuple<Ta, Tb> {
  public:
    typedef typename MotionContactTuple<Ta, Tb>::typecarr_a typecarr_a;
    typedef typename MotionContactTuple<Ta, Tb>::typecarr_b typecarr_b;

  private:
    struct MotionContactJacobian {
        MotionKblockGeneric m_KRM;        ///< sum of scaled K and R, with pointers to sparse variables
        MotionMatrixDynamic<double> m_K;  ///< K = dQ/dx
        MotionMatrixDynamic<double> m_R;  ///< R = dQ/dv
    };

    MotionVector<> m_force;        ///< 接触力 on objB
    MotionContactJacobian* m_Jac;  ///< contact Jacobian data
    bool m_refresh_rigid_contact = false;
    MotionMaterialCompositeSMC m_material;
    MotionVector<> m_local_p1, m_local_p2;
    MotionVector<> m_step_normal;
    double m_depth_offset = 0;
    std::shared_ptr<const collision::MotionContactGeometry> m_geometry;
    const collision::MotionCollisionModel* m_geometry_modelA = nullptr;
    const collision::MotionCollisionModel* m_geometry_modelB = nullptr;
    MotionCoordsys<> m_cog_to_collisionA, m_cog_to_collisionB;
    MotionVector<> m_seed_normal_localA;
    struct JacobianForceContext {
        MotionDefaultContactForceSMC::Settings settings;
        double deadband, radius, mass1, mass2;
    };
    struct DeferredJacobian {
        MotionState xA, xB;
        MotionStateDelta wA, wB;
        MotionMaterialCompositeSMC material;
        collision::MotionContactGeometryResult geometry;
        JacobianForceContext force;
        double perturbation;
        bool active;
    };
    // Cache only the evaluation schedule, never an approximate state. Every
    // Refresh replaces this exact snapshot; unused end-of-step tangents need
    // not be calculated. Published matrix pointers retain the eager contract.
    std::unique_ptr<DeferredJacobian> m_deferred_jacobian;
    mutable bool m_jacobian_dirty = false;
    mutable bool m_jacobian_exposed = false;

    void EnsureJacobiansCurrent() {
        if (!m_Jac || !m_jacobian_dirty)
            return;
        auto& saved = *m_deferred_jacobian;
        if (!saved.active) {
            m_Jac->m_K.setZero();
            m_Jac->m_R.setZero();
        } else {
            CalculateJacobiansAtState(saved.material, saved.xA, saved.wA, saved.xB, saved.wB,
                                      saved.perturbation, &saved.force, &saved.geometry);
        }
        m_jacobian_dirty = false;
    }

    bool CanDeferJacobians() const {
        const auto* sys = static_cast<const MotionSystemSMC*>(this->container->GetSystem());
        // Custom force algorithms/body implementations may observe mutable
        // external state. Preserve their original eager evaluation schedule.
        auto standard_body = [](const auto* body) {
            return typeid(*body) == typeid(MotionBody) || typeid(*body) == typeid(MotionBodyAuxRef);
        };
        return m_refresh_rigid_contact && !m_jacobian_exposed &&
               typeid(sys->GetContactForceAlgorithm()) == typeid(MotionDefaultContactForceSMC) &&
               (!m_geometry || collision::CanDeferContactGeometry(m_geometry.get())) &&
               standard_body(this->objA) && standard_body(this->objB);
    }

  public:
    MotionContactSMC() : m_Jac(NULL) {}

    MotionContactSMC(MotionContactContainer* mcontainer,           ///< 接触容器
                 Ta* mobjA,                                ///< collidable object A
                 Tb* mobjB,                                ///< collidable object B
                 const collision::MotionCollisionInfo& cinfo,  ///< data for the collision pair
                 const MotionMaterialCompositeSMC& mat         ///< composite material
                 )
        : MotionContactTuple<Ta, Tb>(mcontainer, mobjA, mobjB, cinfo), m_Jac(NULL) {
        Reset(mobjA, mobjB, cinfo, mat);
    }

    ~MotionContactSMC() { delete m_Jac; }

    /// Get the 接触力, if computed, in contact coordinate system
    virtual MotionVector<> GetContactForce() const override { return this->contact_plane.transpose() * m_force; }

    /// 获取 contact penetration (positive if there is overlap).
    double GetContactPenetration() const { return -this->norm_dist; }

    /// Get the 接触力, expressed in the frame of the contact.
    MotionVector<> GetContactForceAbs() const { return m_force; }

    MotionVector<> GetContactForceApplicationPointA() const override {
        return m_geometry ? 0.5 * (this->p1 + this->p2) : this->p1;
    }
    MotionVector<> GetContactForceApplicationPointB() const override {
        return m_geometry ? 0.5 * (this->p1 + this->p2) : this->p2;
    }

    /// Access the proxy to the Jacobian.
    const MotionKblockGeneric* GetJacobianKRM() const {
        m_jacobian_exposed = true;
        const_cast<MotionContactSMC*>(this)->EnsureJacobiansCurrent();
        return m_Jac ? &(m_Jac->m_KRM) : NULL;
    }
    const MotionMatrixDynamic<double>* GetJacobianK() const {
        m_jacobian_exposed = true;
        const_cast<MotionContactSMC*>(this)->EnsureJacobiansCurrent();
        return m_Jac ? &(m_Jac->m_K) : NULL;
    }
    const MotionMatrixDynamic<double>* GetJacobianR() const {
        m_jacobian_exposed = true;
        const_cast<MotionContactSMC*>(this)->EnsureJacobiansCurrent();
        return m_Jac ? &(m_Jac->m_R) : NULL;
    }

    /// Reinitialize this contact for reuse.
    void Reset(Ta* mobjA,                                ///< collidable object A
               Tb* mobjB,                                ///< collidable object B
               const collision::MotionCollisionInfo& cinfo,  ///< data for the collision pair
               const MotionMaterialCompositeSMC& mat         ///< composite material
    ) {
        // Reset geometric information
        this->Reset_cinfo(mobjA, mobjB, cinfo);

        // Note: cinfo.distance is the same as this->norm_dist.
        assert(cinfo.distance < 0);

        auto sys = static_cast<MotionSystemSMC*>(this->container->GetSystem());
        auto bodyA = dynamic_cast<MotionBody*>(this->objA);
        auto bodyB = dynamic_cast<MotionBody*>(this->objB);
        m_geometry.reset();
        m_geometry_modelA = nullptr;
        m_geometry_modelB = nullptr;
        m_jacobian_dirty = false;
        m_refresh_rigid_contact = sys->GetStiffContact() && bodyA && bodyB;
        if (m_refresh_rigid_contact) {
            // State coordinates belong to COG, including for BodyAuxRef. Keep
            // these material points fixed for this step's collision manifold.
            m_material = mat;
            m_local_p1 = bodyA->Point_World2Body(this->p1);
            m_local_p2 = bodyB->Point_World2Body(this->p2);
            m_step_normal = this->normal;
            m_depth_offset = -cinfo.distance - Vdot(this->p1 - this->p2, m_step_normal);
            if (cinfo.geometry) {
                m_geometry = cinfo.geometry;
                m_geometry_modelA = cinfo.modelA;
                m_geometry_modelB = cinfo.modelB;
                const MotionCoordsys<> cogA(bodyA->GetPos(), bodyA->GetRot());
                const MotionCoordsys<> cogB(bodyB->GetPos(), bodyB->GetRot());
                m_cog_to_collisionA = CollisionOffset(cogA, this->objA->GetCsysForCollisionModel());
                m_cog_to_collisionB = CollisionOffset(cogB, this->objB->GetCsysForCollisionModel());
                m_seed_normal_localA = cogA.TransformDirectionParentToLocal(m_step_normal);
            }
            CreateJacobians();
            RefreshForCurrentState();
            return;
        }
        // Reused contacts must not retain a tangent after stiff contact is disabled.
        if (!sys->GetStiffContact()) {
            delete m_Jac;
            m_Jac = nullptr;
            m_deferred_jacobian.reset();
        }

        // Calculate 接触力.
        m_force = CalculateForce(-this->norm_dist,                            // overlap (here, always positive)
                                 this->normal,                                // normal contact direction
                                 this->objA->GetContactPointSpeed(this->p1),  // velocity of contact point on objA
                                 this->objB->GetContactPointSpeed(this->p2),  // velocity of contact point on objB
                                 mat                                          // composite material for contact pair
        );

        // Set up and compute Jacobian matrices.
        if (static_cast<MotionSystemSMC*>(this->container->GetSystem())->GetStiffContact()) {
            CreateJacobians();
            CalculateJacobians(mat);
        }
    }

    /// Refresh current geometry within the immutable candidate group discovered
    /// by this step's narrow phase. No new broad-phase pairs are discovered here.
    void RefreshForCurrentState() {
        if (!m_refresh_rigid_contact)
            return;
        MotionState xA(this->objA->ContactableGet_ndof_x(), nullptr);
        MotionState xB(this->objB->ContactableGet_ndof_x(), nullptr);
        MotionStateDelta wA(this->objA->ContactableGet_ndof_w(), nullptr);
        MotionStateDelta wB(this->objB->ContactableGet_ndof_w(), nullptr);
        this->objA->ContactableGetStateBlock_x(xA);
        this->objB->ContactableGetStateBlock_x(xB);
        this->objA->ContactableGetStateBlock_w(wA);
        this->objB->ContactableGetStateBlock_w(wB);
        const auto geometry = EvaluateRigidGeometry(xA, xB);
        this->p1 = geometry.pointA;
        this->p2 = geometry.pointB;
        this->normal = geometry.normal;
        this->norm_dist = geometry.distance;
        MotionVector<> vx, vy, vz;
        XdirToDxDyDz(this->normal, VECT_Y, vx, vy, vz);
        this->contact_plane.Set_A_axis(vx, vy, vz);
        const MotionVector<> applicationA = GetContactForceApplicationPointA();
        const MotionVector<> applicationB = GetContactForceApplicationPointB();
        m_force = geometry.active
            ? CalculateForceAtPoints(-geometry.distance, geometry.normal, geometry.pointA, geometry.pointB,
                                      RigidPointSpeedAtWorldPoint(applicationA, xA, wA),
                                      RigidPointSpeedAtWorldPoint(applicationB, xB, wB), m_material)
            : MotionVector<>(0, 0, 0);
        if (CanDeferJacobians()) {
            if (!m_deferred_jacobian)
                m_deferred_jacobian.reset(new DeferredJacobian);
            auto& saved = *m_deferred_jacobian;
            saved.xA = xA; saved.wA = wA; saved.xB = xB; saved.wB = wB;
            saved.geometry = geometry;
            saved.material = m_material;
            const auto* sys = static_cast<const MotionSystemSMC*>(this->container->GetSystem());
            saved.force = {MotionDefaultContactForceSMC::CaptureSettings(*sys),
                           sys->GetContactPenetrationDeadband(), this->eff_radius,
                           this->objA->GetContactableMass(), this->objB->GetContactableMass()};
            const double inactive_depth = m_material.normal_force_law == MotionSMCNormalForceLaw::Impact
                                              ? 0 : saved.force.deadband;
            const double depth = -this->norm_dist - inactive_depth;
            saved.active = depth > 0;
            double lever = 1 + std::max(m_local_p1.Length(), m_local_p2.Length());
            if (m_geometry)
                lever = 1 + std::max((this->p1 - MotionVector<>(xA.segment(0, 3))).Length(),
                                     (this->p2 - MotionVector<>(xB.segment(0, 3))).Length());
            saved.perturbation = std::min(1e-5, 0.1 * depth / lever);
            m_jacobian_dirty = true;
        } else {
            CalculateJacobians(m_material);
        }
    }

    static MotionCoordsys<> CollisionOffset(const MotionCoordsys<>& cog, const MotionCoordsys<>& collision_ref) {
        return MotionCoordsys<>(cog.TransformPointParentToLocal(collision_ref.pos),
                               cog.rot.GetConjugate() * collision_ref.rot);
    }

    static MotionCoordsys<> CollisionFrame(const MotionState& state, const MotionCoordsys<>& offset) {
        const MotionCoordsys<> cog(state.segment(0, 7));
        return MotionCoordsys<>(cog.TransformPointLocalToParent(offset.pos), cog.rot * offset.rot);
    }

    /// Pure state evaluation shared by the residual and every Jacobian column.
    /// Seed anchors and REF offsets remain immutable throughout the step, so
    /// repeated calls and FD evaluation order cannot move the reference hint.
    collision::MotionContactGeometryResult EvaluateRigidGeometry(const MotionState& xA,
                                                                 const MotionState& xB) const {
        const MotionVector<> seedA = this->objA->GetContactPoint(m_local_p1, xA);
        const MotionVector<> seedB = this->objB->GetContactPoint(m_local_p2, xB);
        collision::MotionContactGeometryResult result;
        if (m_geometry) {
            result = m_geometry->Evaluate(m_geometry_modelA, CollisionFrame(xA, m_cog_to_collisionA),
                                          m_geometry_modelB, CollisionFrame(xB, m_cog_to_collisionB),
                                          0.5 * (seedA + seedB));
            if (result.supported) {
                if (!result.active) {
                    // The provider leaves inactive witnesses unspecified. Derive
                    // deterministic diagnostics from the immutable seeds instead.
                    result.pointA = seedA;
                    result.pointB = seedB;
                    result.normal = MotionCoordsys<>(xA.segment(0, 7)).TransformDirectionLocalToParent(m_seed_normal_localA);
                    result.distance = std::isfinite(result.distance) ? std::max(0.0, result.distance) : 0.0;
                    return result;
                }
                const double nlen = result.normal.Length();
                if (!std::isfinite(result.distance) || !std::isfinite(nlen) || nlen <= 0 ||
                    !std::isfinite(result.pointA.Length()) || !std::isfinite(result.pointB.Length()))
                    throw std::runtime_error("SMC contact geometry produced a nonfinite or invalid witness");
                result.normal /= nlen;
                result.active = result.distance < 0;
                return result;
            }
        }
        // Metadata-free rigid contacts retain their legacy material manifold.
        result.supported = true;
        result.pointA = seedA;
        result.pointB = seedB;
        result.normal = m_step_normal;
        result.distance = -(m_depth_offset + Vdot(seedA - seedB, m_step_normal));
        result.active = result.distance < 0;
        return result;
    }

    static MotionVector<> RigidPointSpeedAtWorldPoint(const MotionVector<>& point,
                                                      const MotionState& x, const MotionStateDelta& w) {
        const MotionCoordsys<> cog(x.segment(0, 7));
        return MotionVector<>(w.segment(0, 3)) +
            Vcross(cog.TransformDirectionLocalToParent(MotionVector<>(w.segment(3, 3))), point - cog.pos);
    }

    static MotionVector<> RigidPointSpeed(const MotionVector<>& local_point,
                                         const MotionState& x, const MotionStateDelta& w) {
        const MotionCoordsys<> frame(x.segment(0, 7));
        const MotionVector<> linear(w.segment(0, 3));
        const MotionVector<> omega_local(w.segment(3, 3));
        return linear + Vcross(frame.TransformDirectionLocalToParent(omega_local),
                               frame.TransformDirectionLocalToParent(local_point));
    }

    /// Calculate 接触力, expressed in absolute coordinates.
    MotionVector<> CalculateForce(
        double delta,                      ///< overlap in normal direction
        const MotionVector<>& normal_dir,      ///< normal contact direction (expressed in global frame)
        const MotionVector<>& vel1,            ///< velocity of contact point on objA (expressed in global frame)
        const MotionVector<>& vel2,            ///< velocity of contact point on objB (expressed in global frame)
        const MotionMaterialCompositeSMC& mat  ///< composite material for contact pair
    ) {
        return CalculateForceAtPoints(delta, normal_dir, this->p1, this->p2, vel1, vel2, mat);
    }

    MotionVector<> CalculateForceAtPoints(double delta, const MotionVector<>& normal_dir,
                                          const MotionVector<>& pointA, const MotionVector<>& pointB,
                                          const MotionVector<>& vel1, const MotionVector<>& vel2,
                                          const MotionMaterialCompositeSMC& mat) {
        // Set 接触力 to zero if no penetration.
        if (delta <= 0) {
            return MotionVector<>(0, 0, 0);
        }

        // Use current SMC algorithm to calculate the force
        MotionSystemSMC* sys = static_cast<MotionSystemSMC*>(this->container->GetSystem());

        // Legacy zero-force deadband is retained for compatibility. It is not
        // a penetration cap or IMPACT's depth at which damping becomes full.
        if (mat.normal_force_law != MotionSMCNormalForceLaw::Impact) {
            const double deadband = sys->GetContactPenetrationDeadband();
            if (delta <= deadband) {
                return MotionVector<>(0, 0, 0);
            }
            delta -= deadband;
        }
        return sys->GetContactForceAlgorithm().CalculateForce(*sys,                                        //
                                                              normal_dir, pointA, pointB, vel1, vel2,  //
                                                              mat,                                         //
                                                              delta, this->eff_radius,                     //
                                                              this->objA->GetContactableMass(),            //
                                                              this->objB->GetContactableMass()             //
        );

        /*
        // Extract parameters from containing system
        MotionSystemSMC* sys = static_cast<MotionSystemSMC*>(this->container->GetSystem());
        double dT = sys->GetStep();
        bool use_mat_props = sys->UsingMaterialProperties();
        MotionSystemSMC::ContactForceModel contact_model = sys->GetContactForceModel();
        MotionSystemSMC::AdhesionForceModel adhesion_model = sys->GetAdhesionForceModel();
        MotionSystemSMC::TangentialDisplacementModel tdispl_model = sys->GetTangentialDisplacementModel();

        // Relative velocity at contact
        MotionVector<> relvel = vel2 - vel1;
        double relvel_n_mag = relvel.Dot(normal_dir);
        MotionVector<> relvel_n = relvel_n_mag * normal_dir;
        MotionVector<> relvel_t = relvel - relvel_n;
        double relvel_t_mag = relvel_t.Length();

        // Calculate effective mass
        double eff_mass = this->objA->GetContactableMass() * this->objB->GetContactableMass() /
                          (this->objA->GetContactableMass() + this->objB->GetContactableMass());

        // Calculate stiffness and viscous damping coefficients.
        // All models use the following formulas for normal and tangential forces:
        //     Fn = kn * delta_n - gn * v_n
        //     Ft = kt * delta_t - gt * v_t
        double kn = 0;
        double kt = 0;
        double gn = 0;
        double gt = 0;

        double eps = std::numeric_limits<double>::epsilon();

        switch (contact_model) {
            case MotionSystemSMC::Flores:
                // Currently not implemented.  Fall through to Hooke.
            case MotionSystemSMC::Hooke:
                if (use_mat_props) {
                    double tmp_k = (16.0 / 15) * std::sqrt(this->eff_radius) * mat.E_eff;
                    double v2 = sys->GetCharacteristicImpactVelocity() * sys->GetCharacteristicImpactVelocity();
                    double loge = (mat.cr_eff < eps) ? std::log(eps) : std::log(mat.cr_eff);
                    loge = (mat.cr_eff > 1 - eps) ? std::log(1 - eps) : loge;
                    double tmp_g = 1 + std::pow(MOTION_PI / loge, 2);
                    kn = tmp_k * std::pow(eff_mass * v2 / tmp_k, 1.0 / 5);
                    kt = kn;
                    gn = std::sqrt(4 * eff_mass * kn / tmp_g);
                    gt = gn;
                } else {
                    kn = mat.kn;
                    kt = mat.kt;
                    gn = eff_mass * mat.gn;
                    gt = eff_mass * mat.gt;
                }

                break;

            case MotionSystemSMC::Hertz:
                if (use_mat_props) {
                    double sqrt_Rd = std::sqrt(this->eff_radius * delta);
                    double Sn = 2 * mat.E_eff * sqrt_Rd;
                    double St = 8 * mat.G_eff * sqrt_Rd;
                    double loge = (mat.cr_eff < eps) ? std::log(eps) : std::log(mat.cr_eff);
                    double beta = loge / std::sqrt(loge * loge + MOTION_PI * MOTION_PI);
                    kn = (2.0 / 3) * Sn;
                    kt = St;
                    gn = -2 * std::sqrt(5.0 / 6) * beta * std::sqrt(Sn * eff_mass);
                    gt = -2 * std::sqrt(5.0 / 6) * beta * std::sqrt(St * eff_mass);
                } else {
                    double tmp = this->eff_radius * std::sqrt(delta);
                    kn = tmp * mat.kn;
                    kt = tmp * mat.kt;
                    gn = tmp * eff_mass * mat.gn;
                    gt = tmp * eff_mass * mat.gt;
                }

                break;

            case MotionSystemSMC::PlainCoulomb:
                if (use_mat_props) {
                    double sqrt_Rd = std::sqrt(delta);
                    double Sn = 2 * mat.E_eff * sqrt_Rd;
                    double loge = (mat.cr_eff < eps) ? std::log(eps) : std::log(mat.cr_eff);
                    double beta = loge / std::sqrt(loge * loge + MOTION_PI * MOTION_PI);
                    kn = (2.0 / 3) * Sn;
                    gn = -2 * std::sqrt(5.0 / 6) * beta * std::sqrt(Sn * eff_mass);
                } else {
                    double tmp = std::sqrt(delta);
                    kn = tmp * mat.kn;
                    gn = tmp * mat.gn;
                }

                kt = 0;
                gt = 0;

                {
                    double forceN = kn * delta - gn * relvel_n_mag;
                    if (forceN < 0)
                        forceN = 0;
                    // 静/动摩擦区分：静止用静摩擦 mu_eff，滑动衰减到动摩擦 mu_k_eff（与 tanh(5v) 同速度尺度）
                    const double mu_v = mat.mu_k_eff + (mat.mu_eff - mat.mu_k_eff) * (1.0 - std::tanh(5.0 * relvel_t_mag));
                    double forceT = mu_v * std::tanh(5.0 * relvel_t_mag) * forceN;
                    switch (adhesion_model) {
                        case MotionSystemSMC::AdhesionForceModel::Perko:
                            // Currently not implemented.  Fall through to Constant.
                        case MotionSystemSMC::AdhesionForceModel::Constant:
                            forceN -= mat.adhesion_eff;
                            break;
                        case MotionSystemSMC::AdhesionForceModel::DMT:
                            forceN -= mat.adhesionMultDMT_eff * sqrt(this->eff_radius);
                            break;
                    }
                    MotionVector<> force = forceN * normal_dir;
                    if (relvel_t_mag >= sys->GetSlipVelocityThreshold())
                        force -= (forceT / relvel_t_mag) * relvel_t;

                    return force;
                }
        }

        // Tangential displacement (magnitude)
        double delta_t = 0;
        switch (tdispl_model) {
            case MotionSystemSMC::OneStep:
                delta_t = relvel_t_mag * dT;
                break;
            case MotionSystemSMC::MultiStep:
                //// TODO: implement proper MultiStep mode
                delta_t = relvel_t_mag * dT;
                break;
            default:
                break;
        }

        // Calculate the magnitudes of the normal and tangential 接触力s
        double forceN = kn * delta - gn * relvel_n_mag;
        double forceT = kt * delta_t + gt * relvel_t_mag;

        // If the resulting normal 接触力 is negative, the two shapes are moving
        // away from each other so fast that no 接触力 is generated.
        if (forceN < 0) {
            forceN = 0;
            forceT = 0;
        }

        // Include adhesion force
        switch (adhesion_model) {
            case MotionSystemSMC::AdhesionForceModel::Perko:
                // Currently not implemented.  Fall through to Constant.
            case MotionSystemSMC::AdhesionForceModel::Constant:
                forceN -= mat.adhesion_eff;
                break;
            case MotionSystemSMC::AdhesionForceModel::DMT:
                forceN -= mat.adhesionMultDMT_eff * sqrt(this->eff_radius);
                break;
        }

        // Coulomb law
        // 静/动摩擦区分钳制：低速上限静摩擦，滑动段衰减到动摩擦
        const double mu_v = mat.mu_k_eff + (mat.mu_eff - mat.mu_k_eff) * (1.0 - std::tanh(5.0 * relvel_t_mag));
        forceT = std::min<double>(forceT, mu_v * std::abs(forceN));

        // Accumulate normal and tangential forces
        MotionVector<> force = forceN * normal_dir;
        if (relvel_t_mag >= sys->GetSlipVelocityThreshold())
            force -= (forceT / relvel_t_mag) * relvel_t;

        return force;
        */
    }

  private:
    // Geometry depends on position state, not velocity. Reuse the identical
    // explicit result within one tangent evaluation while still calling the
    // force algorithm separately for every finite-difference velocity column.
    void CalculateQRigidWithGeometry(const MotionState& stateA_x,
                                     const MotionStateDelta& stateA_w,
                                     const MotionState& stateB_x,
                                     const MotionStateDelta& stateB_w,
                                     const MotionMaterialCompositeSMC& mat,
                                     const collision::MotionContactGeometryResult& geometry,
                                     MotionVectorDynamic<>& Q,
                                     const JacobianForceContext* context = nullptr) {
        Q.setZero();
        if (!geometry.active)
            return;
        const MotionVector<> applicationA = m_geometry ? 0.5 * (geometry.pointA + geometry.pointB) : geometry.pointA;
        const MotionVector<> applicationB = m_geometry ? applicationA : geometry.pointB;
        const auto velocityA = RigidPointSpeedAtWorldPoint(applicationA, stateA_x, stateA_w);
        const auto velocityB = RigidPointSpeedAtWorldPoint(applicationB, stateB_x, stateB_w);
        MotionVector<> force;
        if (context) {
            double depth = -geometry.distance;
            if (mat.normal_force_law != MotionSMCNormalForceLaw::Impact)
                depth -= context->deadband;
            force = MotionDefaultContactForceSMC::CalculateForceWithSettings(
                context->settings, geometry.normal, geometry.pointA, geometry.pointB,
                velocityA, velocityB, mat, depth, context->radius, context->mass1, context->mass2);
        } else {
            force = CalculateForceAtPoints(-geometry.distance, geometry.normal, geometry.pointA, geometry.pointB,
                                           velocityA, velocityB, mat);
        }
        this->objA->ContactForceLoadQ(-force, applicationA, stateA_x, Q, 0);
        this->objB->ContactForceLoadQ(force, applicationB, stateB_x, Q, this->objA->ContactableGet_ndof_w());
    }

  public:
    /// Compute all forces in a contiguous array.
    /// Used in finite-difference Jacobian approximation.
    void CalculateQ(const MotionState& stateA_x,            ///< state positions for objA
                    const MotionStateDelta& stateA_w,       ///< state velocities for objA
                    const MotionState& stateB_x,            ///< state positions for objB
                    const MotionStateDelta& stateB_w,       ///< state velocities for objB
                    const MotionMaterialCompositeSMC& mat,  ///< composite material for contact pair
                    MotionVectorDynamic<>& Q                ///< output generalized forces
    ) {
        if (m_refresh_rigid_contact) {
            Q.setZero();
            const auto geometry = EvaluateRigidGeometry(stateA_x, stateB_x);
            CalculateQRigidWithGeometry(stateA_x, stateA_w, stateB_x, stateB_w, mat, geometry, Q);
            return;
        }
        // Express contact points in local frames.
        // We assume that these points remain fixed to their respective contactable objects.
        MotionVector<> p1_loc = this->objA->GetCsysForCollisionModel().TransformPointParentToLocal(this->p1);
        MotionVector<> p2_loc = this->objB->GetCsysForCollisionModel().TransformPointParentToLocal(this->p2);

        // Express the local points in global frame
        MotionVector<> p1_abs = this->objA->GetContactPoint(p1_loc, stateA_x);
        MotionVector<> p2_abs = this->objB->GetContactPoint(p2_loc, stateB_x);

        /*
            Note: while this can be somewhat justified for a MotionBody, it will not work
                  for a mesh vertex for instance...

        // Project the points onto the unperturbed normal line
        p1_abs = this->p1 + Vdot(p1_abs - this->p1, this->normal) * this->normal;
        p2_abs = this->p2 + Vdot(p2_abs - this->p2, this->normal) * this->normal;
        */

        // Calculate normal direction (expressed in global frame)
        MotionVector<> normal_dir = (p1_abs - p2_abs).GetNormalized();

        // Calculate penetration depth
        double delta = (p1_abs - p2_abs).Length();

        // If the normal direction flipped sign, change sign of delta
        if (Vdot(normal_dir, this->normal) < 0)
            delta = -delta;

        // Calculate velocity of contact points (expressed in global frame)
        MotionVector<> vel1 = this->objA->GetContactPointSpeed(p1_loc, stateA_x, stateA_w);
        MotionVector<> vel2 = this->objB->GetContactPointSpeed(p2_loc, stateB_x, stateB_w);

        // Compute the 接触力.
        MotionVector<> force = CalculateForce(delta, normal_dir, vel1, vel2, mat);

        // Compute and load the generalized 接触力s.
        this->objA->ContactForceLoadQ(-force, p1_abs, stateA_x, Q, 0);
        this->objB->ContactForceLoadQ(force, p2_abs, stateB_x, Q, this->objA->ContactableGet_ndof_w());
    }

    /// Create the Jacobian matrices.
    /// These matrices are created/resized as needed.
    void CreateJacobians() {
        if (!m_Jac)
            m_Jac = new MotionContactJacobian;

        // Set variables and resize Jacobian matrices.
        // NOTE: currently, only contactable objects derived from MotionContactable_1vars<6>,
        //       MotionContactable_1vars<3>, and MotionContactable_3vars<3,3,3> are supported.
        int ndof_w = 0;
        std::vector<MotionVariables*> vars;

        vars.push_back(this->objA->GetVariables1());
        if (auto objA_333 = dynamic_cast<MotionContactable_3vars<3, 3, 3>*>(this->objA)) {
            vars.push_back(objA_333->GetVariables2());
            vars.push_back(objA_333->GetVariables3());
        }
        ndof_w += this->objA->ContactableGet_ndof_w();

        vars.push_back(this->objB->GetVariables1());
        if (auto objB_333 = dynamic_cast<MotionContactable_3vars<3, 3, 3>*>(this->objB)) {
            vars.push_back(objB_333->GetVariables2());
            vars.push_back(objB_333->GetVariables3());
        }
        ndof_w += this->objB->ContactableGet_ndof_w();

        m_Jac->m_KRM.SetVariables(vars);
        m_Jac->m_K.setZero(ndof_w, ndof_w);
        m_Jac->m_R.setZero(ndof_w, ndof_w);
        assert(m_Jac->m_KRM.Get_K().cols() == ndof_w);
    }

    /// Calculate Jacobian of generalized 接触力s.
    void CalculateJacobians(const MotionMaterialCompositeSMC& mat) {
        m_jacobian_dirty = false;
        // Compute a finite-difference approximations to the Jacobians of the 接触力s and
        // load dQ/dx into m_Jac->m_K and dQ/dw into m_Jac->m_R.
        // The opt-in rigid path refreshes both residual and tangent at each
        // prediction, using the same material points and step normal.

        double perturbation = 1e-5;
        if (m_refresh_rigid_contact) {
            auto sys = static_cast<MotionSystemSMC*>(this->container->GetSystem());
            const double inactive_depth = mat.normal_force_law == MotionSMCNormalForceLaw::Impact
                                              ? 0 : sys->GetContactPenetrationDeadband();
            const double active_depth = -this->norm_dist - inactive_depth;
            if (active_depth <= 0) {
                m_Jac->m_K.setZero();
                m_Jac->m_R.setZero();
                return;
            }
            // Do not differentiate across the unilateral activation boundary
            // when overlap is smaller than the ordinary spatial perturbation.
            double lever = 1 + std::max(m_local_p1.Length(), m_local_p2.Length());
            if (m_geometry) {
                auto bodyA = dynamic_cast<MotionBody*>(this->objA);
                auto bodyB = dynamic_cast<MotionBody*>(this->objB);
                lever = 1 + std::max((this->p1 - bodyA->GetPos()).Length(), (this->p2 - bodyB->GetPos()).Length());
            }
            perturbation = std::min(perturbation, 0.1 * active_depth / lever);
        }

        // Get states for objA
        int ndofA_x = this->objA->ContactableGet_ndof_x();
        int ndofA_w = this->objA->ContactableGet_ndof_w();
        MotionState stateA_x(ndofA_x, NULL);
        MotionStateDelta stateA_w(ndofA_w, NULL);
        this->objA->ContactableGetStateBlock_x(stateA_x);
        this->objA->ContactableGetStateBlock_w(stateA_w);

        // Get states for objB
        int ndofB_x = this->objB->ContactableGet_ndof_x();
        int ndofB_w = this->objB->ContactableGet_ndof_w();
        MotionState stateB_x(ndofB_x, NULL);
        MotionStateDelta stateB_w(ndofB_w, NULL);
        this->objB->ContactableGetStateBlock_x(stateB_x);
        this->objB->ContactableGetStateBlock_w(stateB_w);

        CalculateJacobiansAtState(mat, stateA_x, stateA_w, stateB_x, stateB_w, perturbation, nullptr, nullptr);
    }

  private:
    // The deferred default-law path supplies a complete Refresh-time snapshot.
    // In particular, no current system flags, masses or body pose are read by
    // the force evaluation after a caller changes them without another Update.
    void CalculateJacobiansAtState(const MotionMaterialCompositeSMC& mat,
                                    const MotionState& stateA_x, MotionStateDelta stateA_w,
                                    const MotionState& stateB_x, MotionStateDelta stateB_w,
                                    double perturbation, const JacobianForceContext* context,
                                    const collision::MotionContactGeometryResult* prepared_geometry) {
        const int ndofA_x = this->objA->ContactableGet_ndof_x();
        const int ndofA_w = this->objA->ContactableGet_ndof_w();
        const int ndofB_x = this->objB->ContactableGet_ndof_x();
        const int ndofB_w = this->objB->ContactableGet_ndof_w();

        // 通用三维网格/多凸块接触（!m_geometry）：直接按法向与切向一维标量导数构造严格对称半正定（SPSD）的 12x12 解析切线刚度/阻尼矩阵，
        // 彻底消除大空间坐标（如 X~1e3 mm）与浅穿透（perturbation~1e-14）有限差分引起的浮点有效位抵消噪声与非对称摩擦刚度耦合。
        if (m_refresh_rigid_contact && !m_geometry && ndofA_w == 6 && ndofB_w == 6) {
            m_Jac->m_K.setZero();
            m_Jac->m_R.setZero();
            const auto geom = prepared_geometry ? *prepared_geometry : EvaluateRigidGeometry(stateA_x, stateB_x);
            if (!geom.active || !(geom.distance < 0.0))
                return;
            const double raw_depth = -geom.distance;
            const MotionVector<> n = geom.normal;
            const MotionVector<> pA = geom.pointA;
            const MotionVector<> pB = geom.pointB;
            const MotionVector<> vA = RigidPointSpeedAtWorldPoint(pA, stateA_x, stateA_w);
            const MotionVector<> vB = RigidPointSpeedAtWorldPoint(pB, stateB_x, stateB_w);
            auto evalForce = [&](double d_try_raw, const MotionVector<>& velB_try) -> MotionVector<> {
                if (context) {
                    double eff_d = d_try_raw;
                    if (mat.normal_force_law != MotionSMCNormalForceLaw::Impact)
                        eff_d -= context->deadband;
                    if (eff_d <= 0.0)
                        return MotionVector<>(0, 0, 0);
                    return MotionDefaultContactForceSMC::CalculateForceWithSettings(
                        context->settings, n, pA, pB, vA, velB_try, mat, eff_d,
                        context->radius, context->mass1, context->mass2);
                }
                return CalculateForceAtPoints(d_try_raw, n, pA, pB, vA, velB_try, mat);
            };
            const MotionVector<> F0 = evalForce(raw_depth, vB);
            const double Fn0 = Vdot(F0, n);
            if (!(Fn0 > 0.0) || !std::isfinite(Fn0))
                return;

            const double h_d = std::max(1e-6, 1e-3 * raw_depth);
            const double Fn_d = Vdot(evalForce(raw_depth + h_d, vB), n);
            const double k_n = std::isfinite(Fn_d) ? std::max(0.0, (Fn_d - Fn0) / h_d) : 0.0;

            const double h_v = 1e-4;
            const double Fn_v = Vdot(evalForce(raw_depth, vB + h_v * n), n);
            const double r_n = std::isfinite(Fn_v) ? std::max(0.0, -(Fn_v - Fn0) / h_v) : 0.0;

            const MotionCoordsys<> cogA(stateA_x.segment(0, 7));
            const MotionCoordsys<> cogB(stateB_x.segment(0, 7));
            const MotionVector<> rA = pA - cogA.pos;
            const MotionVector<> rB = pB - cogB.pos;
            auto buildRow = [&](const MotionVector<>& dir, Eigen::Matrix<double, 12, 1>& j) {
                j.segment<3>(0) = dir.eigen();
                j.segment<3>(3) = cogA.TransformDirectionParentToLocal(Vcross(rA, dir)).eigen();
                j.segment<3>(6) = (-dir).eigen();
                j.segment<3>(9) = (-cogB.TransformDirectionParentToLocal(Vcross(rB, dir))).eigen();
            };

            Eigen::Matrix<double, 12, 1> jn;
            buildRow(n, jn);
            if (k_n > 0.0)
                m_Jac->m_K.noalias() += k_n * (jn * jn.transpose());
            if (r_n > 0.0)
                m_Jac->m_R.noalias() += r_n * (jn * jn.transpose());

            if (mat.mu_eff > 0.0 || mat.mu_k_eff > 0.0 || mat.gt > 0.0) {
                MotionVector<> nx, t1, t2;
                XdirToDxDyDz(n, VECT_Y, nx, t1, t2);
                const MotionVector<> F_t1 = evalForce(raw_depth, vB + h_v * t1);
                const MotionVector<> F_t2 = evalForce(raw_depth, vB + h_v * t2);
                const double r_t1 = std::isfinite(F_t1.x()) ? std::max(0.0, -Vdot(F_t1 - F0, t1) / h_v) : 0.0;
                const double r_t2 = std::isfinite(F_t2.x()) ? std::max(0.0, -Vdot(F_t2 - F0, t2) / h_v) : 0.0;
                if (r_t1 > 0.0) {
                    Eigen::Matrix<double, 12, 1> jt1;
                    buildRow(t1, jt1);
                    m_Jac->m_R.noalias() += r_t1 * (jt1 * jt1.transpose());
                }
                if (r_t2 > 0.0) {
                    Eigen::Matrix<double, 12, 1> jt2;
                    buildRow(t2, jt2);
                    m_Jac->m_R.noalias() += r_t2 * (jt2 * jt2.transpose());
                }
            }
            return;
        }

        // Compute Q at current state
        MotionVectorDynamic<> Q0(ndofA_w + ndofB_w);
        collision::MotionContactGeometryResult base_geometry;
        if (m_refresh_rigid_contact) {
            base_geometry = prepared_geometry ? *prepared_geometry : EvaluateRigidGeometry(stateA_x, stateB_x);
            CalculateQRigidWithGeometry(stateA_x, stateA_w, stateB_x, stateB_w, mat, base_geometry, Q0, context);
        } else {
            CalculateQ(stateA_x, stateA_w, stateB_x, stateB_w, mat, Q0);
        }

        // Finite-difference approximation perturbation.
        // Eigen-sized vectors are uninitialized on construction.
        // To accommodate objects with quaternion states, use the method ContactableIncrementState while
        // calculating Jacobian columns corresponding to position states.
        MotionState stateA_x1(ndofA_x, NULL);
        MotionState stateB_x1(ndofB_x, NULL);
        MotionStateDelta prtrbA(ndofA_w, NULL);
        MotionStateDelta prtrbB(ndofB_w, NULL);
        prtrbA.setZero(ndofA_w, nullptr);
        prtrbB.setZero(ndofB_w, nullptr);

        MotionVectorDynamic<> Q1(ndofA_w + ndofB_w);

        // Jacobian w.r.t. variables of objA
        for (int i = 0; i < ndofA_w; i++) {
            prtrbA(i) += perturbation;
            this->objA->ContactableIncrementState(stateA_x, prtrbA, stateA_x1);
            if (context) {
                const auto geometry = EvaluateRigidGeometry(stateA_x1, stateB_x);
                CalculateQRigidWithGeometry(stateA_x1, stateA_w, stateB_x, stateB_w, mat, geometry, Q1, context);
            } else {
                CalculateQ(stateA_x1, stateA_w, stateB_x, stateB_w, mat, Q1);
            }
            prtrbA(i) -= perturbation;

            m_Jac->m_K.col(i) = (Q1 - Q0) * (-1 / perturbation);  // note sign change

            stateA_w(i) += perturbation;
            if (m_refresh_rigid_contact)
                CalculateQRigidWithGeometry(stateA_x, stateA_w, stateB_x, stateB_w, mat, base_geometry, Q1, context);
            else
                CalculateQ(stateA_x, stateA_w, stateB_x, stateB_w, mat, Q1);
            stateA_w(i) -= perturbation;

            m_Jac->m_R.col(i) = (Q1 - Q0) * (-1 / perturbation);  // note sign change
        }

        // Jacobian w.r.t. variables of objB
        for (int i = 0; i < ndofB_w; i++) {
            prtrbB(i) += perturbation;
            this->objB->ContactableIncrementState(stateB_x, prtrbB, stateB_x1);
            if (context) {
                const auto geometry = EvaluateRigidGeometry(stateA_x, stateB_x1);
                CalculateQRigidWithGeometry(stateA_x, stateA_w, stateB_x1, stateB_w, mat, geometry, Q1, context);
            } else {
                CalculateQ(stateA_x, stateA_w, stateB_x1, stateB_w, mat, Q1);
            }
            prtrbB(i) -= perturbation;

            m_Jac->m_K.col(ndofA_w + i) = (Q1 - Q0) * (-1 / perturbation);  // note sign change

            stateB_w(i) += perturbation;
            if (m_refresh_rigid_contact)
                CalculateQRigidWithGeometry(stateA_x, stateA_w, stateB_x, stateB_w, mat, base_geometry, Q1, context);
            else
                CalculateQ(stateA_x, stateA_w, stateB_x, stateB_w, mat, Q1);
            stateB_w(i) -= perturbation;

            m_Jac->m_R.col(ndofA_w + i) = (Q1 - Q0) * (-1 / perturbation);  // note sign change
        }
    }

  public:
    /// Apply 接触力s to the two objects.
    /// (new version, for interfacing to MotionTimestepper and MotionIntegrable)
    virtual void ContIntLoadResidual_F(MotionVectorDynamic<>& R, const double c) override {
        MotionVector<> abs_force_scaled(m_force * c);

        if (this->objA->IsContactActive())
            this->objA->ContactForceLoadResidual_F(-abs_force_scaled, GetContactForceApplicationPointA(), R);

        if (this->objB->IsContactActive())
            this->objB->ContactForceLoadResidual_F(abs_force_scaled, GetContactForceApplicationPointB(), R);
    }

    /// Inject Jacobian blocks into the system descriptor.
    /// Tell to a system descriptor that there are item(s) of type MotionKblock in this object
    /// (for further passing it to a solver)
    virtual void ContInjectKRMmatrices(MotionSystemDescriptor& mdescriptor) override {
        if (m_Jac)
            mdescriptor.InsertKblock(&m_Jac->m_KRM);
    }

    /// Compute Jacobian of 接触力s.
    virtual void ContKRMmatricesLoad(double Kfactor, double Rfactor) override {
        if (m_Jac) {
            m_Jac->m_KRM.Get_K().setZero();
            if (Kfactor || Rfactor) {
                EnsureJacobiansCurrent();
                m_Jac->m_KRM.Get_K() += m_Jac->m_K * Kfactor;
                m_Jac->m_KRM.Get_K() += m_Jac->m_R * Rfactor;
            }
        }
    }
};

}  // end namespace motion

#endif
