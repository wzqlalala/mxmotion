#ifndef MOTION_QUATERNION_H
#define MOTION_QUATERNION_H

#include <cmath>
#include <algorithm>
#include <limits>

#include "motion/core/ApiCE.h"
#include "motion/core/Matrix.h"
#include "motion/core/Vector.h"
#include "motion/core/Mathematics.h"

namespace motion {

/// 各种角度集的定义，用于转换。
enum class AngleSet {
    ANGLE_AXIS,
    EULERO,   ///< 序列: Z - X' - Z''
    CARDANO,  ///< 序列: Z - X' - Y''
    HPB,      ///< 序列:
    RXYZ,     ///< 序列: X - Y' - Z''
    RODRIGUEZ,
    QUATERNION,
};

/// 定义四元数对象的类，即四维数，也称为欧拉参数。
/// 四元数在表示三维旋转时非常有用。
///
/// 更多信息请参见 @ref manual_ChQuaternion  手册页。
template <class Real = double>
class MotionQuaternion {
  public:
    /// 默认构造函数。
    /// 注意：这构造一个零四元数 {0,0,0,0}，而非 {1,0,0,0} 单位四元数。
    MotionQuaternion();

    /// 从四个标量构造。第一个是实部，其余是 i,j,k 虚部
    MotionQuaternion(Real e0, Real e1, Real e2, Real e3);

    /// 从实部和包含 i,j,k 虚部的向量构造。
    MotionQuaternion(Real s, const MotionVector<Real>& v);

    /// 拷贝构造函数
    MotionQuaternion(const MotionQuaternion<Real>& other);

    /// 带类型转换的拷贝构造函数。
    template <class RealB>
    MotionQuaternion(const MotionQuaternion<RealB>& other);

    /// 访问分量
    Real& e0() { return m_data[0]; }
    Real& e1() { return m_data[1]; }
    Real& e2() { return m_data[2]; }
    Real& e3() { return m_data[3]; }
    const Real& e0() const { return m_data[0]; }
    const Real& e1() const { return m_data[1]; }
    const Real& e2() const { return m_data[2]; }
    const Real& e3() const { return m_data[3]; }

    /// 返回底层数组存储的常量指针。
    const Real* data() const { return m_data; }

    // EIGEN 互操作

    /// 从 Eigen 向量表达式构造四元数。
    template <typename Derived>
    MotionQuaternion(const Eigen::MatrixBase<Derived>& vec,
                 typename std::enable_if<(Derived::MaxRowsAtCompileTime == 1 || Derived::MaxColsAtCompileTime == 1),
                                         Derived>::type* = 0) {
        m_data[0] = vec(0);
        m_data[1] = vec(1);
        m_data[2] = vec(2);
        m_data[3] = vec(3);
    }

    /// 将此四元数视为 Eigen 向量。
    Eigen::Map<Eigen::Matrix<Real, 4, 1>> eigen() { return Eigen::Map<Eigen::Matrix<Real, 4, 1>>(m_data); }
    Eigen::Map<const Eigen::Matrix<Real, 4, 1>> eigen() const {
        return Eigen::Map<const Eigen::Matrix<Real, 4, 1>>(m_data);
    }

    /// 将 Eigen 向量表达式赋值给此四元数。
    template <typename Derived>
    MotionQuaternion& operator=(const Eigen::MatrixBase<Derived>& vec) {
        m_data[0] = vec(0);
        m_data[1] = vec(1);
        m_data[2] = vec(2);
        m_data[3] = vec(3);
        return *this;
    }

    // 设置与获取函数

    /// 一次性设置四元数的四个值
    void Set(Real e0, Real e1, Real e2, Real e3);

    /// 将四元数设置为另一四元数的副本
    void Set(const MotionQuaternion<Real>& q);

    /// 将四元数的四个分量设置为同一个标量值
    void Set(Real s);

    /// 将四元数设置为零四元数
    void SetNull();

    /// 将四元数设置为单位四元数
    void SetUnit();

    /// 仅设置标量部分
    void SetScalar(Real s);

    /// 仅设置向量部分
    void SetVector(const MotionVector<Real>& v);

    /// 如果四元数与另一四元数相同则返回 true
    bool Equals(const MotionQuaternion<Real>& other) const;

    /// 如果四元数在容差 'tol' 范围内等于另一四元数则返回 true
    bool Equals(const MotionQuaternion<Real>& other, Real tol) const;

    /// 仅获取向量部分
    MotionVector<Real> GetVector() const;

    /// 获取坐标系的 X 轴，给定表示坐标系方向的四元数。
    /// 注意：假设四元数已经归一化。
    MotionVector<Real> GetXaxis() const;

    /// 获取坐标系的 Y 轴，给定表示坐标系方向的四元数。
    /// 注意：假设四元数已经归一化。
    MotionVector<Real> GetYaxis() const;

    /// 获取坐标系的 Z 轴，给定表示坐标系方向的四元数。
    /// 注意：假设四元数已经归一化。
    MotionVector<Real> GetZaxis() const;

    // 四元数范数

    /// 计算四元数的欧几里得范数，即其长度或大小。
    Real Length() const;

    /// 计算四元数的欧几里得范数平方。
    Real Length2() const;

    /// 计算四元数的无穷范数，即其各元素绝对值的最大值。
    Real LengthInf() const;

    // 运算符重载

    /// 下标运算符。
    Real& operator[](unsigned index);
    const Real& operator[](unsigned index) const;

    /// 赋值运算符：从另一四元数复制。
    MotionQuaternion<Real>& operator=(const MotionQuaternion<Real>& other);

    /// 符号取反运算符。
    MotionQuaternion<Real> operator+() const;
    MotionQuaternion<Real> operator-() const;

    /// 求共轭四元数的运算符（原四元数不变）。
    /// 共轭四元数的向量部分符号取反。
    MotionQuaternion<Real> operator!() const;

    /// 四元数求和运算符。
    MotionQuaternion<Real> operator+(const MotionQuaternion<Real>& other) const;
    MotionQuaternion<Real>& operator+=(const MotionQuaternion<Real>& other);

    /// 四元数求差运算符。
    MotionQuaternion<Real> operator-(const MotionQuaternion<Real>& other) const;
    MotionQuaternion<Real>& operator-=(const MotionQuaternion<Real>& other);

    // 注意
    // 以下 * 和 *= 运算符在 2014年9月13日 之前具有不同的行为，
    // 但假设没有人以之前的逐元素乘积形式使用 * *=。
    // 现在 * 运算符将用于经典的四元数乘法，与旧的 % 运算符相同。
    // 这样做是为了与 MotionFrames 等的 * 运算符更加一致。

    /// 四元数乘法运算符：A*B 表示典型的四元数乘法。
    /// 注意：
    /// - 由于单位四元数可以表示旋转，乘积可以表示旋转的串联：
    ///        frame_rotation_2to0 = frame_rotation_1to0 * frame_rotation_2to1
    /// - 请注意运算符的低优先级（参见 C++ 优先级规则！）
    /// - 四元数乘法不可交换。
    MotionQuaternion<Real> operator*(const MotionQuaternion<Real>& other) const;

    /// 四元数乘法与赋值运算符：
    /// A*=B 表示 A'=A*B，即典型的四元数乘法。
    /// 注意：
    /// - 由于单位四元数可以表示旋转，乘积可以表示
    ///   运动链中旋转的后串联。
    /// - 四元数乘法不可交换。
    MotionQuaternion<Real>& operator*=(const MotionQuaternion<Real>& other);

