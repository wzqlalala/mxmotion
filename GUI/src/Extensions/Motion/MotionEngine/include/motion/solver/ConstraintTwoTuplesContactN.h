#ifndef MOTION_CONSTRAINTTWOTUPLESCONTACTN_H
#define MOTION_CONSTRAINTTWOTUPLESCONTACTN_H

#include "motion/solver/ConstraintTwoTuplesFrictionT.h"

namespace motion {

class MotionApi MotionConstraintTwoTuplesContactNall {
  public:
    /// 获取 friction coefficient
    double GetFrictionCoefficient() const { return friction; }
    /// 设置 friction coefficient
    void SetFrictionCoefficient(double mcoeff) { friction = mcoeff; }

    /// 获取 cohesion
    double GetCohesion() const { return cohesion; }
    /// 设置 cohesion
    void SetCohesion(double mcoh) { cohesion = mcoh; }

  protected:
    double friction;  ///< friction coefficient 'f', for sqrt(Tx^2+Ty^2)<f*Nz
    double cohesion;  ///< cohesion 'c', non-negative, for sqrt(Tx^2+Ty^2)<f*(Nz+c)
};

/// This class is inherited from the MotionConstraintTwoTuples,
/// It is used to represent the normal reaction between two objects,
/// each represented by a tuple of MotionVariables objects,
/// ONLY when also two MotionConstraintTwoTuplesFrictionT objects are
/// used to represent friction. (If these two tangent constraint
/// are not used, for frictionless case, please use a simple MotionConstraintTwo
/// with the CONSTRAINT_UNILATERAL mode.)
/// Differently from an unilateral constraint, this does not enforce
/// projection on positive constraint, since it will be up to the 'companion'
/// MotionConstraintTwoTuplesFrictionT objects to call a projection on the cone, by
/// modifying all the three components (normal, u, v) at once.
/// Templates Ta and Tb are of MotionVariableTupleCarrier_Nvars classes

template <class Ta, class Tb>
class MotionApi MotionConstraintTwoTuplesContactN : public MotionConstraintTwoTuples<Ta, Tb>,
                                            public MotionConstraintTwoTuplesContactNall {
  protected:
    MotionConstraintTwoTuplesFrictionT<Ta, Tb>* constraint_U;  ///< U tangential component
    MotionConstraintTwoTuplesFrictionT<Ta, Tb>* constraint_V;  ///< V tangential component

  public:
    /// 默认构造函数
    MotionConstraintTwoTuplesContactN() {
        this->mode = CONSTRAINT_FRIC;
        friction = 0.0;
        cohesion = 0.0;
        constraint_U = constraint_V = 0;
    }

    /// 拷贝构造函数
    MotionConstraintTwoTuplesContactN(const MotionConstraintTwoTuplesContactN& other) : MotionConstraintTwoTuples<Ta, Tb>(other) {
        friction = other.friction;
        cohesion = other.cohesion;
        constraint_U = other.constraint_U;
        constraint_V = other.constraint_V;
    }

    virtual ~MotionConstraintTwoTuplesContactN() {}

    /// "Virtual" copy constructor (covariant return type).
    virtual MotionConstraintTwoTuplesContactN* Clone() const override { return new MotionConstraintTwoTuplesContactN(*this); }

    /// Assignment operator: copy from other object
    MotionConstraintTwoTuplesContactN& operator=(const MotionConstraintTwoTuplesContactN& other) {
        if (&other == this)
            return *this;
        // copy parent class data
        MotionConstraintTwoTuples<Ta, Tb>::operator=(other);

        friction = other.friction;
        cohesion = other.cohesion;
        constraint_U = other.constraint_U;
        constraint_V = other.constraint_V;
        return *this;
    }

    /// Get pointer to U tangential component
    MotionConstraintTwoTuplesFrictionT<Ta, Tb>* GetTangentialConstraintU() const { return constraint_U; }
    /// Get pointer to V tangential component
    MotionConstraintTwoTuplesFrictionT<Ta, Tb>* GetTangentialConstraintV() const { return constraint_V; }

    /// Set pointer to U tangential component
    void SetTangentialConstraintU(MotionConstraintTwoTuplesFrictionT<Ta, Tb>* mconstr) { constraint_U = mconstr; }
    /// Set pointer to V tangential component
    void SetTangentialConstraintV(MotionConstraintTwoTuplesFrictionT<Ta, Tb>* mconstr) { constraint_V = mconstr; }

    /// Project the value of a possible 'l_i' value of constraint reaction onto admissible set.
    /// This will also modify the l_i values of the two tangential friction constraints
    /// (projection onto the friction cone, as by Anitescu-Tasora theory).
    virtual void Project() override {
        if (!constraint_U || !constraint_V)
            return;

        // Anitescu-Tasora projection on cone generator and polar cone
        // (contractive, but performs correction on three components: normal,u,v)

        double f_n = this->l_i + this->cohesion;

		// no friction? project to axis of upper cone
        if (friction == 0) {
            constraint_U->Set_l_i(0);
            constraint_V->Set_l_i(0);
            if (f_n < 0)
                this->Set_l_i(0);
            return;
        }

        double f_u = constraint_U->Get_l_i();
        double f_v = constraint_V->Get_l_i();

        double mu2 = friction * friction;
        double f_n2 = f_n * f_n;
        double f_t2 = (f_v * f_v + f_u * f_u);

        // inside lower cone or close to origin? reset normal, u, v to zero!
        if ((f_n <= 0 && f_t2 < f_n2 / mu2) || (f_n < 1e-14 && f_n > -1e-14)) {
            this->Set_l_i(0);
            constraint_U->Set_l_i(0);
            constraint_V->Set_l_i(0);
            return;
        }

        // inside upper cone? keep untouched!
        if (f_t2 < f_n2 * mu2)
            return;

        // project orthogonally to generator segment of upper cone
        double f_t = sqrt(f_t2);
		double f_n_proj = (f_t * friction + f_n) / (mu2 + 1);
        double f_t_proj = f_n_proj * friction;
        double tproj_div_t = f_t_proj / f_t;
        double f_u_proj = tproj_div_t * f_u;
        double f_v_proj = tproj_div_t * f_v;

        this->Set_l_i(f_n_proj - this->cohesion);
        constraint_U->Set_l_i(f_u_proj);
        constraint_V->Set_l_i(f_v_proj);
    }
};

}  // end namespace motion

#endif
