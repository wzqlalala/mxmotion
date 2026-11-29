#ifndef MOTION_CONTACT_NSC_ROLLING_H
#define MOTION_CONTACT_NSC_ROLLING_H

#include "motion/physics/ContactNSC.h"
#include "motion/solver/ConstraintTwoTuplesRollingN.h"
#include "motion/solver/ConstraintTwoTuplesRollingT.h"

namespace motion {

/// 类： non-smooth contact between two generic MotionContactable objects.
/// It inherits MotionContactNSC, that has three reaction forces (N,U,V), but also adds
/// three rolling reaction torques.
/// This means that it requires about twice the memory required by the MotionContactNSC.
/// Ta and Tb are of MotionContactable sub classes.

template <class Ta, class Tb>
class MotionContactNSCrolling : public MotionContactNSC<Ta, Tb> {
  public:
    typedef typename MotionContactTuple<Ta, Tb>::typecarr_a typecarr_a;
    typedef typename MotionContactTuple<Ta, Tb>::typecarr_b typecarr_b;

  protected:
    // The three scalar constraints, to be feed into the
    // system solver. They contain jacobians data and special functions.
    MotionConstraintTwoTuplesRollingN<typecarr_a, typecarr_b> Rx;
    MotionConstraintTwoTuplesRollingT<typecarr_a, typecarr_b> Ru;
    MotionConstraintTwoTuplesRollingT<typecarr_a, typecarr_b> Rv;

    MotionVector<> react_torque;

    float complianceRoll;
    float complianceSpin;

  public:
    MotionContactNSCrolling() {
        Rx.SetRollingConstraintU(&this->Ru);
        Rx.SetRollingConstraintV(&this->Rv);
        Rx.SetNormalConstraint(&this->Nx);
    }

    MotionContactNSCrolling(MotionContactContainer* mcontainer,           ///< 接触容器
                        Ta* mobjA,                                ///< collidable object A
                        Tb* mobjB,                                ///< collidable object B
                        const collision::MotionCollisionInfo& cinfo,  ///< data for the collision pair
                        const MotionMaterialCompositeNSC& mat         ///< composite material
                        )
        : MotionContactNSC<Ta, Tb>(mcontainer, mobjA, mobjB, cinfo, mat) {
        Rx.SetRollingConstraintU(&this->Ru);
        Rx.SetRollingConstraintV(&this->Rv);
        Rx.SetNormalConstraint(&this->Nx);

        Reset(mobjA, mobjB, cinfo, mat);
    }

    virtual ~MotionContactNSCrolling() {}

    /// Reinitialize this contact for reuse.
    virtual void Reset(Ta* mobjA,                                ///< collidable object A
                       Tb* mobjB,                                ///< collidable object B
                       const collision::MotionCollisionInfo& cinfo,  ///< data for the collision pair
                       const MotionMaterialCompositeNSC& mat         ///< composite material
                       ) override {
        // Invoke base class method to reset normal and sliding constraints
        MotionContactNSC<Ta, Tb>::Reset(mobjA, mobjB, cinfo, mat);

        Rx.Get_tuple_a().SetVariables(*this->objA);
        Rx.Get_tuple_b().SetVariables(*this->objB);
        Ru.Get_tuple_a().SetVariables(*this->objA);
        Ru.Get_tuple_b().SetVariables(*this->objB);
        Rv.Get_tuple_a().SetVariables(*this->objA);
        Rv.Get_tuple_b().SetVariables(*this->objB);

        // Cache composite material properties
        Rx.SetRollingFrictionCoefficient(mat.rolling_friction);
        Rx.SetSpinningFrictionCoefficient(mat.spinning_friction);

        this->complianceRoll = mat.complianceRoll;
        this->complianceSpin = mat.complianceSpin;

        // COMPUTE JACOBIANS

        // delegate objA to compute its half of jacobian
        this->objA->ComputeJacobianForRollingContactPart(this->p1, this->contact_plane, Rx.Get_tuple_a(),
                                                         Ru.Get_tuple_a(), Rv.Get_tuple_a(), false);

        // delegate objB to compute its half of jacobian
        this->objB->ComputeJacobianForRollingContactPart(this->p2, this->contact_plane, Rx.Get_tuple_b(),
                                                         Ru.Get_tuple_b(), Rv.Get_tuple_b(), true);

        this->react_torque = VNULL;
    }

    /// Get the 接触力, if computed, in contact coordinate system
    virtual MotionVector<> GetContactTorque() { return react_torque; }

    /// 获取 contact rolling friction coefficient
    virtual float GetRollingFriction() { return Rx.GetRollingFrictionCoefficient(); }
    /// 设置 contact rolling friction coefficient
    virtual void SetRollingFriction(float mf) { Rx.SetRollingFrictionCoefficient(mf); }

    /// 获取 contact spinning friction coefficient
    virtual float GetSpinningFriction() { return Rx.GetSpinningFrictionCoefficient(); }
    /// 设置 contact spinning friction coefficient
    virtual void SetSpinningFriction(float mf) { Rx.SetSpinningFrictionCoefficient(mf); }

    /// Access the constraints
    MotionConstraint* GetConstraintRu() { return &Ru; }
    MotionConstraint* GetConstraintRv() { return &Rv; }
    MotionConstraint* GetConstraintRx() { return &Rx; }

    // UPDATING FUNCTIONS