    /// "镜像"四元数乘法运算符：A>>B = B*A。
    /// 注意：
    /// - 由于单位四元数可以表示旋转，乘积可以表示旋转的串联：
    ///       frame_rotation_2to0 = frame_rotation_2to1 >> frame_rotation_1to0
    /// - 请注意运算符的低优先级（参见 C++ 优先级规则！）
    /// - 四元数乘法不可交换。
    MotionQuaternion<Real> operator>>(const MotionQuaternion<Real>& other) const;

    /// 四元数"镜像"乘法与赋值运算符：
    /// A>>=B 表示 A'=A>>B，或 A'=B*A，即典型的四元数乘法。
    /// 注意：
    /// - 由于单位四元数可以表示旋转，乘积可以表示
    ///   运动链中旋转的前串联。
    /// - 四元数乘法不可交换。
    MotionQuaternion<Real>& operator>>=(const MotionQuaternion<Real>& other);

    // 标量缩放四元数的运算符，如 q*s。
    MotionQuaternion<Real> operator*(Real s) const;
    MotionQuaternion<Real>& operator*=(Real s);

    /// 逐元素除法运算符。
    /// 注意：这不是四元数除法运算。
    MotionQuaternion<Real> operator/(const MotionQuaternion<Real>& other) const;
    MotionQuaternion<Real>& operator/=(const MotionQuaternion<Real>& other);

    /// 标量倒数缩放四元数的运算符，如 q/s。
    MotionQuaternion<Real> operator/(Real s) const;
    MotionQuaternion<Real>& operator/=(Real s);

    /// 四元数乘法运算符：A%B 表示典型的四元数乘法 AxB。
    /// 注意：已废弃，请改用 * 运算符。
    MotionQuaternion<Real> operator%(const MotionQuaternion<Real>& other) const;
    MotionQuaternion<Real>& operator%=(const MotionQuaternion<Real>& other);

    /// 点积运算符：A^B 表示标量点积 A*B。
    /// 注意：请注意运算符的低优先级（参见 C++ 优先级规则！）
    Real operator^(const MotionQuaternion<Real>& other) const;

    /// 逐分量比较运算符。
    bool operator<=(const MotionQuaternion<Real>& other) const;
    bool operator>=(const MotionQuaternion<Real>& other) const;
    bool operator<(const MotionQuaternion<Real>& other) const;
    bool operator>(const MotionQuaternion<Real>& other) const;
    bool operator==(const MotionQuaternion<Real>& other) const;
    bool operator!=(const MotionQuaternion<Real>& other) const;

    // 函数

    /// 将此四元数设置为 A 和 B 的和：this = A + B。
    void Add(const MotionQuaternion<Real>& A, const MotionQuaternion<Real>& B);

    /// 将此四元数设置为 A 和 B 的差：this = A - B。
    void Sub(const MotionQuaternion<Real>& A, const MotionQuaternion<Real>& B);

    /// 将此四元数设置为两个四元数 A 和 B 的四元数乘积，
    /// 遵循经典的 Hamilton 规则：this = AxB。
    /// 这是真正的、典型的四元数乘法，不可交换。
    void Cross(const MotionQuaternion<Real>& qa, const MotionQuaternion<Real>& qb);

    /// 返回与另一四元数的点积：result = this ^ B。
    Real Dot(const MotionQuaternion<Real>& B) const;

    /// 将此四元数设置为四元数 A 与标量 s 的乘积：this = A * s。
    void Mul(const MotionQuaternion<Real>& A, Real s);

    /// 按标量缩放此四元数：this *= s。
    void Scale(Real s);

    /// 原地归一化此四元数，使其欧几里得长度为 1。
    /// 如果原四元数长度为零则返回 false（此时四元数被设置为 [1,0,0,0]），否则返回 true。
    bool Normalize();

    /// 返回此四元数的归一化副本，欧几里得长度为 1。
    /// 不要与原地归一化的 Normalize() 混淆。
    MotionQuaternion<Real> GetNormalized() const;

    /// 将此四元数设置为 A 四元数的共轭。
    void Conjugate(const MotionQuaternion<Real>& A);

    /// 原地共轭此四元数（其向量部分符号取反）。
    void Conjugate();

    /// 返回此四元数的共轭版本。
    MotionQuaternion<Real> GetConjugate() const;

    /// 返回此四元数的逆。
    MotionQuaternion<Real> GetInverse() const;

    // 变换

    /// 基于此四元数旋转向量 A：res=p*[0,A]*p'
    /// （速度优化版本）。自同态假设 p 已经归一化。
    MotionVector<Real> Rotate(const MotionVector<Real>& A) const;

    /// 基于此四元数的共轭旋转向量 A：res=p'*[0,A]*p
    /// （速度优化版本）。自同态假设 p 已经归一化。
    MotionVector<Real> RotateBack(const MotionVector<Real>& A) const;

    // 转换

    /// 从旋转向量（即以长度为旋转角度的三维旋转轴）设置四元数，
    /// 定义在绝对坐标中。
    /// 如果需要分离的轴和角度，请使用 Q_from_AngAxis()。
    void Q_from_Rotv(const MotionVector<Real>& angle_axis);

    /// 从四元数获取旋转向量（即以长度为旋转角度的三维旋转轴）。
    /// 如果需要分离的轴和角度，请改用 Q_to_AngAxis()。
    MotionVector<Real> Q_to_Rotv();

    /// 从旋转角度和轴设置四元数，定义在绝对坐标中。
    /// 假设轴是固定的，即在旋转过程中保持不变！
    /// 注意：轴必须归一化！
    /// 如果直接需要旋转向量=轴*角度，请使用 Q_from_Rotv()。
    void Q_from_AngAxis(Real angle, const MotionVector<Real>& axis);

    /// 从绕 X 轴的旋转角度设置四元数。
    void Q_from_AngX(Real angleX) { Q_from_AngAxis(angleX, MotionVector<Real>(1, 0, 0)); }

    /// 从绕 Y 轴的旋转角度设置四元数。
    void Q_from_AngY(Real angleY) { Q_from_AngAxis(angleY, MotionVector<Real>(0, 1, 0)); }

    /// 从绕 Z 轴的旋转角度设置四元数。
    void Q_from_AngZ(Real angleZ) { Q_from_AngAxis(angleZ, MotionVector<Real>(0, 0, 1)); }

    /// 将四元数转换为旋转角度和轴，定义在绝对坐标中。
    /// 结果角度和轴必须作为参数传入。
    /// 注意：角度在 [-PI....+PI] 范围内。另请记住 (角度, 轴) 与 (-角度, -轴) 相同。
    /// 如果直接需要旋转向量=轴*角度，请使用 Q_to_Rotv()。
    void Q_to_AngAxis(Real& a_angle, MotionVector<Real>& a_axis) const;

    /// 从三个角度（NASA 角度集）heading, bank 和 attitude 设置四元数。
    void Q_from_NasaAngles(const MotionVector<Real>& ang);

    /// 将四元数转换为三个角度（NASA 角度集）heading, bank 和 attitude。
    MotionVector<Real> Q_to_NasaAngles();

    /// 从三个角度（Euler 序列 123）roll, pitch 和 yaw 设置四元数。
    void Q_from_Euler123(const MotionVector<Real>& ang);

    /// 将四元数转换为三个角度（Euler 序列 123）roll, pitch 和 yaw。
    MotionVector<Real> Q_to_Euler123();

    /// 设置四元数 dq/dt。输入：绝对坐标中指定的角速度向量 w，
    /// 以及表示为四元数 q 的旋转。
    void Qdt_from_Wabs(const MotionVector<Real>& w, const MotionQuaternion<Real>& q);

