#ifndef MOTION_CONSTRAINTTUPLE_H
#define MOTION_CONSTRAINTTUPLE_H

#include "motion/solver/Constraint.h"
#include "motion/solver/Variables.h"

namespace motion {

/// This is a container for 'half' of a constraint, and contains a tuple of
/// 1 or 2 or 3 differently-sized jacobian chunks. For instance, this might
/// happen because you want a constraint between an edge (i.e. two xyz variables, each
/// per end nodes) and a triangle face (i.e. three xyz variables, each per corner), so
/// the jacobian row matrix is split in 2 + 3 chunks, here as two tuples.
/// The complete constraint, MotionConstraintTwoTuples, will use two of these classes.
/// Template T is a class of MotionVariableTupleCarrier_Nvars type

template <class T>
class MotionConstraintTuple_1vars {
  protected:
    MotionVariables* variables;              ///< The constrained object
    MotionRowVectorN<double, T::nvars1> Cq;  ///< The [Cq] jacobian of the constraint
    MotionVectorN<double, T::nvars1> Eq;     ///< The [Eq] product [Eq]=[invM]*[Cq]'

  public:
    /// 默认构造函数
    MotionConstraintTuple_1vars() : variables(nullptr) {
        Cq.setZero();
        Eq.setZero();
    }

    /// 拷贝构造函数
    MotionConstraintTuple_1vars(const MotionConstraintTuple_1vars& other) {
        variables = other.variables;
        Cq = other.Cq;
        Eq = other.Eq;
    }

    ~MotionConstraintTuple_1vars() {}

    /// Assignment operator: copy from other object
    MotionConstraintTuple_1vars& operator=(const MotionConstraintTuple_1vars& other) {
        variables = other.variables;
        Cq = other.Cq;
        Eq = other.Eq;
        return *this;
    }

    MotionRowVectorRef Get_Cq() { return Cq; }

    MotionVectorRef Get_Eq() { return Eq; }

    MotionVariables* GetVariables() { return variables; }

    void SetVariables(T& m_tuple_carrier) {
        if (!m_tuple_carrier.GetVariables1()) {
            throw MotionException("ERROR. SetVariables() getting null pointer. \n");
        }
        variables = m_tuple_carrier.GetVariables1();
    }

    void Update_auxiliary(double& g_i) {
        // 1- Assuming jacobians are already computed, now compute
        //   the matrices [Eq]=[invM]*[Cq]' and [Eq]
        if (variables->IsActive()) {
            variables->Compute_invMb_v(Eq, Cq.transpose());
        }

        // 2- Compute g_i = [Cq_i]*[invM_i]*[Cq_i]' + cfm_i
        if (variables->IsActive()) {
            g_i += Cq * Eq;
        }
    }

    double Compute_Cq_q() {
        double ret = 0;

        if (variables->IsActive()) {
            ret += Cq * variables->Get_qb();
        }

        return ret;
    }

    void Increment_q(const double deltal) {
        if (variables->IsActive()) {
            variables->Get_qb() += Eq * deltal;
        }
    }

    void MultiplyAndAdd(double& result, const MotionVectorDynamic<double>& vect) const {
        if (variables->IsActive()) {
            result += Cq * vect.segment(variables->GetOffset(), T::nvars1);
        }
    }

    void MultiplyTandAdd(MotionVectorDynamic<double>& result, double l) {
        if (variables->IsActive()) {
            result.segment(variables->GetOffset(), T::nvars1) += Cq.transpose() * l;
        }
    }

    void Build_Cq(MotionSparseMatrix& storage, int insrow) {
        if (variables->IsActive())
            PasteMatrix(storage, Cq, insrow, variables->GetOffset());
    }