    virtual void ContIntStateGatherReactions(const unsigned int off_L, MotionVectorDynamic<>& L) override {
        // base behaviour too
        MotionContactNSC<Ta, Tb>::ContIntStateGatherReactions(off_L, L);

        L(off_L + 3) = react_torque.x();
        L(off_L + 4) = react_torque.y();
        L(off_L + 5) = react_torque.z();
    }

    virtual void ContIntStateScatterReactions(const unsigned int off_L, const MotionVectorDynamic<>& L) override {
        // base behaviour too
        MotionContactNSC<Ta, Tb>::ContIntStateScatterReactions(off_L, L);

        react_torque.x() = L(off_L + 3);
        react_torque.y() = L(off_L + 4);
        react_torque.z() = L(off_L + 5);
    }

    virtual void ContIntLoadResidual_CqL(const unsigned int off_L,
                                         MotionVectorDynamic<>& R,
                                         const MotionVectorDynamic<>& L,
                                         const double c) override {
        // base behaviour too
        MotionContactNSC<Ta, Tb>::ContIntLoadResidual_CqL(off_L, R, L, c);

        this->Rx.MultiplyTandAdd(R, L(off_L + 3) * c);
        this->Ru.MultiplyTandAdd(R, L(off_L + 4) * c);
        this->Rv.MultiplyTandAdd(R, L(off_L + 5) * c);
    }

    virtual void ContIntLoadConstraint_C(const unsigned int off_L,
                                         MotionVectorDynamic<>& Qc,
                                         const double c,
                                         bool do_clamp,
                                         double recovery_clamp) override {
        // base behaviour too
        MotionContactNSC<Ta, Tb>::ContIntLoadConstraint_C(off_L, Qc, c, do_clamp, recovery_clamp);

        // If rolling and spinning compliance, set the cfm terms
        double h = this->container->GetSystem()->GetStep();

        //***TODO*** move to KRMmatricesLoad() the following, and only for !bounced case
        double alpha = this->dampingf;              // [R]=alpha*[K]
        double inv_hhpa = 1.0 / (h * (h + alpha));  // 1/(h*(h+a))

        this->Ru.Set_cfm_i((inv_hhpa) * this->complianceRoll);
        this->Rv.Set_cfm_i((inv_hhpa) * this->complianceRoll);
        this->Rx.Set_cfm_i((inv_hhpa) * this->complianceSpin);
    }

    // virtual void ContIntLoadResidual_F(MotionVectorDynamic<>& R, const double c)  {
    // no force to add - this is NSC, not SMC
    //};

    virtual void ContIntToDescriptor(const unsigned int off_L,
                                     const MotionVectorDynamic<>& L,
                                     const MotionVectorDynamic<>& Qc) override {
        // base behaviour too
        MotionContactNSC<Ta, Tb>::ContIntToDescriptor(off_L, L, Qc);

        Rx.Set_l_i(L(off_L + 3));
        Ru.Set_l_i(L(off_L + 4));
        Rv.Set_l_i(L(off_L + 5));

        Rx.Set_b_i(Qc(off_L + 3));
        Ru.Set_b_i(Qc(off_L + 4));
        Rv.Set_b_i(Qc(off_L + 5));
    }

    virtual void ContIntFromDescriptor(const unsigned int off_L, MotionVectorDynamic<>& L) override {
        // base behaviour too
        MotionContactNSC<Ta, Tb>::ContIntFromDescriptor(off_L, L);

        L(off_L + 3) = Rx.Get_l_i();
        L(off_L + 4) = Ru.Get_l_i();
        L(off_L + 5) = Rv.Get_l_i();
    }

    virtual void InjectConstraints(MotionSystemDescriptor& mdescriptor) override {
        // base behaviour too
        MotionContactNSC<Ta, Tb>::InjectConstraints(mdescriptor);

        mdescriptor.InsertConstraint(&Rx);
        mdescriptor.InsertConstraint(&Ru);
        mdescriptor.InsertConstraint(&Rv);
    }

    virtual void ConstraintsBiReset() override {
        // base behaviour too
        MotionContactNSC<Ta, Tb>::ConstraintsBiReset();

        Rx.Set_b_i(0.);
        Ru.Set_b_i(0.);
        Rv.Set_b_i(0.);
    }

    virtual void ConstraintsBiLoad_C(double factor = 1., double recovery_clamp = 0.1, bool do_clamp = false) override {
        // base behaviour too
        MotionContactNSC<Ta, Tb>::ConstraintsBiLoad_C(factor, recovery_clamp, do_clamp);

        // If rolling and spinning compliance, set the cfm terms
        double h = this->container->GetSystem()->GetStep();

        //***TODO*** move to KRMmatricesLoad() the following, and only for !bounced case
        double alpha = this->dampingf;              // [R]=alpha*[K]
        double inv_hhpa = 1.0 / (h * (h + alpha));  // 1/(h*(h+a))

        this->Ru.Set_cfm_i((inv_hhpa) * this->complianceRoll);
        this->Rv.Set_cfm_i((inv_hhpa) * this->complianceRoll);
        this->Rx.Set_cfm_i((inv_hhpa) * this->complianceSpin);

        // Assume no residual ever, do not load in C
    }

    virtual void ConstraintsFetch_react(double factor) override {
        // base behaviour too
        MotionContactNSC<Ta, Tb>::ConstraintsFetch_react(factor);

        // From constraints to react torque:
        react_torque.x() = Rx.Get_l_i() * factor;
        react_torque.y() = Ru.Get_l_i() * factor;
        react_torque.z() = Rv.Get_l_i() * factor;
    }
};

}  // end namespace motion

#endif