    /// 设置四元数 dq/dt。输入：相对坐标中指定的角速度向量 w，
    /// 以及表示为四元数 q 的旋转。
    void Qdt_from_Wrel(const MotionVector<Real>& w, const MotionQuaternion<Real>& q);

    /// 计算绝对坐标中指定的角速度向量 'w'，
    /// 来自四元数 dq/dt 和表示为四元数 q 的旋转。
    void Qdt_to_Wabs(MotionVector<Real>& w, const MotionQuaternion<Real>& q);

    /// 计算相对坐标中指定的角速度向量 'w'，
    /// 来自四元数 dq/dt 和表示为四元数 q 的旋转。
    void Qdt_to_Wrel(MotionVector<Real>& w, const MotionQuaternion<Real>& q);

    /// 设置四元数 ddq/dtdt。输入：绝对坐标中指定的角加速度向量 'a'，
    /// 表示为四元数 q 的旋转，以及表示为四元数 'q_dt' 的旋转速度。
    void Qdtdt_from_Aabs(const MotionVector<Real>& a, const MotionQuaternion<Real>& q, const MotionQuaternion<Real>& q_dt);

    /// 设置四元数 ddq/dtdt。输入：相对坐标中指定的角加速度向量 'a'，
    /// 表示为四元数 q 的旋转，以及表示为四元数 'q_dt' 的旋转速度。
    void Qdtdt_from_Arel(const MotionVector<Real>& a, const MotionQuaternion<Real>& q, const MotionQuaternion<Real>& q_dt);

    /// 设置四元数 dq/dt。输入：旋转轴 'axis'（假设已归一化
    /// 且在绝对坐标中表达），角速度 'angle_dt'（标量值），
    /// 以及表示为四元数 'q' 的旋转。
    void Qdt_from_AngAxis(const MotionQuaternion<Real>& q, Real angle_dt, const MotionVector<Real>& axis);

    /// 设置四元数 ddq/dtdt。输入：角加速度轴 'axis'（假设已
    /// 归一化且在绝对坐标中表达），角加速度 'angle_dtdt'（标量值），
    /// 表示为四元数 'quat' 的旋转以及旋转速度 'q_dt'。
    void Qdtdt_from_AngAxis(const MotionQuaternion<Real>& q,
                            const MotionQuaternion<Real>& q_dt,
                            Real angle_dtdt,
                            const MotionVector<Real>& axis);

    /// 给定四元数的虚部（向量部分）{e1 e2 e3}，
    /// 尝试设置完整四元数 q = {e0, e1, e2, e3}。同样适用于 q_dt 和 q_dtdt。
    /// 注意：可能出现奇异情况！
    void ImmQ_complete(const MotionVector<Real>& qimm);
    void ImmQ_dt_complete(const MotionQuaternion<Real>& q, const MotionVector<Real>& qimm_dt);
    void ImmQ_dtdt_complete(const MotionQuaternion<Real>& q,
                            const MotionQuaternion<Real>& qdt,
                            const MotionVector<Real>& qimm_dtdt);

    /// 允许将 transient m_data 序列化到存档的方法。
    void ArchiveOUT(MotionArchiveOut& marchive);

    /// 允许从存档反序列化 transient m_data 的方法。
    void ArchiveIN(MotionArchiveIn& marchive);

  private:
    /// 数据按顺序 e0, e1, e2, e3 存储
    Real m_data[4];

