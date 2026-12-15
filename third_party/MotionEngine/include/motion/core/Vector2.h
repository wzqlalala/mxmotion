#ifndef MOTION_VECTOR2_H
#define MOTION_VECTOR2_H

#include <algorithm>
#include <cmath>
#include <limits>

#include "motion/core/Mathematics.h"
#include "motion/serialization/Archive.h"

namespace motion {

/// Definition of a general purpose 2d vector.
/// MotionVector2 is templated by precision, with default 'double'.
template <class Real = double>
class MotionVector2 {
  public:
    // CONSTRUCTORS

    MotionVector2();
    MotionVector2(Real x, Real y);
    MotionVector2(Real a);
    MotionVector2(const MotionVector2<Real>& other);

    /// 拷贝构造函数 with type change.
    template <class RealB>
    MotionVector2(const MotionVector2<RealB>& other);

    /// Access to components
    Real& x() { return m_data[0]; }
    Real& y() { return m_data[1]; }
    const Real& x() const { return m_data[0]; }
    const Real& y() const { return m_data[1]; }

    /// Return const pointer to underlying array storage.
    const Real* data() const { return m_data; }

    // SET FUNCTIONS

    /// Set the two values of the vector at once.
    void Set(Real x, Real y);

    /// 设置 vector as a copy of another vector.
    void Set(const MotionVector2<Real>& v);

    /// 设置一个ll the vector components ts to the same scalar.
    void Set(Real s);

    /// Set the vector to the null vector.
    void SetNull();

    /// Return true if this vector is the null vector.
    bool IsNull() const;

    /// Return true if this vector is equal to another vector.
    bool Equals(const MotionVector2<Real>& other) const;

    /// Return true if this vector is equal to another vector, within a tolerance 'tol'.
    bool Equals(const MotionVector2<Real>& other, Real tol) const;

    // VECTOR NORMS

    /// Compute the euclidean norm of the vector, that is its length or magnitude.
    Real Length() const;

    /// Compute the squared euclidean norm of the vector.
    Real Length2() const;

    /// Compute the infinite norm of the vector,
    /// that is the maximum absolute value of one of its elements.
    Real LengthInf() const;

    // OPERATORS OVERLOADING

    /// Subscript operator.
    Real& operator[](unsigned index);
    const Real& operator[](unsigned index) const;

    /// Assignment operator (copy from another vector).
    MotionVector2<Real>& operator=(const MotionVector2<Real>& other);

    /// Assignment operator (copy from another vector) with type change.
    template <class RealB>
    MotionVector2<Real>& operator=(const MotionVector2<RealB>& other);

    /// Operators for sign change.
    MotionVector2<Real> operator+() const;
    MotionVector2<Real> operator-() const;

    /// Operator for vector sum.
    MotionVector2<Real> operator+(const MotionVector2<Real>& other) const;
    MotionVector2<Real>& operator+=(const MotionVector2<Real>& other);

    /// Operator for vector difference.
    MotionVector2<Real> operator-(const MotionVector2<Real>& other) const;
    MotionVector2<Real>& operator-=(const MotionVector2<Real>& other);

    /// Operator for element-wise multiplication.
    /// Note that this is not the dot product.
    MotionVector2<Real> operator*(const MotionVector2<Real>& other) const;
    MotionVector2<Real>& operator*=(const MotionVector2<Real>& other);

    /// Operator for element-wise division.
    MotionVector2<Real> operator/(const MotionVector2<Real>& other) const;
    MotionVector2<Real>& operator/=(const MotionVector2<Real>& other);

    /// Operator for scaling the vector by a scalar value, as V*s
    MotionVector2<Real> operator*(const Real s) const;
    MotionVector2<Real>& operator*=(const Real s);

    /// Operator for scaling the vector by inverse of a scalar value, as v/s
    MotionVector2<Real> operator/(const Real v) const;
    MotionVector2<Real>& operator/=(const Real v);

    /// Operator for dot product: A^B means the scalar dot-product A*B
    /// Note: pay attention to operator low precedence (see C++ precedence rules!)
    Real operator^(const MotionVector2<Real>& other) const;