    void Build_CqT(MotionSparseMatrix& storage, int inscol) {
        if (variables->IsActive())
            PasteMatrix(storage, Cq.transpose(), variables->GetOffset(), inscol);
    }
};

/// Case of tuple with reference to 2 MotionVariable objects:

template <class T>
class MotionConstraintTuple_2vars {
  protected:
    MotionVariables* variables_1;
    MotionVariables* variables_2;

    /// The [Cq] jacobian of the constraint, split in horizontal chunks
    MotionRowVectorN<double, T::nvars1> Cq_1;
    MotionRowVectorN<double, T::nvars2> Cq_2;

    /// The [Eq] product [Eq]=[invM]*[Cq]'
    MotionVectorN<double, T::nvars1> Eq_1;
    MotionVectorN<double, T::nvars2> Eq_2;

  public:
    /// 默认构造函数
    MotionConstraintTuple_2vars() : variables_1(nullptr), variables_2(nullptr) {
        Cq_1.setZero();
        Cq_2.setZero();
    }

    /// 拷贝构造函数
    MotionConstraintTuple_2vars(const MotionConstraintTuple_2vars& other) {
        variables_1 = other.variables_1;
        variables_2 = other.variables_2;
        Cq_1 = other.Cq_1;
        Cq_2 = other.Cq_2;
        Eq_1 = other.Eq_1;
        Eq_2 = other.Eq_2;
    }

    ~MotionConstraintTuple_2vars() {}

    /// Assignment operator: copy from other object
    MotionConstraintTuple_2vars& operator=(const MotionConstraintTuple_2vars& other) {
        variables_1 = other.variables_1;
        variables_2 = other.variables_2;
        Cq_1 = other.Cq_1;
        Cq_2 = other.Cq_2;
        Eq_1 = other.Eq_1;
        Eq_2 = other.Eq_2;
        return *this;
    }

    MotionRowVectorRef Get_Cq_1() { return Cq_1; }
    MotionRowVectorRef Get_Cq_2() { return Cq_2; }

    MotionVectorRef Get_Eq_1() { return Eq_1; }
    MotionVectorRef Get_Eq_2() { return Eq_2; }

    MotionVariables* GetVariables_1() { return variables_1; }
    MotionVariables* GetVariables_2() { return variables_2; }

    void SetVariables(T& m_tuple_carrier) {
        if (!m_tuple_carrier.GetVariables1() || !m_tuple_carrier.GetVariables2()) {
            throw MotionException("ERROR. SetVariables() getting null pointer. \n");
        }
        variables_1 = m_tuple_carrier.GetVariables1();
        variables_2 = m_tuple_carrier.GetVariables2();
    }

    void Update_auxiliary(double& g_i) {
        // 1- Assuming jacobians are already computed, now compute
        //   the matrices [Eq_a]=[invM_a]*[Cq_a]' and [Eq_b]
        if (variables_1->IsActive()) {
            variables_1->Compute_invMb_v(Eq_1, Cq_1.transpose());
        }
        if (variables_2->IsActive()) {
            variables_2->Compute_invMb_v(Eq_2, Cq_2.transpose());
        }

        // 2- Compute g_i = [Cq_i]*[invM_i]*[Cq_i]' + cfm_i
        if (variables_1->IsActive()) {
            g_i += Cq_1 * Eq_1;
        }
        if (variables_2->IsActive()) {
            g_i += Cq_2 * Eq_2;
        }
    }

    double Compute_Cq_q() {
        double ret = 0;

        if (variables_1->IsActive()) {
            ret += Cq_1 * variables_1->Get_qb();
        }

        if (variables_2->IsActive()) {
            ret += Cq_2 * variables_2->Get_qb();
        }

        return ret;
    }

    void Increment_q(const double deltal) {
        if (variables_1->IsActive()) {
            variables_1->Get_qb() += Eq_1 * deltal;
        }

        if (variables_2->IsActive()) {
            variables_2->Get_qb() += Eq_2 * deltal;
        }
    }

