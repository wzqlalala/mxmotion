#ifndef MOTION_VECTOR_H
#define MOTION_VECTOR_H

#include <algorithm>
#include <cmath>
#include <limits>

#include "motion/core/ClassFactory.h"
#include "motion/core/Matrix.h"
#include "motion/serialization/Archive.h"
#include "motion/serialization/ArchiveAsciiDump.h"

namespace motion {

/// 通用三维向量变量的定义，例如 3D 空间中的点。
/// 此类实现三维向量代数（Gibbs 积）。
/// MotionVector 按精度模板化，默认类型为 'double'。
///
/// 更多信息请参见 @ref mathematical_objects 手册页。
template <class Real = double>
class MotionVector {
  public:
    // 构造函数

    MotionVector();
    MotionVector(Real x, Real y, Real z);
    MotionVector(Real a);
    MotionVector(const MotionVector<Real>& other);

    /// 带类型转换的拷贝构造函数。
    template <class RealB>
    MotionVector(const MotionVector<RealB>& other);

    /// 访问分量
    Real& x() { return m_data[0]; }
    Real& y() { return m_data[1]; }
    Real& z() { return m_data[2]; }
    const Real& x() const { return m_data[0]; }
    const Real& y() const { return m_data[1]; }
    const Real& z() const { return m_data[2]; }

    /// 返回底层数组存储的常量指针。
    const Real* data() const { return m_data; }

    // EIGEN 互操作

    /// 从 Eigen 向量表达式构造三维向量。
    template <typename Derived>
    MotionVector(const Eigen::MatrixBase<Derived>& vec,
             typename std::enable_if<(Derived::MaxRowsAtCompileTime == 1 || Derived::MaxColsAtCompileTime == 1),
                                     Derived>::type* = 0) {
        m_data[0] = vec(0);
        m_data[1] = vec(1);
        m_data[2] = vec(2);
    }

    /// 将此三维向量视为 Eigen 向量。
    Eigen::Map<Eigen::Matrix<Real, 3, 1>> eigen() { return Eigen::Map<Eigen::Matrix<Real, 3, 1>>(m_data); }
    Eigen::Map<const Eigen::Matrix<Real, 3, 1>> eigen() const { return Eigen::Map<const Eigen::Matrix<Real, 3, 1>>(m_data); }

    /// 将 Eigen 向量表达式赋值给此三维向量。
    template <typename Derived>
    MotionVector& operator=(const Eigen::MatrixBase<Derived>& vec) {
        m_data[0] = vec(0);
        m_data[1] = vec(1);
        m_data[2] = vec(2);
        return *this;
    }

    // 设置函数

    /// 一次性设置向量的三个值。
    void Set(Real x, Real y, Real z);

    /// 将向量设置为另一向量的副本。
    void Set(const MotionVector<Real>& v);

    /// 将向量的所有分量设置为同一个标量值。
    void Set(Real s);

    /// 将向量设置为零向量。
    void SetNull();

    /// 如果此向量为零向量则返回 true。
    bool IsNull() const;

    /// 如果此向量等于另一向量则返回 true。
    bool Equals(const MotionVector<Real>& other) const;

    /// 如果此向量在容差 'tol' 范围内等于另一向量则返回 true。
    bool Equals(const MotionVector<Real>& other, Real tol) const;

    // 向量范数

    /// 计算向量的欧几里得范数，即其长度或大小。
    Real Length() const;

    /// 计算向量的欧几里得范数平方。
    Real Length2() const;

    /// 计算向量的无穷范数，即其各元素绝对值的最大值。
    Real LengthInf() const;

    // 运算符重载
    //
    // 注意：C++ 会自动创建临时对象来存储长公式（如 a= b*c*d）中的中间结果，
    // 因此使用运算符可能比合理使用 Dot()、Cross() 等函数（但可读性较差）得到更慢的结果。
    // 另请注意 C++ 运算符优先级规则！

    /// 下标运算符。
    Real& operator[](unsigned index);
    const Real& operator[](unsigned index) const;

    /// 赋值运算符（从另一向量复制）。
    MotionVector<Real>& operator=(const MotionVector<Real>& other);