    /// 友元类声明
    template <typename RealB>
    friend class MotionQuaternion;
};

MOTION_CLASS_VERSION(MotionQuaternion<double>, 0)

// -----------------------------------------------------------------------------

/// 典型双精度四元数的快捷方式，便于更快速地使用。
/// <pre>
/// 不必写
///    MotionQuaternion<double> foo;
/// 或
///    MotionQuaternion<> foo;
/// 你可以使用更简洁的版本
///    Quaternion foo;
/// </pre>
typedef MotionQuaternion<double> Quaternion;

/// 典型单精度四元数的快捷方式，便于更快速地使用。
/// <pre>
/// 不必写
///    MotionQuaternion<float> foo;
/// 你可以使用更简洁的版本
///    Quaternion foo;
/// </pre>
typedef MotionQuaternion<float> QuaternionF;

// -----------------------------------------------------------------------------
// 常量

/// 常量零四元数：{0, 0, 0, 0}
MotionApi extern const MotionQuaternion<double> QNULL;

/// 常量单位四元数：{1, 0, 0, 0}，
/// 对应无旋转（对角旋转矩阵）
MotionApi extern const MotionQuaternion<double> QUNIT;

// 90 度旋转常量：
MotionApi extern const MotionQuaternion<double> Q_ROTATE_Y_TO_X;
MotionApi extern const MotionQuaternion<double> Q_ROTATE_Y_TO_Z;
MotionApi extern const MotionQuaternion<double> Q_ROTATE_X_TO_Y;
MotionApi extern const MotionQuaternion<double> Q_ROTATE_X_TO_Z;
MotionApi extern const MotionQuaternion<double> Q_ROTATE_Z_TO_Y;
MotionApi extern const MotionQuaternion<double> Q_ROTATE_Z_TO_X;

// 180 度旋转常量：
MotionApi extern const MotionQuaternion<double> Q_FLIP_AROUND_X;
MotionApi extern const MotionQuaternion<double> Q_FLIP_AROUND_Y;
MotionApi extern const MotionQuaternion<double> Q_FLIP_AROUND_Z;

// -----------------------------------------------------------------------------
// 静态四元数数学运算
//
// 这些函数供喜欢使用静态函数而非 MotionQuaternion 类成员函数的人使用。
// 注意：有时合理使用以下函数可能比在四元数类中使用重载运算符 +/-/* 得到更快的速度。

MotionApi double Qlength(const MotionQuaternion<double>& q);

MotionApi MotionQuaternion<double> Qadd(const MotionQuaternion<double>& qa, const MotionQuaternion<double>& qb);

MotionApi MotionQuaternion<double> Qsub(const MotionQuaternion<double>& qa, const MotionQuaternion<double>& qb);

MotionApi MotionQuaternion<double> Qscale(const MotionQuaternion<double>& q, double fact);

/// 返回四元数的第二范数。欧拉参数的范数为 1
MotionApi MotionQuaternion<double> Qnorm(const MotionQuaternion<double>& q);

/// 从旋转角度和轴获取四元数，定义在绝对坐标中。
/// 假设轴是固定的，即在旋转过程中保持不变。
/// 'axis' 向量必须归一化。
MotionApi MotionQuaternion<double> Q_from_AngAxis(double angle, const MotionVector<double>& axis);

/// 从指定从一个向量到另一个向量的旋转的源向量和目标向量获取四元数。
/// 向量无需归一化。
MotionApi MotionQuaternion<double> Q_from_Vect_to_Vect(const MotionVector<double>& fr_vect, const MotionVector<double>& to_vect);

MotionApi MotionQuaternion<double> Q_from_NasaAngles(const MotionVector<double>& RxRyRz);

MotionApi MotionVector<double> Q_to_NasaAngles(const MotionQuaternion<double>& mq);

MotionApi MotionQuaternion<double> Q_from_Euler123(const MotionVector<double>& RxRyRz);

MotionApi MotionVector<double> Q_to_Euler123(const MotionQuaternion<double>& mq);

MotionApi MotionQuaternion<double> Q_from_AngZ(double angleZ);

MotionApi MotionQuaternion<double> Q_from_AngX(double angleX);

MotionApi MotionQuaternion<double> Q_from_AngY(double angleY);

MotionApi void Q_to_AngAxis(const MotionQuaternion<double>& quat, double& angle, MotionVector<double>& axis);

/// 从角速度向量获取四元数时间导数，w 在局部坐标中指定。
MotionApi MotionQuaternion<double> Qdt_from_Wrel(const MotionVector<double>& w, const Quaternion& q);

/// 从角速度向量获取四元数时间导数，w 在绝对坐标中指定。
MotionApi MotionQuaternion<double> Qdt_from_Wabs(const MotionVector<double>& w, const Quaternion& q);

/// 从四元数、旋转速度和轴获取时间导数，轴在绝对坐标中定义。
MotionApi MotionQuaternion<double> Qdt_from_AngAxis(const MotionQuaternion<double>& quat,
                                            double angle_dt,
                                            const MotionVector<double>& axis);

/// 从角加速度向量获取四元数一阶导数，a 在绝对坐标中指定。
MotionApi MotionQuaternion<double> Qdtdt_from_Aabs(const MotionVector<double>& a,
                                           const MotionQuaternion<double>& q,
                                           const MotionQuaternion<double>& q_dt);

/// 从角加速度向量获取四元数二阶导数，a 在相对坐标中指定。
MotionApi MotionQuaternion<double> Qdtdt_from_Arel(const MotionVector<double>& a,
                                           const MotionQuaternion<double>& q,
                                           const MotionQuaternion<double>& q_dt);

/// 从四元数、角加速度和轴获取二阶时间导数，轴在绝对坐标中定义。
MotionApi MotionQuaternion<double> Qdtdt_from_AngAxis(double angle_dtdt,
                                              const MotionVector<double>& axis,
                                              const MotionQuaternion<double>& q,
                                              const MotionQuaternion<double>& q_dt);

/// 返回四元数的共轭 [s,v1,v2,v3] 即 [s,-v1,-v2,-v3]
MotionApi MotionQuaternion<double> Qconjugate(const MotionQuaternion<double>& q);

/// 返回两个四元数的乘积。不可交换（类似于向量的叉积）。
MotionApi MotionQuaternion<double> Qcross(const MotionQuaternion<double>& qa, const MotionQuaternion<double>& qb);

/// 检查两个四元数是否相等。
MotionApi bool Qequal(const MotionQuaternion<double>& qa, const MotionQuaternion<double>& qb);

/// 检查四元数是否非零。
MotionApi bool Qnotnull(const MotionQuaternion<double>& qa);

/// 给定四元数的虚部（向量部分）{e1 e2 e3}，
/// 求完整四元数 q = {e0, e1, e2, e3}。
/// 注意：可能存在奇异情况。
MotionApi MotionQuaternion<double> ImmQ_complete(const MotionVector<double>& qimm);

/// 给定四元数时间导数的虚部（向量部分）{e1 e2 e3}，
/// 求完整四元数 q = {e0, e1, e2, e3}。
/// 注意：可能存在奇异情况。
MotionApi MotionQuaternion<double> ImmQ_dt_complete(const MotionQuaternion<double>& mq, const MotionVector<double>& qimm_dt);

/// 给定四元数二阶时间导数的虚部（向量部分）{e1 e2 e3}，
/// 求完整四元数 q = {e0, e1, e2, e3}。
/// 注意：可能存在奇异情况。
MotionApi MotionQuaternion<double> ImmQ_dtdt_complete(const MotionQuaternion<double>& mq,
                                              const MotionQuaternion<double>& mqdt,
                                              const MotionVector<double>& qimm_dtdt);

MotionApi MotionVector<double> VaxisXfromQuat(const MotionQuaternion<double>& quat);

/// 角度转换工具。
MotionApi MotionVector<double> Quat_to_Angle(AngleSet angset, const MotionQuaternion<double>& mquat);
MotionApi MotionVector<double> Angle_to_Angle(AngleSet setfrom, AngleSet setto, const MotionVector<double>& mangles);
MotionApi MotionQuaternion<double> Angle_to_Quat(AngleSet angset, const MotionVector<double>& mangles);
MotionApi MotionQuaternion<double> AngleDT_to_QuatDT(AngleSet angset,
                                             const MotionVector<double>& mangles,
                                             const MotionQuaternion<double>& q);
MotionApi MotionQuaternion<double> AngleDTDT_to_QuatDTDT(AngleSet angset,
                                                 const MotionVector<double>& mangles,
                                                 const MotionQuaternion<double>& q);

/// 将四元数插入输出流。
template <typename Real>
inline std::ostream& operator<<(std::ostream& out, const MotionQuaternion<Real>& q) {
    out << q.e0() << "  " << q.e1() << "  " << q.e2() << "  " << q.e3();
    return out;
}

// =============================================================================
// MotionQuaternion<Real> 方法的实现
// =============================================================================

// -----------------------------------------------------------------------------
// 构造函数

template <class Real>
inline MotionQuaternion<Real>::MotionQuaternion() {
    m_data[0] = 0;
    m_data[1] = 0;
    m_data[2] = 0;
    m_data[3] = 0;
}

template <class Real>
inline MotionQuaternion<Real>::MotionQuaternion(Real e0, Real e1, Real e2, Real e3) {
    m_data[0] = e0;
    m_data[1] = e1;
    m_data[2] = e2;
    m_data[3] = e3;
}

template <class Real>
inline MotionQuaternion<Real>::MotionQuaternion(Real s, const MotionVector<Real>& v) {
    m_data[0] = s;
    m_data[1] = v.x();
    m_data[2] = v.y();
    m_data[3] = v.z();
}

template <class Real>
inline MotionQuaternion<Real>::MotionQuaternion(const MotionQuaternion<Real>& other) {
    m_data[0] = other.m_data[0];
    m_data[1] = other.m_data[1];
    m_data[2] = other.m_data[2];
    m_data[3] = other.m_data[3];
}

template <class Real>
template <class RealB>
inline MotionQuaternion<Real>::MotionQuaternion(const MotionQuaternion<RealB>& other) {
    m_data[0] = static_cast<Real>(other.m_data[0]);
    m_data[1] = static_cast<Real>(other.m_data[1]);
    m_data[2] = static_cast<Real>(other.m_data[2]);
    m_data[3] = static_cast<Real>(other.m_data[3]);
}

// -----------------------------------------------------------------------------
// 下标运算符

template <class Real>
inline Real& MotionQuaternion<Real>::operator[](unsigned index) {
    assert(index < 4);
    return m_data[index];
}

template <class Real>
inline const Real& MotionQuaternion<Real>::operator[](unsigned index) const {
    assert(index < 4);
    return m_data[index];
}

// -----------------------------------------------------------------------------
// 赋值

template <class Real>
inline MotionQuaternion<Real>& MotionQuaternion<Real>::operator=(const MotionQuaternion<Real>& other) {
    if (&other == this)
        return *this;
    m_data[0] = other.m_data[0];
    m_data[1] = other.m_data[1];
    m_data[2] = other.m_data[2];
    m_data[3] = other.m_data[3];
    return *this;
}

// -----------------------------------------------------------------------------
// 符号运算符

template <class Real>
inline MotionQuaternion<Real> MotionQuaternion<Real>::operator+() const {
    return *this;
}

template <class Real>
inline MotionQuaternion<Real> MotionQuaternion<Real>::operator-() const {
    return MotionQuaternion<Real>(-m_data[0], -m_data[1], -m_data[2], -m_data[3]);
}

// -----------------------------------------------------------------------------
// 算术与四元数运算

template <class Real>
inline MotionQuaternion<Real> MotionQuaternion<Real>::operator!() const {
    return MotionQuaternion<Real>(m_data[0], -m_data[1], -m_data[2], -m_data[3]);
}

template <class Real>
inline MotionQuaternion<Real> MotionQuaternion<Real>::operator+(const MotionQuaternion<Real>& other) const {
    return MotionQuaternion<Real>(m_data[0] + other.m_data[0], m_data[1] + other.m_data[1], m_data[2] + other.m_data[2],
                              m_data[3] + other.m_data[3]);
}

template <class Real>
inline MotionQuaternion<Real>& MotionQuaternion<Real>::operator+=(const MotionQuaternion<Real>& other) {
    m_data[0] += other.m_data[0];
    m_data[1] += other.m_data[1];
    m_data[2] += other.m_data[2];
    m_data[3] += other.m_data[3];
    return *this;
}

template <class Real>
inline MotionQuaternion<Real> MotionQuaternion<Real>::operator-(const MotionQuaternion<Real>& other) const {
    return MotionQuaternion<Real>(m_data[0] - other.m_data[0], m_data[1] - other.m_data[1], m_data[2] - other.m_data[2],
                              m_data[3] - other.m_data[3]);
}

template <class Real>
inline MotionQuaternion<Real>& MotionQuaternion<Real>::operator-=(const MotionQuaternion<Real>& other) {
    m_data[0] -= other.m_data[0];
    m_data[1] -= other.m_data[1];
    m_data[2] -= other.m_data[2];
    m_data[3] -= other.m_data[3];
    return *this;
}

template <class Real>
inline MotionQuaternion<Real> MotionQuaternion<Real>::operator*(const MotionQuaternion<Real>& other) const {
    MotionQuaternion<Real> q;
    q.Cross(*this, other);
    return q;
}

template <class Real>
inline MotionQuaternion<Real>& MotionQuaternion<Real>::operator*=(const MotionQuaternion<Real>& other) {
    this->Cross(*this, other);
    return *this;
}

template <class Real>
inline MotionQuaternion<Real> MotionQuaternion<Real>::operator>>(const MotionQuaternion<Real>& other) const {
    MotionQuaternion<Real> q;
    q.Cross(other, *this);
    return q;
}

template <class Real>
inline MotionQuaternion<Real>& MotionQuaternion<Real>::operator>>=(const MotionQuaternion<Real>& other) {
    this->Cross(other, *this);
    return *this;
}

template <class Real>
inline MotionQuaternion<Real> MotionQuaternion<Real>::operator*(Real s) const {
    return MotionQuaternion<Real>(m_data[0] * s, m_data[1] * s, m_data[2] * s, m_data[3] * s);
}

template <class Real>
inline MotionQuaternion<Real>& MotionQuaternion<Real>::operator*=(Real s) {
    m_data[0] *= s;
    m_data[1] *= s;
    m_data[2] *= s;
    m_data[3] *= s;
    return *this;
}

template <class Real>
inline MotionQuaternion<Real> MotionQuaternion<Real>::operator/(const MotionQuaternion<Real>& other) const {
    return MotionQuaternion<Real>(m_data[0] / other.m_data[0], m_data[1] / other.m_data[1], m_data[2] / other.m_data[2],
                              m_data[3] / other.m_data[3]);
}

template <class Real>
inline MotionQuaternion<Real>& MotionQuaternion<Real>::operator/=(const MotionQuaternion<Real>& other) {
    m_data[0] /= other.m_data[0];
    m_data[1] /= other.m_data[1];
    m_data[2] /= other.m_data[2];
    m_data[3] /= other.m_data[3];
    return *this;
}

template <class Real>
inline MotionQuaternion<Real> MotionQuaternion<Real>::operator/(Real s) const {
    Real oos = 1 / s;
    return MotionQuaternion<Real>(m_data[0] * oos, m_data[1] * oos, m_data[2] * oos, m_data[3] * oos);
}

template <class Real>
inline MotionQuaternion<Real>& MotionQuaternion<Real>::operator/=(Real s) {
    Real oos = 1 / s;
    m_data[0] *= oos;
    m_data[1] *= oos;
    m_data[2] *= oos;
    m_data[3] *= oos;
    return *this;
}

template <class Real>
inline MotionQuaternion<Real> MotionQuaternion<Real>::operator%(const MotionQuaternion<Real>& other) const {
    MotionQuaternion<Real> q;
    q.Cross(*this, other);
    return q;
}

template <class Real>
inline MotionQuaternion<Real>& MotionQuaternion<Real>::operator%=(const MotionQuaternion<Real>& other) {
    this->Cross(*this, other);
    return *this;
}

template <class Real>
inline Real MotionQuaternion<Real>::operator^(const MotionQuaternion<Real>& other) const {
    return this->Dot(other);
}

// -----------------------------------------------------------------------------
// 比较运算

template <class Real>
inline bool MotionQuaternion<Real>::operator<=(const MotionQuaternion<Real>& other) const {
    return m_data[0] <= other.m_data[0] && m_data[1] <= other.m_data[1] && m_data[2] <= other.m_data[2] &&
           m_data[3] <= other.m_data[3];
}

template <class Real>
inline bool MotionQuaternion<Real>::operator>=(const MotionQuaternion<Real>& other) const {
    return m_data[0] >= other.m_data[0] && m_data[1] >= other.m_data[1] && m_data[2] >= other.m_data[2] &&
           m_data[3] >= other.m_data[3];
}

template <class Real>
inline bool MotionQuaternion<Real>::operator<(const MotionQuaternion<Real>& other) const {
    return m_data[0] < other.m_data[0] && m_data[1] < other.m_data[1] && m_data[2] < other.m_data[2] &&
           m_data[3] < other.m_data[3];
}

template <class Real>
inline bool MotionQuaternion<Real>::operator>(const MotionQuaternion<Real>& other) const {
    return m_data[0] > other.m_data[0] && m_data[1] > other.m_data[1] && m_data[2] > other.m_data[2] &&
           m_data[3] > other.m_data[3];
}

template <class Real>
inline bool MotionQuaternion<Real>::operator==(const MotionQuaternion<Real>& other) const {
    return other.m_data[0] == m_data[0] && other.m_data[1] == m_data[1] && other.m_data[2] == m_data[2] &&
           other.m_data[3] == m_data[3];
}

template <class Real>
inline bool MotionQuaternion<Real>::operator!=(const MotionQuaternion<Real>& other) const {
    return !(*this == other);
}

// -----------------------------------------------------------------------------
// 函数

template <class Real>
inline void MotionQuaternion<Real>::Set(Real e0, Real e1, Real e2, Real e3) {
    m_data[0] = e0;
    m_data[1] = e1;
    m_data[2] = e2;
    m_data[3] = e3;
}

template <class Real>
inline void MotionQuaternion<Real>::Set(const MotionQuaternion<Real>& q) {
    m_data[0] = q.m_data[0];
    m_data[1] = q.m_data[1];
    m_data[2] = q.m_data[2];
    m_data[3] = q.m_data[3];
}

template <class Real>
inline void MotionQuaternion<Real>::Set(Real s) {
    m_data[0] = s;
    m_data[1] = s;
    m_data[2] = s;
    m_data[3] = s;
}

template <class Real>
inline void MotionQuaternion<Real>::SetNull() {
    m_data[0] = 0;
    m_data[1] = 0;
    m_data[2] = 0;
    m_data[3] = 0;
}

template <class Real>
inline void MotionQuaternion<Real>::SetUnit() {
    m_data[0] = 1;
    m_data[1] = 0;
    m_data[2] = 0;
    m_data[3] = 0;
}

template <class Real>
inline void MotionQuaternion<Real>::SetScalar(Real s) {
    m_data[0] = s;
}

template <class Real>
inline void MotionQuaternion<Real>::SetVector(const MotionVector<Real>& v) {
    m_data[1] = v.x();
    m_data[2] = v.y();
    m_data[3] = v.z();
}

template <class Real>
inline bool MotionQuaternion<Real>::Equals(const MotionQuaternion<Real>& other) const {
    return (other.m_data[0] == m_data[0]) && (other.m_data[1] == m_data[1]) && (other.m_data[2] == m_data[2]) &&
           (other.m_data[3] == m_data[3]);
}

template <class Real>
inline bool MotionQuaternion<Real>::Equals(const MotionQuaternion<Real>& other, Real tol) const {
    return (std::abs(other.m_data[0] - m_data[0]) < tol) && (std::abs(other.m_data[1] - m_data[1]) < tol) &&
           (std::abs(other.m_data[2] - m_data[2]) < tol) && (std::abs(other.m_data[3] - m_data[3]) < tol);
}

template <class Real>
inline MotionVector<Real> MotionQuaternion<Real>::GetVector() const {
    return MotionVector<Real>(m_data[1], m_data[2], m_data[3]);
}

template <class Real>
inline MotionVector<Real> MotionQuaternion<Real>::GetXaxis() const {
    return MotionVector<Real>((m_data[0] * m_data[0] + m_data[1] * m_data[1]) * 2 - 1,
                          (m_data[1] * m_data[2] + m_data[0] * m_data[3]) * 2,
                          (m_data[1] * m_data[3] - m_data[0] * m_data[2]) * 2);
}

template <class Real>
inline MotionVector<Real> MotionQuaternion<Real>::GetYaxis() const {
    return MotionVector<Real>((m_data[1] * m_data[2] - m_data[0] * m_data[3]) * 2,
                          (m_data[0] * m_data[0] + m_data[2] * m_data[2]) * 2 - 1,
                          (m_data[2] * m_data[3] + m_data[0] * m_data[1]) * 2);
}

template <class Real>
inline MotionVector<Real> MotionQuaternion<Real>::GetZaxis() const {
    return MotionVector<Real>((m_data[1] * m_data[3] + m_data[0] * m_data[2]) * 2,
                          (m_data[2] * m_data[3] - m_data[0] * m_data[1]) * 2,
                          (m_data[0] * m_data[0] + m_data[3] * m_data[3]) * 2 - 1);
}

template <class Real>
inline Real MotionQuaternion<Real>::Length() const {
    return sqrt(Length2());
}

template <class Real>
inline Real MotionQuaternion<Real>::Length2() const {
    return this->Dot(*this);
}

template <class Real>
inline Real MotionQuaternion<Real>::LengthInf() const {
    Real e0e1 = std::max(std::abs(m_data[0]), std::abs(m_data[1]));
    Real e0e1e2 = std::max(e0e1, std::abs(m_data[2]));
    return std::max(e0e1e2, std::abs(m_data[3]));
}

template <class Real>
inline void MotionQuaternion<Real>::Add(const MotionQuaternion<Real>& A, const MotionQuaternion<Real>& B) {
    m_data[0] = A.m_data[0] + B.m_data[0];
    m_data[1] = A.m_data[1] + B.m_data[1];
    m_data[2] = A.m_data[2] + B.m_data[2];
    m_data[3] = A.m_data[3] + B.m_data[3];
}

template <class Real>
inline void MotionQuaternion<Real>::Sub(const MotionQuaternion<Real>& A, const MotionQuaternion<Real>& B) {
    m_data[0] = A.m_data[0] - B.m_data[0];
    m_data[1] = A.m_data[1] - B.m_data[1];
    m_data[2] = A.m_data[2] - B.m_data[2];
    m_data[3] = A.m_data[3] - B.m_data[3];
}

template <class Real>
inline void MotionQuaternion<Real>::Cross(const MotionQuaternion<Real>& qa, const MotionQuaternion<Real>& qb) {
    Real w = qa.m_data[0] * qb.m_data[0] - qa.m_data[1] * qb.m_data[1] - qa.m_data[2] * qb.m_data[2] -
             qa.m_data[3] * qb.m_data[3];
    Real x = qa.m_data[0] * qb.m_data[1] + qa.m_data[1] * qb.m_data[0] - qa.m_data[3] * qb.m_data[2] +
             qa.m_data[2] * qb.m_data[3];
    Real y = qa.m_data[0] * qb.m_data[2] + qa.m_data[2] * qb.m_data[0] + qa.m_data[3] * qb.m_data[1] -
             qa.m_data[1] * qb.m_data[3];
    Real z = qa.m_data[0] * qb.m_data[3] + qa.m_data[3] * qb.m_data[0] - qa.m_data[2] * qb.m_data[1] +
             qa.m_data[1] * qb.m_data[2];
    m_data[0] = w;
    m_data[1] = x;
    m_data[2] = y;
    m_data[3] = z;
}

template <class Real>
inline Real MotionQuaternion<Real>::Dot(const MotionQuaternion<Real>& B) const {
    return (m_data[0] * B.m_data[0]) + (m_data[1] * B.m_data[1]) + (m_data[2] * B.m_data[2]) +
           (m_data[3] * B.m_data[3]);
}

template <class Real>
inline void MotionQuaternion<Real>::Mul(const MotionQuaternion<Real>& A, Real s) {
    m_data[0] = A.m_data[0] * s;
    m_data[1] = A.m_data[1] * s;
    m_data[2] = A.m_data[2] * s;
    m_data[3] = A.m_data[3] * s;
}

template <class Real>
inline void MotionQuaternion<Real>::Scale(Real s) {
    m_data[0] *= s;
    m_data[1] *= s;
    m_data[2] *= s;
    m_data[3] *= s;
}

template <class Real>
inline bool MotionQuaternion<Real>::Normalize() {
    Real length = this->Length();
    if (length < std::numeric_limits<Real>::min()) {
        m_data[0] = 1;
        m_data[1] = 0;
        m_data[2] = 0;
        m_data[3] = 0;
        return false;
    }
    this->Scale(1 / length);
    return true;
}

template <class Real>
inline MotionQuaternion<Real> MotionQuaternion<Real>::GetNormalized() const {
    MotionQuaternion<Real> q(*this);
    q.Normalize();
    return q;
}

template <class Real>
inline void MotionQuaternion<Real>::Conjugate(const MotionQuaternion<Real>& A) {
    m_data[0] = +A.m_data[0];
    m_data[1] = -A.m_data[1];
    m_data[2] = -A.m_data[2];
    m_data[3] = -A.m_data[3];
}

template <class Real>
inline void MotionQuaternion<Real>::Conjugate() {
    Conjugate(*this);
}

template <class Real>
inline MotionQuaternion<Real> MotionQuaternion<Real>::GetConjugate() const {
    return MotionQuaternion<Real>(m_data[0], -m_data[1], -m_data[2], -m_data[3]);
}

template <class Real>
inline MotionQuaternion<Real> MotionQuaternion<Real>::GetInverse() const {
    MotionQuaternion<Real> invq = this->GetConjugate();
    invq.Scale(1 / this->Length2());
    return invq;
}

template <class Real>
inline MotionVector<Real> MotionQuaternion<Real>::Rotate(const MotionVector<Real>& A) const {
    Real e0e0 = m_data[0] * m_data[0];
    Real e1e1 = m_data[1] * m_data[1];
    Real e2e2 = m_data[2] * m_data[2];
    Real e3e3 = m_data[3] * m_data[3];
    Real e0e1 = m_data[0] * m_data[1];
    Real e0e2 = m_data[0] * m_data[2];
    Real e0e3 = m_data[0] * m_data[3];
    Real e1e2 = m_data[1] * m_data[2];
    Real e1e3 = m_data[1] * m_data[3];
    Real e2e3 = m_data[2] * m_data[3];
    return MotionVector<Real>(((e0e0 + e1e1) * 2 - 1) * A.x() + ((e1e2 - e0e3) * 2) * A.y() + ((e1e3 + e0e2) * 2) * A.z(),
                          ((e1e2 + e0e3) * 2) * A.x() + ((e0e0 + e2e2) * 2 - 1) * A.y() + ((e2e3 - e0e1) * 2) * A.z(),
                          ((e1e3 - e0e2) * 2) * A.x() + ((e2e3 + e0e1) * 2) * A.y() + ((e0e0 + e3e3) * 2 - 1) * A.z());
}

template <class Real>
inline MotionVector<Real> MotionQuaternion<Real>::RotateBack(const MotionVector<Real>& A) const {
    Real e0e0 = +m_data[0] * m_data[0];
    Real e1e1 = +m_data[1] * m_data[1];
    Real e2e2 = +m_data[2] * m_data[2];
    Real e3e3 = +m_data[3] * m_data[3];
    Real e0e1 = -m_data[0] * m_data[1];
    Real e0e2 = -m_data[0] * m_data[2];
    Real e0e3 = -m_data[0] * m_data[3];
    Real e1e2 = +m_data[1] * m_data[2];
    Real e1e3 = +m_data[1] * m_data[3];
    Real e2e3 = +m_data[2] * m_data[3];
    return MotionVector<Real>(((e0e0 + e1e1) * 2 - 1) * A.x() + ((e1e2 - e0e3) * 2) * A.y() + ((e1e3 + e0e2) * 2) * A.z(),
                          ((e1e2 + e0e3) * 2) * A.x() + ((e0e0 + e2e2) * 2 - 1) * A.y() + ((e2e3 - e0e1) * 2) * A.z(),
                          ((e1e3 - e0e2) * 2) * A.x() + ((e2e3 + e0e1) * 2) * A.y() + ((e0e0 + e3e3) * 2 - 1) * A.z());
}

template <class Real>
inline void MotionQuaternion<Real>::Q_from_Rotv(const MotionVector<Real>& angle_axis) {
    Real theta_squared = angle_axis.Length2();
    // 对于非零旋转：
    if (theta_squared > 1e-30) {
        Real theta = sqrt(theta_squared);
        Real half_theta = theta / 2;
        Real k = sin(half_theta) / theta;
        m_data[0] = cos(half_theta);
        m_data[1] = angle_axis.x() * k;
        m_data[2] = angle_axis.y() * k;
        m_data[3] = angle_axis.z() * k;
    } else {
        // 对于接近零的旋转：
        Real k(0.5);
        m_data[0] = Real(1.0);
        m_data[1] = angle_axis.x() * k;
        m_data[2] = angle_axis.y() * k;
        m_data[3] = angle_axis.z() * k;
    }
}

template <class Real>
inline MotionVector<Real> MotionQuaternion<Real>::Q_to_Rotv() {
    MotionVector<Real> angle_axis;
    Real sin_squared = m_data[1] * m_data[1] + m_data[2] * m_data[2] + m_data[3] * m_data[3];
    // 对于非零旋转
    if (sin_squared > 1e-30) {
        Real sin_theta = sqrt(sin_squared);
        Real k = 2 * atan2(sin_theta, m_data[0]) / sin_theta;
        angle_axis.x() = m_data[1] * k;
        angle_axis.y() = m_data[2] * k;
        angle_axis.z() = m_data[3] * k;
    } else {
        // 对于接近零的旋转
        Real k(2.0);
        angle_axis.x() = m_data[1] * k;
        angle_axis.y() = m_data[2] * k;
        angle_axis.z() = m_data[3] * k;
    }
    return angle_axis;
}

template <class Real>
inline void MotionQuaternion<Real>::Q_from_AngAxis(Real angle, const MotionVector<Real>& axis) {
    Real halfang = (angle / 2);
    Real sinhalf = sin(halfang);
    m_data[0] = cos(halfang);
    m_data[1] = axis.x() * sinhalf;
    m_data[2] = axis.y() * sinhalf;
    m_data[3] = axis.z() * sinhalf;
}

template <class Real>
inline void MotionQuaternion<Real>::Q_to_AngAxis(Real& a_angle, MotionVector<Real>& a_axis) const {
    Real sin_squared = m_data[1] * m_data[1] + m_data[2] * m_data[2] + m_data[3] * m_data[3];
    // 对于非零旋转
    if (sin_squared > 0) {
        Real sin_theta = sqrt(sin_squared);
        a_angle = 2 * atan2(sin_theta, m_data[0]);
        Real k = 1 / sin_theta;
        a_axis.x() = m_data[1] * k;
        a_axis.y() = m_data[2] * k;
        a_axis.z() = m_data[3] * k;
        a_axis.Normalize();
    } else {
        // 对于接近零的旋转
        a_angle = 0.0;
        a_axis.x() = 1;  // m_data[1] * 2.0;
        a_axis.y() = 0;  // m_data[2] * 2.0;
        a_axis.z() = 0;  // m_data[3] * 2.0;
    }
    // 确保角度始终在 [-PI...PI] 范围内
    auto PI = static_cast<Real>(MOTION_PI);
    if (a_angle > PI) {
        a_angle -= 2 * PI;
    } else if (a_angle < -PI) {
        a_angle += 2 * PI;
    }
}

template <class Real>
inline void MotionQuaternion<Real>::Q_from_NasaAngles(const MotionVector<Real>& ang) {
    Real c1 = cos(ang.z() / 2);
    Real s1 = sin(ang.z() / 2);
    Real c2 = cos(ang.x() / 2);
    Real s2 = sin(ang.x() / 2);
    Real c3 = cos(ang.y() / 2);
    Real s3 = sin(ang.y() / 2);

    Real c1c2 = c1 * c2;
    Real s1s2 = s1 * s2;

    m_data[0] = c1c2 * c3 + s1s2 * s3;
    m_data[1] = c1c2 * s3 - s1s2 * c3;
    m_data[2] = c1 * s2 * c3 + s1 * c2 * s3;
    m_data[3] = s1 * c2 * c3 - c1 * s2 * s3;
}

template <class Real>
inline MotionVector<Real> MotionQuaternion<Real>::Q_to_NasaAngles() {
    MotionVector<Real> nasa;
    Real sqw = m_data[0] * m_data[0];
    Real sqx = m_data[1] * m_data[1];
    Real sqy = m_data[2] * m_data[2];
    Real sqz = m_data[3] * m_data[3];
    // heading（航向）
    nasa.z() = atan2(2 * (m_data[1] * m_data[2] + m_data[3] * m_data[0]), (sqx - sqy - sqz + sqw));
    // bank（倾斜）
    nasa.y() = atan2(2 * (m_data[2] * m_data[3] + m_data[1] * m_data[0]), (-sqx - sqy + sqz + sqw));
    // attitude（姿态）
    nasa.x() = asin(-2 * (m_data[1] * m_data[3] - m_data[2] * m_data[0]));
    return nasa;
}

template <class Real>
inline void MotionQuaternion<Real>::Q_from_Euler123(const MotionVector<Real>& ang) {
    // 角度 {phi;theta;psi} 即 {roll;pitch;yaw}（滚转;俯仰;偏航）
    Real t0 = cos(ang.z() * Real(0.5));
    Real t1 = sin(ang.z() * Real(0.5));
    Real t2 = cos(ang.x() * Real(0.5));
    Real t3 = sin(ang.x() * Real(0.5));
    Real t4 = cos(ang.y() * Real(0.5));
    Real t5 = sin(ang.y() * Real(0.5));

    m_data[0] = t0 * t2 * t4 + t1 * t3 * t5;
    m_data[1] = t0 * t3 * t4 - t1 * t2 * t5;
    m_data[2] = t0 * t2 * t5 + t1 * t3 * t4;
    m_data[3] = t1 * t2 * t4 - t0 * t3 * t5;
}

template <class Real>
inline MotionVector<Real> MotionQuaternion<Real>::Q_to_Euler123() {
    // 角度 {phi;theta;psi} 即 {roll;pitch;yaw}（滚转;俯仰;偏航）旋转 XYZ
    MotionVector<Real> euler;
    Real sq0 = m_data[0] * m_data[0];
    Real sq1 = m_data[1] * m_data[1];
    Real sq2 = m_data[2] * m_data[2];
    Real sq3 = m_data[3] * m_data[3];
    // roll（滚转）
    euler.x() = atan2(2 * (m_data[2] * m_data[3] + m_data[0] * m_data[1]), sq3 - sq2 - sq1 + sq0);
    // pitch（俯仰）
    euler.y() = -asin(2 * (m_data[1] * m_data[3] - m_data[0] * m_data[2]));
    // yaw（偏航）
    euler.z() = atan2(2 * (m_data[1] * m_data[2] + m_data[3] * m_data[0]), sq1 + sq0 - sq3 - sq2);
    return euler;
}

template <class Real>
inline void MotionQuaternion<Real>::Qdt_from_Wabs(const MotionVector<Real>& w, const MotionQuaternion<Real>& q) {
    MotionQuaternion<Real> qwo(0, w);
    this->Cross(qwo, q);
    this->Scale((Real)0.5);  // {q_dt} = 1/2 {0,w}*{q}
}

template <class Real>
inline void MotionQuaternion<Real>::Qdt_from_Wrel(const MotionVector<Real>& w, const MotionQuaternion<Real>& q) {
    MotionQuaternion<Real> qwl(0, w);
    this->Cross(q, qwl);
    this->Scale((Real)0.5);  // {q_dt} = 1/2 {q}*{0,w_rel}
}

template <class Real>
inline void MotionQuaternion<Real>::Qdt_to_Wabs(MotionVector<Real>& w, const MotionQuaternion<Real>& q) {
    MotionQuaternion<Real> qwo;
    qwo.Cross(*this, q.GetConjugate());
    w = qwo.GetVector();
    w.Scale(2);
}

template <class Real>
inline void MotionQuaternion<Real>::Qdt_to_Wrel(MotionVector<Real>& w, const MotionQuaternion<Real>& q) {
    MotionQuaternion<Real> qwl;
    qwl.Cross(q.GetConjugate(), *this);
    w = qwl.GetVector();
    w.Scale(2);
}

template <class Real>
inline void MotionQuaternion<Real>::Qdtdt_from_Aabs(const MotionVector<Real>& a,
                                                const MotionQuaternion<Real>& q,
                                                const MotionQuaternion<Real>& q_dt) {
    MotionQuaternion<Real> qao(0, a);
    MotionQuaternion<Real> qwo;
    MotionQuaternion<Real> qtmpa;
    MotionQuaternion<Real> qtmpb;
    qwo.Cross(q_dt, q.GetConjugate());
    qtmpb.Cross(qwo, q_dt);
    qtmpa.Cross(qao, q);
    qtmpa.Scale((Real)0.5);
    this->Add(qtmpa, qtmpb);
}

template <class Real>
inline void MotionQuaternion<Real>::Qdtdt_from_Arel(const MotionVector<Real>& a,
                                                const MotionQuaternion<Real>& q,
                                                const MotionQuaternion<Real>& q_dt) {
    MotionQuaternion<Real> qal(0, a);
    MotionQuaternion<Real> qwl;
    MotionQuaternion<Real> qtmpa;
    MotionQuaternion<Real> qtmpb;
    qwl.Cross(q.GetConjugate(), q_dt);
    qtmpb.Cross(q_dt, qwl);
    qtmpa.Cross(q, qal);
    qtmpa.Scale((Real)0.5);
    this->Add(qtmpa, qtmpb);
}

template <class Real>
inline void MotionQuaternion<Real>::Qdt_from_AngAxis(const MotionQuaternion<Real>& q,
                                                 Real angle_dt,
                                                 const MotionVector<Real>& axis) {
    this->Qdt_from_Wabs(angle_dt * axis, q);
}

template <class Real>
inline void MotionQuaternion<Real>::Qdtdt_from_AngAxis(const MotionQuaternion<Real>& q,
                                                   const MotionQuaternion<Real>& q_dt,
                                                   Real angle_dtdt,
                                                   const MotionVector<Real>& axis) {
    this->Qdtdt_from_Aabs(angle_dtdt * axis, q, q_dt);
}

template <class Real>
inline void MotionQuaternion<Real>::ImmQ_complete(const MotionVector<Real>& qimm) {
    SetVector(qimm);
    m_data[0] = sqrt(1 - m_data[1] * m_data[1] - m_data[2] * m_data[2] - m_data[3] * m_data[3]);
}

template <class Real>
inline void MotionQuaternion<Real>::ImmQ_dt_complete(const MotionQuaternion<Real>& q, const MotionVector<Real>& qimm_dt) {
    SetVector(qimm_dt);
    m_data[0] = (-q.m_data[1] * m_data[1] - q.m_data[2] * m_data[2] - q.m_data[3] * m_data[3]) / q.m_data[0];
}

template <class Real>
inline void MotionQuaternion<Real>::ImmQ_dtdt_complete(const MotionQuaternion<Real>& q,
                                                   const MotionQuaternion<Real>& qdt,
                                                   const MotionVector<Real>& qimm_dtdt) {
    SetVector(qimm_dtdt);
    m_data[0] =
        (-q.m_data[1] * m_data[1] - q.m_data[2] * m_data[2] - q.m_data[3] * m_data[3] - qdt.m_data[0] * qdt.m_data[0] -
         qdt.m_data[1] * qdt.m_data[1] - qdt.m_data[2] * qdt.m_data[2] - qdt.m_data[3] * qdt.m_data[3]) /
        q.m_data[0];
}

// -----------------------------------------------------------------------------
// 流操作

template <class Real>
inline void MotionQuaternion<Real>::ArchiveOUT(MotionArchiveOut& marchive) {
    // 版本号
    marchive.VersionWrite<MotionQuaternion<double>>();  // 必须使用特化模板（任意）
    // 流输出所有成员 m_data
    marchive << MOTION_NVP(m_data[0], "e0");
    marchive << MOTION_NVP(m_data[1], "e1");
    marchive << MOTION_NVP(m_data[2], "e2");
    marchive << MOTION_NVP(m_data[3], "e3");
}

template <class Real>
inline void MotionQuaternion<Real>::ArchiveIN(MotionArchiveIn& marchive) {
    // 版本号
    /*int version =*/ marchive.VersionRead<MotionQuaternion<double>>();  // 必须使用特化模板（任意）
    // 流输入所有成员 m_data
    marchive >> MOTION_NVP(m_data[0], "e0");
    marchive >> MOTION_NVP(m_data[1], "e1");
    marchive >> MOTION_NVP(m_data[2], "e2");
    marchive >> MOTION_NVP(m_data[3], "e3");
}

}  // end namespace motion

#endif