    void MultiplyAndAdd(double& result, const MotionVectorDynamic<double>& vect) const {
        if (variables_1->IsActive()) {
            result += Cq_1 * vect.segment(variables_1->GetOffset(), T::nvars1);
        }

        if (variables_2->IsActive()) {
            result += Cq_2 * vect.segment(variables_2->GetOffset(), T::nvars2);
        }
    }

    void MultiplyTandAdd(MotionVectorDynamic<double>& result, double l) {
        if (variables_1->IsActive()) {
            result.segment(variables_1->GetOffset(), T::nvars1) += Cq_1.transpose() * l;
        }

        if (variables_2->IsActive()) {
            result.segment(variables_2->GetOffset(), T::nvars2) += Cq_2.transpose() * l;
        }
    }

    void Build_Cq(MotionSparseMatrix& storage, int insrow) {
        if (variables_1->IsActive())
            PasteMatrix(storage, Cq_1, insrow, variables_1->GetOffset());
        if (variables_2->IsActive())
            PasteMatrix(storage, Cq_2, insrow, variables_2->GetOffset());
    }

    void Build_CqT(MotionSparseMatrix& storage, int inscol) {
        if (variables_1->IsActive())
            PasteMatrix(storage, Cq_1.transpose(), variables_1->GetOffset(), inscol);
        if (variables_2->IsActive())
            PasteMatrix(storage, Cq_2.transpose(), variables_2->GetOffset(), inscol);
    }
};

/// Case of tuple with reference to 3 MotionVariable objects:

template <class T>
class MotionConstraintTuple_3vars {
  protected:
    MotionVariables* variables_1;
    MotionVariables* variables_2;
    MotionVariables* variables_3;

    /// The [Cq] jacobian of the constraint, split in horizontal chunks
    MotionRowVectorN<double, T::nvars1> Cq_1;
    MotionRowVectorN<double, T::nvars2> Cq_2;
    MotionRowVectorN<double, T::nvars3> Cq_3;

    /// The [Eq] product [Eq]=[invM]*[Cq]'
    MotionVectorN<double, T::nvars1> Eq_1;
    MotionVectorN<double, T::nvars2> Eq_2;
    MotionVectorN<double, T::nvars3> Eq_3;

  public:
    /// 默认构造函数
    MotionConstraintTuple_3vars() : variables_1(nullptr), variables_2(nullptr), variables_3(nullptr) {
        Cq_1.setZero();
        Cq_2.setZero();
        Cq_3.setZero();
    }

    /// 拷贝构造函数
    MotionConstraintTuple_3vars(const MotionConstraintTuple_3vars& other) {
        variables_1 = other.variables_1;
        variables_2 = other.variables_2;
        variables_3 = other.variables_3;
        Cq_1 = other.Cq_1;
        Cq_2 = other.Cq_2;
        Cq_3 = other.Cq_3;
        Eq_1 = other.Eq_1;
        Eq_2 = other.Eq_2;
        Eq_3 = other.Eq_3;
    }

    ~MotionConstraintTuple_3vars() {}

    /// Assignment operator: copy from other object
    MotionConstraintTuple_3vars& operator=(const MotionConstraintTuple_3vars& other) {
        variables_1 = other.variables_1;
        variables_2 = other.variables_2;
        variables_3 = other.variables_3;
        Cq_1 = other.Cq_1;
        Cq_2 = other.Cq_2;
        Cq_3 = other.Cq_3;
        Eq_1 = other.Eq_1;
        Eq_2 = other.Eq_2;
        Eq_3 = other.Eq_3;
        return *this;
    }

    MotionRowVectorRef Get_Cq_1() { return Cq_1; }
    MotionRowVectorRef Get_Cq_2() { return Cq_2; }
    MotionRowVectorRef Get_Cq_3() { return Cq_3; }

    MotionVectorRef Get_Eq_1() { return Eq_1; }
    MotionVectorRef Get_Eq_2() { return Eq_2; }
    MotionVectorRef Get_Eq_3() { return Eq_3; }