    /// Component-wise comparison operators
    bool operator<=(const MotionVector2<Real>& other) const;
    bool operator>=(const MotionVector2<Real>& other) const;
    bool operator<(const MotionVector2<Real>& other) const;
    bool operator>(const MotionVector2<Real>& other) const;
    bool operator==(const MotionVector2<Real>& other) const;
    bool operator!=(const MotionVector2<Real>& other) const;

    // FUNCTIONS

    /// Set this vector to the sum of A and B: this = A + B
    void Add(const MotionVector2<Real>& A, const MotionVector2<Real>& B);

    /// Set this vector to the difference of A and B: this = A - B
    void Sub(const MotionVector2<Real>& A, const MotionVector2<Real>& B);

    /// Set this vector to the product of a vector A and scalar s: this = A * s
    void Mul(const MotionVector2<Real>& A, const Real s);

    /// Scale this vector by a scalar: this *= s
    void Scale(const Real s);

    /// 返回 dot product with another vector: result = this ^ B
    Real Dot(const MotionVector2<Real>& B) const;

    /// Normalize this vector in place, so that its euclidean length is 1.
    /// Return false if the original vector had zero length (in which case the vector
    /// set to [1,0,0]) and return true otherwise.
    bool Normalize();

    /// 返回一个 normalized copy of this vector, with euclidean length = 1.
    /// Not to be confused with Normalize() which normalizes in place.
    MotionVector2<Real> GetNormalized() const;

    /// Impose a new length to the vector, keeping the direction unchanged.
    void SetLength(Real s);

    /// Apply a 2D rotation of given angle (positive counterclockwise).
    void Rotate(Real angle);

    /// 返回 index of the largest component in absolute value.
    int GetMaxComponent() const;

    /// 返回一个 unit vector orthogonal to this vector
    MotionVector2<Real> GetOrthogonalVector() const;

    /// Method to allow serialization of transient m_data to archives.
    void ArchiveOUT(MotionArchiveOut& marchive);

    /// Method to allow de-serialization of transient m_data from archives.
    void ArchiveIN(MotionArchiveIn& marchive);

  private:
    Real m_data[2];