    /// 带类型转换的赋值运算符（从另一向量复制）。
    template <class RealB>
    MotionVector<Real>& operator=(const MotionVector<RealB>& other);

    /// 符号取反运算符。
    MotionVector<Real> operator+() const;
    MotionVector<Real> operator-() const;

    /// 向量求和运算符。
    MotionVector<Real> operator+(const MotionVector<Real>& other) const;
    MotionVector<Real>& operator+=(const MotionVector<Real>& other);

    /// 向量求差运算符。
    MotionVector<Real> operator-(const MotionVector<Real>& other) const;
    MotionVector<Real>& operator-=(const MotionVector<Real>& other);

    /// 逐元素乘法运算符。
    /// 注意：这既不是点积也不是叉积。
    MotionVector<Real> operator*(const MotionVector<Real>& other) const;
    MotionVector<Real>& operator*=(const MotionVector<Real>& other);

    /// 逐元素除法运算符。
    /// 注意：三维向量代数是斜域、不可除代数，
    /// 因此此除法操作仅为逐元素除法。
    MotionVector<Real> operator/(const MotionVector<Real>& other) const;
    MotionVector<Real>& operator/=(const MotionVector<Real>& other);

    /// 标量缩放向量的运算符，如 V*s
    MotionVector<Real> operator*(Real s) const;
    MotionVector<Real>& operator*=(Real s);

    /// 标量倒数缩放向量的运算符，如 v/s
    MotionVector<Real> operator/(Real v) const;
    MotionVector<Real>& operator/=(Real v);

    /// 点积运算符：A^B 表示标量点积 A*B
    /// 注意：请注意运算符的低优先级（参见 C++ 优先级规则！）
    Real operator^(const MotionVector<Real>& other) const;

    /// 叉积运算符：A%B 表示向量叉积 AxB
    /// 注意：请注意运算符的低优先级（参见 C++ 优先级规则！）
    MotionVector<Real> operator%(const MotionVector<Real>& other) const;
    MotionVector<Real>& operator%=(const MotionVector<Real>& other);

    /// 逐分量比较运算符
    bool operator<=(const MotionVector<Real>& other) const;
    bool operator>=(const MotionVector<Real>& other) const;
    bool operator<(const MotionVector<Real>& other) const;
    bool operator>(const MotionVector<Real>& other) const;
    bool operator==(const MotionVector<Real>& other) const;
    bool operator!=(const MotionVector<Real>& other) const;

    // 函数

    /// 将此向量设置为 A 和 B 的和：this = A + B
    void Add(const MotionVector<Real>& A, const MotionVector<Real>& B);

    /// 将此向量设置为 A 和 B 的差：this = A - B
    void Sub(const MotionVector<Real>& A, const MotionVector<Real>& B);

    /// 将此向量设置为向量 A 与标量 s 的乘积：this = A * s
    void Mul(const MotionVector<Real>& A, Real s);

    /// 按标量缩放此向量：this *= s
    void Scale(Real s);

    /// 将此向量设置为 A 和 B 的叉积：this = A x B
    void Cross(const MotionVector<Real>& A, const MotionVector<Real>& B);

    /// 返回与另一向量的叉积：result = this x other
    MotionVector<Real> Cross(const MotionVector<Real> other) const;

    /// 返回与另一向量的点积：result = this ^ B
    Real Dot(const MotionVector<Real>& B) const;

    /// 原地归一化此向量，使其欧几里得长度为 1。
    /// 如果原向量长度为零则返回 false（此时向量被设置为 [1,0,0]），否则返回 true。
    bool Normalize();

    /// 返回此向量的归一化副本，欧几里得长度为 1。
    /// 不要与原地归一化的 Normalize() 混淆。
    MotionVector<Real> GetNormalized() const;

    /// 为向量指定新长度，保持方向不变。
    void SetLength(Real s);

    /// 使用 Gram-Schmidt 正交化方法找到以此向量为 X 轴的坐标系的三个正交向量。
    /// Vsingular（可选）设置 Dz 必须所在平面的法线。
    void DirToDxDyDz(MotionVector<Real>& Vx,
                     MotionVector<Real>& Vy,
                     MotionVector<Real>& Vz,
                     const MotionVector<Real>& Vsingular = MotionVector<Real>(0, 1, 0)) const;