    MotionVariables* GetVariables_1() { return variables_1; }
    MotionVariables* GetVariables_2() { return variables_2; }
    MotionVariables* GetVariables_3() { return variables_3; }

    void SetVariables(T& m_tuple_carrier) {
        if (!m_tuple_carrier.GetVariables1() || !m_tuple_carrier.GetVariables2() || !m_tuple_carrier.GetVariables3()) {
            throw MotionException("ERROR. SetVariables() getting null pointer. \n");
        }
        variables_1 = m_tuple_carrier.GetVariables1();
        variables_2 = m_tuple_carrier.GetVariables2();
        variables_3 = m_tuple_carrier.GetVariables3();
    }

    void Update_auxiliary(double& g_i) {
        // 1- Assuming jacobians are already computed, now compute
        //   the matrices [Eq_a]=[invM_a]*[Cq_a]' and [Eq_b]
        if (variables_1->IsActive()) {
            variables_1->Compute_invMb_v(Eq_1, Cq_1.transpose());
        }
        if (variables_2->IsActive()) {
            variables_2->Compute_invMb_v(Eq_2, Cq_2.transpose());
        }
        if (variables_3->IsActive()) {
            variables_3->Compute_invMb_v(Eq_3, Cq_3.transpose());
        }

        // 2- Compute g_i = [Cq_i]*[invM_i]*[Cq_i]' + cfm_i
        if (variables_1->IsActive()) {
            g_i += Cq_1 * Eq_1;
        }
        if (variables_2->IsActive()) {
            g_i += Cq_2 * Eq_2;
        }
        if (variables_3->IsActive()) {
            g_i += Cq_3 * Eq_3;
        }
    }

    double Compute_Cq_q() {
        double ret = 0;

        if (variables_1->IsActive()) {
            ret += Cq_1 * variables_1->Get_qb();
        }

        if (variables_2->IsActive()) {
            ret += Cq_2 * variables_2->Get_qb();
        }

        if (variables_3->IsActive()) {
            ret += Cq_3 * variables_3->Get_qb();
        }

        return ret;
    }

    void Increment_q(const double deltal) {
        if (variables_1->IsActive()) {
            variables_1->Get_qb() += Eq_1 * deltal;
        }

        if (variables_2->IsActive()) {
            variables_2->Get_qb() += Eq_2 * deltal;
        }

        if (variables_3->IsActive()) {
            variables_3->Get_qb() += Eq_3 * deltal;
        }
    }

    void MultiplyAndAdd(double& result, const MotionVectorDynamic<double>& vect) const {
        if (variables_1->IsActive()) {
            result += Cq_1 * vect.segment(variables_1->GetOffset(), T::nvars1);
        }

        if (variables_2->IsActive()) {
            result += Cq_2 * vect.segment(variables_2->GetOffset(), T::nvars2);
        }

        if (variables_3->IsActive()) {
            result += Cq_3 * vect.segment(variables_3->GetOffset(), T::nvars3);
        }
    }

    void MultiplyTandAdd(MotionVectorDynamic<double>& result, double l) {
        if (variables_1->IsActive()) {
            result.segment(variables_1->GetOffset(), T::nvars1) += Cq_1.transpose() * l;
        }

        if (variables_2->IsActive()) {
            result.segment(variables_2->GetOffset(), T::nvars2) += Cq_2.transpose() * l;
        }

        if (variables_3->IsActive()) {
            result.segment(variables_3->GetOffset(), T::nvars3) += Cq_3.transpose() * l;
        }
    }

    void Build_Cq(MotionSparseMatrix& storage, int insrow) {
        if (variables_1->IsActive())
            PasteMatrix(storage, Cq_1, insrow, variables_1->GetOffset());
        if (variables_2->IsActive())
            PasteMatrix(storage, Cq_2, insrow, variables_2->GetOffset());
        if (variables_3->IsActive())
            PasteMatrix(storage, Cq_3, insrow, variables_3->GetOffset());
    }