    /// Declaration of friend classes
    template <typename RealB>
    friend class MotionVector2;
};

MOTION_CLASS_VERSION(MotionVector2<double>, 0)

// -----------------------------------------------------------------------------
// STATIC VECTOR MATH OPERATIONS

template <class RealA, class RealB>
RealA Vdot(const MotionVector2<RealA> va, const MotionVector2<RealB> vb) {
    return (RealA)(va.x() * vb.x() + va.y() * vb.y());
}

template <class RealA>
void Vset(MotionVector2<RealA>& v, RealA mx, RealA my) {
    v.x() = mx;
    v.y() = my;
}

template <class RealA, class RealB>
MotionVector2<RealA> Vadd(const MotionVector2<RealA>& va, const MotionVector2<RealB>& vb) {
    return MotionVector2<RealA>(va.x() + vb.x(), va.y() + vb.y());
}

template <class RealA, class RealB>
MotionVector2<RealA> Vsub(const MotionVector2<RealA>& va, const MotionVector2<RealB>& vb) {
    return MotionVector2<RealA>(va.x() - vb.x(), va.y() - vb.y());
}

template <class RealA, class RealB>
MotionVector2<RealA> Vmul(const MotionVector2<RealA>& va, RealB fact) {
    return MotionVector2<RealA>(va.x() * (RealA)fact, va.y() * (RealA)fact);
}

template <class RealA>
RealA Vlength(const MotionVector2<RealA>& va) {
    return (RealA)va.Length();
}

template <class RealA>
MotionVector2<RealA> Vnorm(const MotionVector2<RealA>& va) {
    return va.GetNormalized();
}

template <class RealA, class RealB>
bool Vequal(const MotionVector2<RealA>& va, const MotionVector2<RealB>& vb) {
    return (va == vb);
}

template <class RealA>
bool Vnotnull(const MotionVector2<RealA>& va) {
    return (va.x() != 0 || va.y() != 0);
}

template <class RealA, class RealB>
MotionVector2<RealA> Vrot(const MotionVector2<RealA>& v, RealB angle) {
    MotionVector2<RealA> tmp(v);
    tmp.Rotate((RealA)angle);
    return tmp;
}

// =============================================================================
// IMPLEMENTATION OF MotionVector2<Real> methods
// =============================================================================

// -----------------------------------------------------------------------------
// Constructors

template <class Real>
inline MotionVector2<Real>::MotionVector2() {
    m_data[0] = 0;
    m_data[1] = 0;
}

template <class Real>
inline MotionVector2<Real>::MotionVector2(Real x, Real y) {
    m_data[0] = x;
    m_data[1] = y;
}

template <class Real>
inline MotionVector2<Real>::MotionVector2(Real a) {
    m_data[0] = a;
    m_data[1] = a;
}

template <class Real>
inline MotionVector2<Real>::MotionVector2(const MotionVector2<Real>& other) {
    m_data[0] = other.m_data[0];
    m_data[1] = other.m_data[1];
}

template <class Real>
template <class RealB>
inline MotionVector2<Real>::MotionVector2(const MotionVector2<RealB>& other) {
    m_data[0] = static_cast<Real>(other.m_data[0]);
    m_data[1] = static_cast<Real>(other.m_data[1]);
}

// -----------------------------------------------------------------------------
// Subscript operators

template <class Real>
inline Real& MotionVector2<Real>::operator[](unsigned index) {
    assert(index < 2);
    return m_data[index];
}

template <class Real>
inline const Real& MotionVector2<Real>::operator[](unsigned index) const {
    assert(index < 2);
    return m_data[index];
}

// -----------------------------------------------------------------------------
// Assignments

template <class Real>
inline MotionVector2<Real>& MotionVector2<Real>::operator=(const MotionVector2<Real>& other) {
    if (&other == this)
        return *this;
    m_data[0] = other.m_data[0];
    m_data[1] = other.m_data[1];
    return *this;
}

template <class Real>
template <class RealB>
inline MotionVector2<Real>& MotionVector2<Real>::operator=(const MotionVector2<RealB>& other) {
    m_data[0] = static_cast<Real>(other.m_data[0]);
    m_data[1] = static_cast<Real>(other.m_data[1]);
    return *this;
}

// -----------------------------------------------------------------------------
// Sign operators

template <class Real>
inline MotionVector2<Real> MotionVector2<Real>::operator+() const {
    return *this;
}

template <class Real>
inline MotionVector2<Real> MotionVector2<Real>::operator-() const {
    return MotionVector2<Real>(-m_data[0], -m_data[1]);
}

// -----------------------------------------------------------------------------
// Arithmetic operations

template <class Real>
inline MotionVector2<Real> MotionVector2<Real>::operator+(const MotionVector2<Real>& other) const {
    MotionVector2<Real> v;

    v.m_data[0] = m_data[0] + other.m_data[0];
    v.m_data[1] = m_data[1] + other.m_data[1];

    return v;
}

template <class Real>
inline MotionVector2<Real> MotionVector2<Real>::operator-(const MotionVector2<Real>& other) const {
    MotionVector2<Real> v;

    v.m_data[0] = m_data[0] - other.m_data[0];
    v.m_data[1] = m_data[1] - other.m_data[1];

    return v;
}

template <class Real>
inline MotionVector2<Real> MotionVector2<Real>::operator*(const MotionVector2<Real>& other) const {
    MotionVector2<Real> v;

    v.m_data[0] = m_data[0] * other.m_data[0];
    v.m_data[1] = m_data[1] * other.m_data[1];

    return v;
}

template <class Real>
inline MotionVector2<Real> MotionVector2<Real>::operator/(const MotionVector2<Real>& other) const {
    MotionVector2<Real> v;

    v.m_data[0] = m_data[0] / other.m_data[0];
    v.m_data[1] = m_data[1] / other.m_data[1];

    return v;
}

template <class Real>
inline MotionVector2<Real> MotionVector2<Real>::operator*(Real s) const {
    MotionVector2<Real> v;

    v.m_data[0] = m_data[0] * s;
    v.m_data[1] = m_data[1] * s;

    return v;
}

template <class Real>
inline MotionVector2<Real> MotionVector2<Real>::operator/(Real s) const {
    Real oos = 1 / s;
    MotionVector2<Real> v;

    v.m_data[0] = m_data[0] * oos;
    v.m_data[1] = m_data[1] * oos;

    return v;
}

template <class Real>
inline MotionVector2<Real>& MotionVector2<Real>::operator+=(const MotionVector2<Real>& other) {
    m_data[0] += other.m_data[0];
    m_data[1] += other.m_data[1];

    return *this;
}

template <class Real>
inline MotionVector2<Real>& MotionVector2<Real>::operator-=(const MotionVector2<Real>& other) {
    m_data[0] -= other.m_data[0];
    m_data[1] -= other.m_data[1];

    return *this;
}

template <class Real>
inline MotionVector2<Real>& MotionVector2<Real>::operator*=(const MotionVector2<Real>& other) {
    m_data[0] *= other.m_data[0];
    m_data[1] *= other.m_data[1];

    return *this;
}

template <class Real>
inline MotionVector2<Real>& MotionVector2<Real>::operator/=(const MotionVector2<Real>& other) {
    m_data[0] /= other.m_data[0];
    m_data[1] /= other.m_data[1];

    return *this;
}

template <class Real>
inline MotionVector2<Real>& MotionVector2<Real>::operator*=(Real s) {
    m_data[0] *= s;
    m_data[1] *= s;

    return *this;
}

template <class Real>
inline MotionVector2<Real>& MotionVector2<Real>::operator/=(Real s) {
    Real oos = 1 / s;

    m_data[0] *= oos;
    m_data[1] *= oos;

    return *this;
}

// -----------------------------------------------------------------------------
// Vector operations

template <class Real>
inline Real MotionVector2<Real>::operator^(const MotionVector2<Real>& other) const {
    return this->Dot(other);
}

// -----------------------------------------------------------------------------
// Comparison operations

template <class Real>
inline bool MotionVector2<Real>::operator<=(const MotionVector2<Real>& other) const {
    return m_data[0] <= other.m_data[0] && m_data[1] <= other.m_data[1];
}

template <class Real>
inline bool MotionVector2<Real>::operator>=(const MotionVector2<Real>& other) const {
    return m_data[0] >= other.m_data[0] && m_data[1] >= other.m_data[1];
}

template <class Real>
inline bool MotionVector2<Real>::operator<(const MotionVector2<Real>& other) const {
    return m_data[0] < other.m_data[0] && m_data[1] < other.m_data[1];
}

template <class Real>
inline bool MotionVector2<Real>::operator>(const MotionVector2<Real>& other) const {
    return m_data[0] > other.m_data[0] && m_data[1] > other.m_data[1];
}

template <class Real>
inline bool MotionVector2<Real>::operator==(const MotionVector2<Real>& other) const {
    return other.m_data[0] == m_data[0] && other.m_data[1] == m_data[1];
}

template <class Real>
inline bool MotionVector2<Real>::operator!=(const MotionVector2<Real>& other) const {
    return !(*this == other);
}

// -----------------------------------------------------------------------------
// Functions

template <class Real>
inline void MotionVector2<Real>::Set(const Real x, const Real y) {
    m_data[0] = x;
    m_data[1] = y;
}

template <class Real>
inline void MotionVector2<Real>::Set(const MotionVector2<Real>& v) {
    m_data[0] = v.m_data[0];
    m_data[1] = v.m_data[1];
}

template <class Real>
inline void MotionVector2<Real>::Set(const Real s) {
    m_data[0] = s;
    m_data[1] = s;
}

/// 设置 vector as a null vector
template <class Real>
inline void MotionVector2<Real>::SetNull() {
    m_data[0] = 0;
    m_data[1] = 0;
}

template <class Real>
inline bool MotionVector2<Real>::IsNull() const {
    return m_data[0] == 0 && m_data[1] == 0;
}

template <class Real>
inline bool MotionVector2<Real>::Equals(const MotionVector2<Real>& other) const {
    return (other.m_data[0] == m_data[0]) && (other.m_data[1] == m_data[1]);
}

template <class Real>
inline bool MotionVector2<Real>::Equals(const MotionVector2<Real>& other, Real tol) const {
    return (fabs(other.m_data[0] - m_data[0]) < tol) && (fabs(other.m_data[1] - m_data[1]) < tol);
}

template <class Real>
inline void MotionVector2<Real>::Add(const MotionVector2<Real>& A, const MotionVector2<Real>& B) {
    m_data[0] = A.m_data[0] + B.m_data[0];
    m_data[1] = A.m_data[1] + B.m_data[1];
}

template <class Real>
inline void MotionVector2<Real>::Sub(const MotionVector2<Real>& A, const MotionVector2<Real>& B) {
    m_data[0] = A.m_data[0] - B.m_data[0];
    m_data[1] = A.m_data[1] - B.m_data[1];
}

template <class Real>
inline void MotionVector2<Real>::Mul(const MotionVector2<Real>& A, const Real s) {
    m_data[0] = A.m_data[0] * s;
    m_data[1] = A.m_data[1] * s;
}

template <class Real>
inline void MotionVector2<Real>::Scale(const Real s) {
    m_data[0] *= s;
    m_data[1] *= s;
}

template <class Real>
inline Real MotionVector2<Real>::Dot(const MotionVector2<Real>& B) const {
    return (m_data[0] * B.m_data[0]) + (m_data[1] * B.m_data[1]);
}

template <class Real>
inline Real MotionVector2<Real>::Length() const {
    return sqrt(Length2());
}

template <class Real>
inline Real MotionVector2<Real>::Length2() const {
    return this->Dot(*this);
}

template <class Real>
inline Real MotionVector2<Real>::LengthInf() const {
    return std::max(fabs(m_data[0]), fabs(m_data[1]));
}

template <class Real>
inline bool MotionVector2<Real>::Normalize() {
    Real length = this->Length();
    if (length < std::numeric_limits<Real>::min()) {
        m_data[0] = 1;
        m_data[1] = 0;
        return false;
    }
    this->Scale(1 / length);
    return true;
}

template <class Real>
inline MotionVector2<Real> MotionVector2<Real>::GetNormalized() const {
    MotionVector2<Real> v(*this);
    v.Normalize();
    return v;
}

template <class Real>
inline void MotionVector2<Real>::SetLength(Real s) {
    Normalize();
    Scale(s);
}

template <class Real>
inline void MotionVector2<Real>::Rotate(Real angle) {
    Real ca = std::cos(angle);
    Real sa = std::sin(angle);
    Real tmp = m_data[0] * ca - m_data[1] * sa;
    m_data[1] = m_data[0] * sa + m_data[1] * ca;
    m_data[0] = tmp;
}

template <class Real>
inline int MotionVector2<Real>::GetMaxComponent() const {
    return (fabs(m_data[0]) > fabs(m_data[1])) ? 0 : 1;
}

template <class Real>
inline MotionVector2<Real> MotionVector2<Real>::GetOrthogonalVector() const {
    MotionVector2<Real> ortho(-m_data[1], m_data[0]);
    ortho.Normalize();
    return ortho;
}

// -----------------------------------------------------------------------------
// Streaming operations

template <class Real>
inline void MotionVector2<Real>::ArchiveOUT(MotionArchiveOut& marchive) {
    // suggested: use versioning
    marchive.VersionWrite<MotionVector2<double>>();  // must use specialized template (any)
    // stream out all member m_data
    marchive << MOTION_NVP(m_data[0], "x");
    marchive << MOTION_NVP(m_data[1], "y");
}

template <class Real>
inline void MotionVector2<Real>::ArchiveIN(MotionArchiveIn& marchive) {
    // suggested: use versioning
    /*int version =*/ marchive.VersionRead<MotionVector2<double>>();  // must use specialized template (any)
    // stream in all member m_data
    marchive >> MOTION_NVP(m_data[0], "x");
    marchive >> MOTION_NVP(m_data[1], "y");
}

// -----------------------------------------------------------------------------
// Reversed operators

/// Operator for scaling the vector by a scalar value, as s*V
template <class Real>
MotionVector2<Real> operator*(const Real s, const MotionVector2<Real>& V) {
    return MotionVector2<Real>(V.x() * s, V.y() * s);
}

}  // end namespace motion

#endif