    /// 返回绝对值最大的分量的索引。
    int GetMaxComponent() const;

    /// 返回与此向量正交的单位向量
    MotionVector<Real> GetOrthogonalVector() const;

    /// 允许将 transient m_data 序列化到存档的方法。
    void ArchiveOUT(MotionArchiveOut& marchive);

    /// 允许从存档反序列化 transient m_data 的方法。
    void ArchiveIN(MotionArchiveIn& marchive);

  private:
    Real m_data[3];

    /// 友元类声明
    template <typename RealB>
    friend class MotionVector;
};

MOTION_CLASS_VERSION(MotionVector<double>, 0)

// -----------------------------------------------------------------------------

/// 典型双精度向量的快捷方式，便于更快速地使用。
/// <pre>
/// 不必写
///    MotionVector<double> foo;
/// 或
///    MotionVector<> foo;
/// 你可以使用更简洁的版本
///    Vector foo;
/// </pre>
typedef MotionVector<double> Vector;

/// 典型单精度向量的快捷方式，便于更快速地使用。
/// <pre>
/// 不必写
///    MotionVector<float> foo;
/// 你可以使用更简洁的版本
///    Vector foo;
/// </pre>
typedef MotionVector<float> VectorF;

// -----------------------------------------------------------------------------
// 常量

MotionApi extern const MotionVector<double> VNULL;
MotionApi extern const MotionVector<double> VECT_X;
MotionApi extern const MotionVector<double> VECT_Y;
MotionApi extern const MotionVector<double> VECT_Z;

// -----------------------------------------------------------------------------
// 静态向量数学运算
//
// 这些函数供喜欢使用静态函数而非 MotionVector 类成员函数的人使用。
// 注意：有时合理使用以下函数可能比在向量类中使用重载运算符 +/-/* 得到更快的速度。
// 为了我们代码的最佳可读性，建议不要使用这些函数——请改用
// MotionVector 类的成员函数或运算符。

template <class RealA, class RealB>
RealA Vdot(const MotionVector<RealA>& va, const MotionVector<RealB>& vb) {
    return (RealA)((va.x() * vb.x()) + (va.y() * vb.y()) + (va.z() * vb.z()));
}

template <class RealA>
void Vset(MotionVector<RealA>& v, RealA mx, RealA my, RealA mz) {
    v.x() = mx;
    v.y() = my;
    v.z() = mz;
}

template <class RealA, class RealB>
MotionVector<RealA> Vadd(const MotionVector<RealA>& va, const MotionVector<RealB>& vb) {
    MotionVector<RealA> result;
    result.x() = va.x() + vb.x();
    result.y() = va.y() + vb.y();
    result.z() = va.z() + vb.z();
    return result;
}

template <class RealA, class RealB>
MotionVector<RealA> Vsub(const MotionVector<RealA>& va, const MotionVector<RealB>& vb) {
    MotionVector<RealA> result;
    result.x() = va.x() - vb.x();
    result.y() = va.y() - vb.y();
    result.z() = va.z() - vb.z();
    return result;
}

template <class RealA, class RealB>
MotionVector<RealA> Vcross(const MotionVector<RealA>& va, const MotionVector<RealB>& vb) {
    MotionVector<RealA> result;
    result.x() = (va.y() * vb.z()) - (va.z() * vb.y());
    result.y() = (va.z() * vb.x()) - (va.x() * vb.z());
    result.z() = (va.x() * vb.y()) - (va.y() * vb.x());
    return result;
}

template <class RealA, class RealB>
MotionVector<RealA> Vmul(const MotionVector<RealA>& va, RealB fact) {
    MotionVector<RealA> result;
    result.x() = va.x() * (RealA)fact;
    result.y() = va.y() * (RealA)fact;
    result.z() = va.z() * (RealA)fact;
    return result;
}

template <class RealA>
RealA Vlength(const MotionVector<RealA>& va) {
    return (RealA)va.Length();
}

template <class RealA>
MotionVector<RealA> Vnorm(const MotionVector<RealA>& va) {
    MotionVector<RealA> result(va);
    result.Normalize();
    return result;
}

template <class RealA, class RealB>
bool Vequal(const MotionVector<RealA>& va, const MotionVector<RealB>& vb) {
    return (va == vb);
}

template <class RealA>
bool Vnotnull(const MotionVector<RealA>& va) {
    return (va.x() != 0 || va.y() != 0 || va.z() != 0);
}

template <class RealA>
MotionVector<RealA> Vmin(const MotionVector<RealA>& va, const MotionVector<RealA>& vb) {
    MotionVector<RealA> result;
    result.x() = std::min(va.x(), vb.x());
    result.y() = std::min(va.y(), vb.y());
    result.z() = std::min(va.z(), vb.z());
    return result;
}

template <class RealA>
MotionVector<RealA> Vmax(const MotionVector<RealA>& va, const MotionVector<RealA>& vb) {
    MotionVector<RealA> result;
    result.x() = std::max(va.x(), vb.x());
    result.y() = std::max(va.y(), vb.y());
    result.z() = std::max(va.z(), vb.z());
    return result;
}

// 获取单位向量相对于 YZ 平面的天顶角  ***已废弃
template <class RealA>
double VangleYZplane(const MotionVector<RealA>& va) {
    return asin(Vdot(va, MotionVector<RealA>(1, 0, 0)));
}

// 获取单位向量相对于 YZ 平面的天顶角  ***已废弃
template <class RealA>
double VangleYZplaneNorm(const MotionVector<RealA>& va) {
    return acos(Vdot(va, MotionVector<RealA>(1, 0, 0)));
}

// 获取在 YZ 平面上的投影相对于 Y 向量的角度，
// 即绕 X 轴旋转。
template <class RealA>
double VangleRX(const MotionVector<RealA>& va) {
    Vector vproj;
    vproj.x() = 0;
    vproj.y() = va.y();
    vproj.z() = va.z();
    vproj = Vnorm(vproj);
    if (vproj.x() == 1)
        return 0;
    return acos(vproj.y());
}

// 上述两个函数的逆运算，给定相对于 YZ 平面法线的角度
// 和绕 X 轴的旋转角度来获取向量
template <class RealA>
MotionVector<RealA> VfromPolar(double norm_angle, double pol_angle) {
    MotionVector<> res;
    double projlen;
    res.x() = cos(norm_angle);  // 1) 绕 z 轴旋转 'norm.angle'
    res.y() = sin(norm_angle);
    res.z() = 0;
    projlen = res.y();
    res.y() = projlen * cos(pol_angle);
    res.z() = projlen * sin(pol_angle);
    return res;
}

// 从非归一化的 x 方向获取单位向量 DxDyDz。
// Vsingular 设置 Dz 必须所在平面的法线。
template <class RealA>
void XdirToDxDyDz(const MotionVector<RealA>& Vxdir,
                  const MotionVector<RealA>& Vsingular,
                  MotionVector<RealA>& Vx,
                  MotionVector<RealA>& Vy,
                  MotionVector<RealA>& Vz) {
    MotionVector<RealA> mVnull(0, 0, 0);
    double zlen;

    if (Vequal(Vxdir, mVnull))
        Vx = MotionVector<RealA>(1, 0, 0);
    else
        Vx = Vnorm(Vxdir);

    Vz = Vcross(Vx, Vsingular);
    zlen = Vlength(Vz);

    // 如果接近奇异点，更换参考向量
    if (zlen < 0.0001) {
        MotionVector<> mVsingular;
        if (std::abs(Vsingular.z()) < 0.9)
            mVsingular = MotionVector<RealA>(0, 0, 1);
        if (std::abs(Vsingular.y()) < 0.9)
            mVsingular = MotionVector<RealA>(0, 1, 0);
        if (std::abs(Vsingular.x()) < 0.9)
            mVsingular = MotionVector<RealA>(1, 0, 0);
        Vz = Vcross(Vx, mVsingular);
        zlen = Vlength(Vz);  // 现在应当具有非零长度。
    }

    // 归一化 Vz
    Vz = Vmul(Vz, 1.0 / zlen);
    // 计算 Vy
    Vy = Vcross(Vz, Vx);
}

/// 将三维向量插入输出流。
template <typename Real>
inline std::ostream& operator<<(std::ostream& out, const MotionVector<Real>& v) {
    out << v.x() << "  " << v.y() << "  " << v.z();
    return out;
}

// =============================================================================
// MotionVector<Real> 方法的实现
// =============================================================================

// -----------------------------------------------------------------------------
// 构造函数

template <class Real>
inline MotionVector<Real>::MotionVector() {
    m_data[0] = 0;
    m_data[1] = 0;
    m_data[2] = 0;
}

template <class Real>
inline MotionVector<Real>::MotionVector(Real a) {
    m_data[0] = a;
    m_data[1] = a;
    m_data[2] = a;
}

template <class Real>
inline MotionVector<Real>::MotionVector(Real x, Real y, Real z) {
    m_data[0] = x;
    m_data[1] = y;
    m_data[2] = z;
}

template <class Real>
inline MotionVector<Real>::MotionVector(const MotionVector<Real>& other) {
    m_data[0] = other.m_data[0];
    m_data[1] = other.m_data[1];
    m_data[2] = other.m_data[2];
}

template <class Real>
template <class RealB>
inline MotionVector<Real>::MotionVector(const MotionVector<RealB>& other) {
    m_data[0] = static_cast<Real>(other.m_data[0]);
    m_data[1] = static_cast<Real>(other.m_data[1]);
    m_data[2] = static_cast<Real>(other.m_data[2]);
}

// -----------------------------------------------------------------------------
// 下标运算符

template <class Real>
inline Real& MotionVector<Real>::operator[](unsigned index) {
    assert(index < 3);
    return m_data[index];
}

template <class Real>
inline const Real& MotionVector<Real>::operator[](unsigned index) const {
    assert(index < 3);
    return m_data[index];
}

// -----------------------------------------------------------------------------
// 赋值

template <class Real>
inline MotionVector<Real>& MotionVector<Real>::operator=(const MotionVector<Real>& other) {
    if (&other == this)
        return *this;
    m_data[0] = other.m_data[0];
    m_data[1] = other.m_data[1];
    m_data[2] = other.m_data[2];
    return *this;
}

template <class Real>
template <class RealB>
inline MotionVector<Real>& MotionVector<Real>::operator=(const MotionVector<RealB>& other) {
    m_data[0] = static_cast<Real>(other.m_data[0]);
    m_data[1] = static_cast<Real>(other.m_data[1]);
    m_data[2] = static_cast<Real>(other.m_data[2]);
    return *this;
}

// -----------------------------------------------------------------------------
// 符号运算符

template <class Real>
inline MotionVector<Real> MotionVector<Real>::operator+() const {
    return *this;
}

template <class Real>
inline MotionVector<Real> MotionVector<Real>::operator-() const {
    return MotionVector<Real>(-m_data[0], -m_data[1], -m_data[2]);
}

// -----------------------------------------------------------------------------
// 算术运算

template <class Real>
inline MotionVector<Real> MotionVector<Real>::operator+(const MotionVector<Real>& other) const {
    MotionVector<Real> v;

    v.m_data[0] = m_data[0] + other.m_data[0];
    v.m_data[1] = m_data[1] + other.m_data[1];
    v.m_data[2] = m_data[2] + other.m_data[2];

    return v;
}

template <class Real>
inline MotionVector<Real> MotionVector<Real>::operator-(const MotionVector<Real>& other) const {
    MotionVector<Real> v;

    v.m_data[0] = m_data[0] - other.m_data[0];
    v.m_data[1] = m_data[1] - other.m_data[1];
    v.m_data[2] = m_data[2] - other.m_data[2];

    return v;
}

template <class Real>
inline MotionVector<Real> MotionVector<Real>::operator*(const MotionVector<Real>& other) const {
    MotionVector<Real> v;

    v.m_data[0] = m_data[0] * other.m_data[0];
    v.m_data[1] = m_data[1] * other.m_data[1];
    v.m_data[2] = m_data[2] * other.m_data[2];

    return v;
}

template <class Real>
inline MotionVector<Real> MotionVector<Real>::operator/(const MotionVector<Real>& other) const {
    MotionVector<Real> v;

    v.m_data[0] = m_data[0] / other.m_data[0];
    v.m_data[1] = m_data[1] / other.m_data[1];
    v.m_data[2] = m_data[2] / other.m_data[2];

    return v;
}

template <class Real>
inline MotionVector<Real> MotionVector<Real>::operator*(Real s) const {
    MotionVector<Real> v;

    v.m_data[0] = m_data[0] * s;
    v.m_data[1] = m_data[1] * s;
    v.m_data[2] = m_data[2] * s;

    return v;
}

template <class Real>
inline MotionVector<Real> MotionVector<Real>::operator/(Real s) const {
    Real oos = 1 / s;
    MotionVector<Real> v;

    v.m_data[0] = m_data[0] * oos;
    v.m_data[1] = m_data[1] * oos;
    v.m_data[2] = m_data[2] * oos;

    return v;
}

template <class Real>
inline MotionVector<Real>& MotionVector<Real>::operator+=(const MotionVector<Real>& other) {
    m_data[0] += other.m_data[0];
    m_data[1] += other.m_data[1];
    m_data[2] += other.m_data[2];

    return *this;
}

template <class Real>
inline MotionVector<Real>& MotionVector<Real>::operator-=(const MotionVector<Real>& other) {
    m_data[0] -= other.m_data[0];
    m_data[1] -= other.m_data[1];
    m_data[2] -= other.m_data[2];

    return *this;
}

template <class Real>
inline MotionVector<Real>& MotionVector<Real>::operator*=(const MotionVector<Real>& other) {
    m_data[0] *= other.m_data[0];
    m_data[1] *= other.m_data[1];
    m_data[2] *= other.m_data[2];

    return *this;
}

template <class Real>
inline MotionVector<Real>& MotionVector<Real>::operator/=(const MotionVector<Real>& other) {
    m_data[0] /= other.m_data[0];
    m_data[1] /= other.m_data[1];
    m_data[2] /= other.m_data[2];

    return *this;
}

template <class Real>
inline MotionVector<Real>& MotionVector<Real>::operator*=(Real s) {
    m_data[0] *= s;
    m_data[1] *= s;
    m_data[2] *= s;

    return *this;
}

template <class Real>
inline MotionVector<Real>& MotionVector<Real>::operator/=(Real s) {
    Real oos = 1 / s;

    m_data[0] *= oos;
    m_data[1] *= oos;
    m_data[2] *= oos;

    return *this;
}

// -----------------------------------------------------------------------------
// 向量运算

template <class Real>
inline Real MotionVector<Real>::operator^(const MotionVector<Real>& other) const {
    return this->Dot(other);
}

template <class Real>
MotionVector<Real> MotionVector<Real>::operator%(const MotionVector<Real>& other) const {
    MotionVector<Real> v;
    v.Cross(*this, other);
    return v;
}

template <class Real>
inline MotionVector<Real>& MotionVector<Real>::operator%=(const MotionVector<Real>& other) {
    this->Cross(*this, other);
    return *this;
}

// -----------------------------------------------------------------------------
// 比较运算

template <class Real>
inline bool MotionVector<Real>::operator<=(const MotionVector<Real>& other) const {
    return m_data[0] <= other.m_data[0] && m_data[1] <= other.m_data[1] && m_data[2] <= other.m_data[2];
}

template <class Real>
inline bool MotionVector<Real>::operator>=(const MotionVector<Real>& other) const {
    return m_data[0] >= other.m_data[0] && m_data[1] >= other.m_data[1] && m_data[2] >= other.m_data[2];
}

template <class Real>
inline bool MotionVector<Real>::operator<(const MotionVector<Real>& other) const {
    return m_data[0] < other.m_data[0] && m_data[1] < other.m_data[1] && m_data[2] < other.m_data[2];
}

template <class Real>
inline bool MotionVector<Real>::operator>(const MotionVector<Real>& other) const {
    return m_data[0] > other.m_data[0] && m_data[1] > other.m_data[1] && m_data[2] > other.m_data[2];
}

template <class Real>
inline bool MotionVector<Real>::operator==(const MotionVector<Real>& other) const {
    return other.m_data[0] == m_data[0] && other.m_data[1] == m_data[1] && other.m_data[2] == m_data[2];
}

template <class Real>
inline bool MotionVector<Real>::operator!=(const MotionVector<Real>& other) const {
    return !(*this == other);
}

// -----------------------------------------------------------------------------
// 函数

template <class Real>
inline void MotionVector<Real>::Set(Real x, Real y, Real z) {
    m_data[0] = x;
    m_data[1] = y;
    m_data[2] = z;
}

template <class Real>
inline void MotionVector<Real>::Set(const MotionVector<Real>& v) {
    m_data[0] = v.m_data[0];
    m_data[1] = v.m_data[1];
    m_data[2] = v.m_data[2];
}

template <class Real>
inline void MotionVector<Real>::Set(Real s) {
    m_data[0] = s;
    m_data[1] = s;
    m_data[2] = s;
}

/// 将向量设置为零向量
template <class Real>
inline void MotionVector<Real>::SetNull() {
    m_data[0] = 0;
    m_data[1] = 0;
    m_data[2] = 0;
}

template <class Real>
inline bool MotionVector<Real>::IsNull() const {
    return m_data[0] == 0 && m_data[1] == 0 && m_data[2] == 0;
}

template <class Real>
inline bool MotionVector<Real>::Equals(const MotionVector<Real>& other) const {
    return (other.m_data[0] == m_data[0]) && (other.m_data[1] == m_data[1]) && (other.m_data[2] == m_data[2]);
}

template <class Real>
inline bool MotionVector<Real>::Equals(const MotionVector<Real>& other, Real tol) const {
    return (std::abs(other.m_data[0] - m_data[0]) < tol) && (std::abs(other.m_data[1] - m_data[1]) < tol) &&
           (std::abs(other.m_data[2] - m_data[2]) < tol);
}

template <class Real>
inline void MotionVector<Real>::Add(const MotionVector<Real>& A, const MotionVector<Real>& B) {
    m_data[0] = A.m_data[0] + B.m_data[0];
    m_data[1] = A.m_data[1] + B.m_data[1];
    m_data[2] = A.m_data[2] + B.m_data[2];
}

template <class Real>
inline void MotionVector<Real>::Sub(const MotionVector<Real>& A, const MotionVector<Real>& B) {
    m_data[0] = A.m_data[0] - B.m_data[0];
    m_data[1] = A.m_data[1] - B.m_data[1];
    m_data[2] = A.m_data[2] - B.m_data[2];
}

template <class Real>
inline void MotionVector<Real>::Mul(const MotionVector<Real>& A, Real s) {
    m_data[0] = A.m_data[0] * s;
    m_data[1] = A.m_data[1] * s;
    m_data[2] = A.m_data[2] * s;
}

template <class Real>
inline void MotionVector<Real>::Scale(Real s) {
    m_data[0] *= s;
    m_data[1] *= s;
    m_data[2] *= s;
}

template <class Real>
inline void MotionVector<Real>::Cross(const MotionVector<Real>& A, const MotionVector<Real>& B) {
    m_data[0] = (A.m_data[1] * B.m_data[2]) - (A.m_data[2] * B.m_data[1]);
    m_data[1] = (A.m_data[2] * B.m_data[0]) - (A.m_data[0] * B.m_data[2]);
    m_data[2] = (A.m_data[0] * B.m_data[1]) - (A.m_data[1] * B.m_data[0]);
}

template <class Real>
inline MotionVector<Real> MotionVector<Real>::Cross(const MotionVector<Real> other) const {
    MotionVector<Real> v;
    v.Cross(*this, other);
    return v;
}

template <class Real>
inline Real MotionVector<Real>::Dot(const MotionVector<Real>& B) const {
    return (m_data[0] * B.m_data[0]) + (m_data[1] * B.m_data[1]) + (m_data[2] * B.m_data[2]);
}

template <class Real>
inline Real MotionVector<Real>::Length() const {
    return sqrt(Length2());
}

template <class Real>
inline Real MotionVector<Real>::Length2() const {
    return this->Dot(*this);
}

template <class Real>
inline Real MotionVector<Real>::LengthInf() const {
    return std::max(std::max(std::abs(m_data[0]), std::abs(m_data[1])), std::abs(m_data[2]));
}

template <class Real>
inline bool MotionVector<Real>::Normalize() {
    Real length = this->Length();
    if (length < std::numeric_limits<Real>::min()) {
        m_data[0] = 1;
        m_data[1] = 0;
        m_data[2] = 0;
        return false;
    }
    this->Scale(1 / length);
    return true;
}

template <class Real>
inline MotionVector<Real> MotionVector<Real>::GetNormalized() const {
    MotionVector<Real> v(*this);
    v.Normalize();
    return v;
}

template <class Real>
inline void MotionVector<Real>::SetLength(Real s) {
    Normalize();
    Scale(s);
}

template <class Real>
inline void MotionVector<Real>::DirToDxDyDz(MotionVector<Real>& Vx,
                                        MotionVector<Real>& Vy,
                                        MotionVector<Real>& Vz,
                                        const MotionVector<Real>& Vsingular) const {
    // 设置 Vx。
    if (this->IsNull())
        Vx = MotionVector<Real>(1, 0, 0);
    else
        Vx = this->GetNormalized();

    Vz.Cross(Vx, Vsingular);
    Real zlen = Vz.Length();

    // 如果接近奇异点，更换奇异参考向量。
    if (zlen < 0.0001) {
        MotionVector<Real> mVsingular;

        if (std::abs(Vsingular.m_data[0]) < 0.9)
            mVsingular = MotionVector<Real>(1, 0, 0);
        else if (std::abs(Vsingular.m_data[1]) < 0.9)
            mVsingular = MotionVector<Real>(0, 1, 0);
        else if (std::abs(Vsingular.m_data[2]) < 0.9)
            mVsingular = MotionVector<Real>(0, 0, 1);

        Vz.Cross(Vx, mVsingular);
        zlen = Vz.Length();  // 现在应当具有非零长度。
    }

    // 归一化 Vz。
    Vz.Scale(1 / zlen);

    // 计算 Vy。
    Vy.Cross(Vz, Vx);
}

template <class Real>
inline int MotionVector<Real>::GetMaxComponent() const {
    int idx = 0;
    Real max = std::abs(m_data[0]);
    if (std::abs(m_data[1]) > max) {
        idx = 1;
        max = m_data[1];
    }
    if (std::abs(m_data[2]) > max) {
        idx = 2;
        max = m_data[2];
    }
    return idx;
}

template <class Real>
inline MotionVector<Real> MotionVector<Real>::GetOrthogonalVector() const {
    int idx1 = this->GetMaxComponent();
    int idx2 = (idx1 + 1) % 3;  // 循环到下一个分量
    int idx3 = (idx2 + 1) % 3;  // 循环到下一个分量

    // 通过在包含最大分量的平面内旋转来构造 v2
    MotionVector<Real> v2(-m_data[idx2], m_data[idx1], m_data[idx3]);

    // 构造法向量
    MotionVector<Real> ortho = Cross(v2);
    ortho.Normalize();
    return ortho;
}

// -----------------------------------------------------------------------------
// 流操作

template <class Real>
inline void MotionVector<Real>::ArchiveOUT(MotionArchiveOut& marchive) {
    // 建议：使用版本控制
    marchive.VersionWrite<MotionVector<double>>();  // 必须使用特化模板（任意）
    // 流输出所有成员 m_data
    marchive << MOTION_NVP(m_data[0], "x");
    marchive << MOTION_NVP(m_data[1], "y");
    marchive << MOTION_NVP(m_data[2], "z");
}

template <class Real>
inline void MotionVector<Real>::ArchiveIN(MotionArchiveIn& marchive) {
    // 建议：使用版本控制
    /*int version =*/ marchive.VersionRead<MotionVector<double>>();  // 必须使用特化模板（任意）
    // 流输入所有成员 m_data
    marchive >> MOTION_NVP(m_data[0], "x");
    marchive >> MOTION_NVP(m_data[1], "y");
    marchive >> MOTION_NVP(m_data[2], "z");
}

// -----------------------------------------------------------------------------
// 反向运算符

/// 标量缩放向量的运算符，如 s*V
template <class Real>
MotionVector<Real> operator*(Real s, const MotionVector<Real>& V) {
    return MotionVector<Real>(V.x() * s, V.y() * s, V.z() * s);
}

}  // end namespace motion

#endif