    void Build_CqT(MotionSparseMatrix& storage, int inscol) {
        if (variables_1->IsActive())
            PasteMatrix(storage, Cq_1.transpose(), variables_1->GetOffset(), inscol);
        if (variables_2->IsActive())
            PasteMatrix(storage, Cq_2.transpose(), variables_2->GetOffset(), inscol);
        if (variables_3->IsActive())
            PasteMatrix(storage, Cq_3.transpose(), variables_3->GetOffset(), inscol);
    }
};


/// Case of tuple with reference to 4 MotionVariable objects:

template <class T>
class MotionConstraintTuple_4vars {
  protected:
    MotionVariables* variables_1;
    MotionVariables* variables_2;
    MotionVariables* variables_3;
    MotionVariables* variables_4;

    /// The [Cq] jacobian of the constraint, split in horizontal chunks
    MotionRowVectorN<double, T::nvars1> Cq_1;
    MotionRowVectorN<double, T::nvars2> Cq_2;
    MotionRowVectorN<double, T::nvars3> Cq_3;
    MotionRowVectorN<double, T::nvars4> Cq_4;

    /// The [Eq] product [Eq]=[invM]*[Cq]'
    MotionVectorN<double, T::nvars1> Eq_1;
    MotionVectorN<double, T::nvars2> Eq_2;
    MotionVectorN<double, T::nvars3> Eq_3;
    MotionVectorN<double, T::nvars4> Eq_4;

  public:
    /// 默认构造函数
    MotionConstraintTuple_4vars() : variables_1(nullptr), variables_2(nullptr), variables_3(nullptr), variables_4(nullptr) {
        Cq_1.setZero();
        Cq_2.setZero();
        Cq_3.setZero();
        Cq_4.setZero();
    }

    /// 拷贝构造函数
    MotionConstraintTuple_4vars(const MotionConstraintTuple_4vars& other) {
        variables_1 = other.variables_1;
        variables_2 = other.variables_2;
        variables_3 = other.variables_3;
        variables_4 = other.variables_4;
        Cq_1 = other.Cq_1;
        Cq_2 = other.Cq_2;
        Cq_3 = other.Cq_3;
        Cq_4 = other.Cq_4;
        Eq_1 = other.Eq_1;
        Eq_2 = other.Eq_2;
        Eq_3 = other.Eq_3;
        Eq_4 = other.Eq_4;
    }

    ~MotionConstraintTuple_4vars() {}

    /// Assignment operator: copy from other object
    MotionConstraintTuple_4vars& operator=(const MotionConstraintTuple_4vars& other) {
        variables_1 = other.variables_1;
        variables_2 = other.variables_2;
        variables_3 = other.variables_3;
        variables_4 = other.variables_4;
        Cq_1 = other.Cq_1;
        Cq_2 = other.Cq_2;
        Cq_3 = other.Cq_3;
        Cq_4 = other.Cq_4;
        Eq_1 = other.Eq_1;
        Eq_2 = other.Eq_2;
        Eq_3 = other.Eq_3;
        Eq_4 = other.Eq_4;
        return *this;
    }

    MotionRowVectorRef Get_Cq_1() { return Cq_1; }
    MotionRowVectorRef Get_Cq_2() { return Cq_2; }
    MotionRowVectorRef Get_Cq_3() { return Cq_3; }
    MotionRowVectorRef Get_Cq_4() { return Cq_4; }

    MotionVectorRef Get_Eq_1() { return Eq_1; }
    MotionVectorRef Get_Eq_2() { return Eq_2; }
    MotionVectorRef Get_Eq_3() { return Eq_3; }
    MotionVectorRef Get_Eq_4() { return Eq_4; }

    MotionVariables* GetVariables_1() { return variables_1; }
    MotionVariables* GetVariables_2() { return variables_2; }
    MotionVariables* GetVariables_3() { return variables_3; }
    MotionVariables* GetVariables_4() { return variables_4; }

    void SetVariables(T& m_tuple_carrier) {
        if (!m_tuple_carrier.GetVariables1() || !m_tuple_carrier.GetVariables2() || !m_tuple_carrier.GetVariables3() || !m_tuple_carrier.GetVariables4() ) {
            throw MotionException("ERROR. SetVariables() getting null pointer. \n");
        }
        variables_1 = m_tuple_carrier.GetVariables1();
        variables_2 = m_tuple_carrier.GetVariables2();
        variables_3 = m_tuple_carrier.GetVariables3();
        variables_4 = m_tuple_carrier.GetVariables4();
    }

    void Update_auxiliary(double& g_i) {
        // 1- Assuming jacobians are already computed, now compute
        //   the matrices [Eq_a]=[invM_a]*[Cq_a]' and [Eq_b]
        if (variables_1->IsActive()) {
            variables_1->Compute_invMb_v(Eq_1, Cq_1.transpose());
        }
        if (variables_2->IsActive()) {
            variables_2->Compute_invMb_v(Eq_2, Cq_2.transpose());
        }
        if (variables_3->IsActive()) {
            variables_3->Compute_invMb_v(Eq_3, Cq_3.transpose());
        }
        if (variables_4->IsActive()) {
            variables_4->Compute_invMb_v(Eq_4, Cq_4.transpose());
        }

        // 2- Compute g_i = [Cq_i]*[invM_i]*[Cq_i]' + cfm_i
        if (variables_1->IsActive()) {
            g_i += Cq_1 * Eq_1;
        }
        if (variables_2->IsActive()) {
            g_i += Cq_2 * Eq_2;
        }
        if (variables_3->IsActive()) {
            g_i += Cq_3 * Eq_3;
        }
        if (variables_4->IsActive()) {
            g_i += Cq_4 * Eq_4;
        }
    }

    double Compute_Cq_q() {
        double ret = 0;

        if (variables_1->IsActive()) {
            ret += Cq_1 * variables_1->Get_qb();
        }

        if (variables_2->IsActive()) {
            ret += Cq_2 * variables_2->Get_qb();
        }

        if (variables_3->IsActive()) {
            ret += Cq_3 * variables_3->Get_qb();
        }

        if (variables_4->IsActive()) {
            ret += Cq_4 * variables_4->Get_qb();
        }

        return ret;
    }

    void Increment_q(const double deltal) {
        if (variables_1->IsActive()) {
            variables_1->Get_qb() += Eq_1 * deltal;
        }

        if (variables_2->IsActive()) {
            variables_2->Get_qb() += Eq_2 * deltal;
        }

        if (variables_3->IsActive()) {
            variables_3->Get_qb() += Eq_3 * deltal;
        }

        if (variables_4->IsActive()) {
            variables_4->Get_qb() += Eq_4 * deltal;
        }
    }

    void MultiplyAndAdd(double& result, const MotionVectorDynamic<double>& vect) const {
        if (variables_1->IsActive()) {
            result += Cq_1 * vect.segment(variables_1->GetOffset(), T::nvars1);
        }

        if (variables_2->IsActive()) {
            result += Cq_2 * vect.segment(variables_2->GetOffset(), T::nvars2);
        }

        if (variables_3->IsActive()) {
            result += Cq_3 * vect.segment(variables_3->GetOffset(), T::nvars3);
        }

        if (variables_4->IsActive()) {
            result += Cq_4 * vect.segment(variables_4->GetOffset(), T::nvars4);
        }
    }

    void MultiplyTandAdd(MotionVectorDynamic<double>& result, double l) {
        if (variables_1->IsActive()) {
            result.segment(variables_1->GetOffset(), T::nvars1) += Cq_1.transpose() * l;
        }

        if (variables_2->IsActive()) {
            result.segment(variables_2->GetOffset(), T::nvars2) += Cq_2.transpose() * l;
        }

        if (variables_3->IsActive()) {
            result.segment(variables_3->GetOffset(), T::nvars3) += Cq_3.transpose() * l;
        }

        if (variables_4->IsActive()) {
            result.segment(variables_4->GetOffset(), T::nvars4) += Cq_4.transpose() * l;
        }
    }

    void Build_Cq(MotionSparseMatrix& storage, int insrow) {
        if (variables_1->IsActive())
            PasteMatrix(storage, Cq_1, insrow, variables_1->GetOffset());
        if (variables_2->IsActive())
            PasteMatrix(storage, Cq_2, insrow, variables_2->GetOffset());
        if (variables_3->IsActive())
            PasteMatrix(storage, Cq_3, insrow, variables_3->GetOffset());
        if (variables_4->IsActive())
            PasteMatrix(storage, Cq_4, insrow, variables_4->GetOffset());
    }

    void Build_CqT(MotionSparseMatrix& storage, int inscol) {
        if (variables_1->IsActive())
            PasteMatrix(storage, Cq_1.transpose(), variables_1->GetOffset(), inscol);
        if (variables_2->IsActive())
            PasteMatrix(storage, Cq_2.transpose(), variables_2->GetOffset(), inscol);
        if (variables_3->IsActive())
            PasteMatrix(storage, Cq_3.transpose(), variables_3->GetOffset(), inscol);
        if (variables_4->IsActive())
            PasteMatrix(storage, Cq_4.transpose(), variables_4->GetOffset(), inscol);
    }
};

/// This is a set of 'helper' classes that make easier to manage the templated
/// structure of the tuple constraints.

template <int N1>
class MotionVariableTupleCarrier_1vars {
  public:
    typedef MotionConstraintTuple_1vars<MotionVariableTupleCarrier_1vars<N1>> type_constraint_tuple;
    static const int nvars1 = N1;
    virtual ~MotionVariableTupleCarrier_1vars() {}
    virtual MotionVariables* GetVariables1() = 0;
};

template <int N1, int N2>
class MotionVariableTupleCarrier_2vars {
  public:
    typedef MotionConstraintTuple_2vars<MotionVariableTupleCarrier_2vars<N1, N2>> type_constraint_tuple;
    static int const nvars1 = N1;
    static int const nvars2 = N2;
    virtual ~MotionVariableTupleCarrier_2vars() {}
    virtual MotionVariables* GetVariables1() = 0;
    virtual MotionVariables* GetVariables2() = 0;
};

template <int N1, int N2, int N3>
class MotionVariableTupleCarrier_3vars {
  public:
    typedef MotionConstraintTuple_3vars<MotionVariableTupleCarrier_3vars<N1, N2, N3>> type_constraint_tuple;
    static int const nvars1 = N1;
    static int const nvars2 = N2;
    static int const nvars3 = N3;
    virtual ~MotionVariableTupleCarrier_3vars() {}
    virtual MotionVariables* GetVariables1() = 0;
    virtual MotionVariables* GetVariables2() = 0;
    virtual MotionVariables* GetVariables3() = 0;
};

template <int N1, int N2, int N3, int N4>
class MotionVariableTupleCarrier_4vars {
  public:
    typedef MotionConstraintTuple_4vars<MotionVariableTupleCarrier_4vars<N1, N2, N3, N4>> type_constraint_tuple;
    static int const nvars1 = N1;
    static int const nvars2 = N2;
    static int const nvars3 = N3;
    static int const nvars4 = N4;
    virtual ~MotionVariableTupleCarrier_4vars() {}
    virtual MotionVariables* GetVariables1() = 0;
    virtual MotionVariables* GetVariables2() = 0;
    virtual MotionVariables* GetVariables3() = 0;
    virtual MotionVariables* GetVariables4() = 0;
};

}  // end namespace motion

#endif
