#ifndef MOTION_COORDSYS_H
#define MOTION_COORDSYS_H

#include "motion/core/Quaternion.h"
#include "motion/core/Vector.h"

namespace motion {

///
/// COORDSYS（坐标系）:
///
///  此类包含平移变量（轴的原点）和旋转变量
/// （即表示特殊正交变换矩阵的单位四元数）。
///   提供点坐标变换的基本功能。然而，对于更高级的功能，
/// 使用更重的 MotionFrame() 或 MotionFrameMoving() 类可能更合适。
///  坐标系对象有两种形式：模板形式 "MotionCoordsys<type>"，
/// 或"快捷"形式 "Coordsys"，后者假设四个标量的类型为双精度，
/// 因此输入速度更快。
///
/// 更多信息请参见 @ref coordinate_transformations 手册页。

template <class Real = double>
class MotionCoordsys {
  public:
    MotionVector<Real> pos;
    MotionQuaternion<Real> rot;

  public:
    // 默认构造函数（恒等坐标系）
    MotionCoordsys() : pos(MotionVector<Real>(0, 0, 0)), rot(MotionQuaternion<Real>(1, 0, 0, 0)){};

    // 从位置和旋转（四元数形式）构造
    explicit MotionCoordsys(const MotionVector<Real>& mv, const MotionQuaternion<Real>& mq = MotionQuaternion<Real>(1, 0, 0, 0))
        : pos(mv), rot(mq){};

    // 从位置 mv 和绕单位向量 mu 旋转角度 alpha 构造
    explicit MotionCoordsys(const MotionVector<Real>& mv, const Real alpha, const MotionVector<Real>& mu) : pos(mv) {
        rot.Q_from_AngAxis(alpha, mu);
    };

    /// 拷贝构造函数
    MotionCoordsys(const MotionCoordsys<Real>& other) : pos(other.pos), rot(other.rot){};

    // EIGEN 互操作

    /// 从 Eigen 向量表达式构造坐标系。
    template <typename Derived>
    MotionCoordsys(const Eigen::MatrixBase<Derived>& vec,
               typename std::enable_if<(Derived::MaxRowsAtCompileTime == 1 || Derived::MaxColsAtCompileTime == 1),
                                       Derived>::type* = 0) {
        pos.x() = vec(0);
        pos.y() = vec(1);
        pos.z() = vec(2);
        rot.e0() = vec(3);
        rot.e1() = vec(4);
        rot.e2() = vec(5);
        rot.e3() = vec(6);
    }

    /// 将 Eigen 向量表达式赋值给此坐标系。
    template <typename Derived>
    MotionCoordsys& operator=(const Eigen::MatrixBase<Derived>& vec) {
        pos.x() = vec(0);
        pos.y() = vec(1);
        pos.z() = vec(2);
        rot.e0() = vec(3);
        rot.e1() = vec(4);
        rot.e2() = vec(5);
        rot.e3() = vec(6);
        return *this;
    }

    // 运算符重载

    /// 赋值运算符：从另一坐标系复制
    MotionCoordsys<Real>& operator=(const MotionCoordsys<Real>& other) {
        if (&other == this)
            return *this;
        pos = other.pos;
        rot = other.rot;
        return *this;
    }

    bool operator<=(const MotionCoordsys<Real>& other) const { return rot <= other.rot && pos <= other.pos; };
    bool operator>=(const MotionCoordsys<Real>& other) const { return rot >= other.rot && pos >= other.pos; };

    bool operator==(const MotionCoordsys<Real>& other) const { return rot == other.rot && pos == other.pos; }
    bool operator!=(const MotionCoordsys<Real>& other) const { return rot != other.rot || pos != other.pos; }

    /// '>>' 运算符变换一个坐标系，因此可以用此语法表示变换：
    ///  new_frame = old_frame >> tr_frame;
    /// 对于变换序列，即坐标系的链式连接，你也可以这样写（就像
    /// Denavitt-Hartenberg 矩阵乘法序列一样，但顺序_相反_……）
    ///  new_frame = old_frame >> frame3to2 >> frame2to1 >> frame1to0;
    /// 此操作不可交换。
    MotionCoordsys<Real> operator>>(const MotionCoordsys<Real>& Fb) const { return Fb.TransformLocalToParent(*this); }

    /// '>>' 运算符变换一个向量，因此可以用此语法表示变换：
    ///  new_v = old_v >> tr_frame;
    /// 对于变换序列，即坐标系的链式连接，你也可以这样写（就像
    /// Denavitt-Hartenberg 矩阵乘法序列一样，
    /// 但顺序相反……）
    ///  new_v = old_v >> frame3to2 >> frame2to1 >> frame1to0;
    /// 此操作不可交换。
    // friend MotionVector<Real> operator >> (const MotionVector<Real>& V, const MotionCoordsys<Real>& mcsys)
    //	{
    //		return mcsys.TransformLocalToParent(V);
    //	}

    /// '*' 运算符变换一个坐标系，因此可以用此语法表示变换：
    ///  new_frame = tr_frame * old_frame;
    /// 对于变换序列，即坐标系的链式连接，你也可以这样写（就像
    /// Denavitt-Hartenberg 矩阵乘法序列一样！）
    ///  new_frame = frame1to0 * frame2to1 * frame3to2 * old_frame;
    /// 此操作不可交换。
    ///  注意：由于 C++ 运算符从左到右执行，在
    /// 像 w=A*B*C*v 这样的多重变换情况下，>> 运算符
    /// 执行更快，如  w=v>>C>>B>>A;
    MotionCoordsys<Real> operator*(const MotionCoordsys<Real>& Fb) const { return this->TransformLocalToParent(Fb); }

    /// '*' 运算符变换一个向量，因此可以用此语法表示变换：
    ///  new_v = tr_frame * old_v;
    /// 对于变换序列，即坐标系的链式连接，你也可以这样写（就像
    /// Denavitt-Hartenberg 矩阵乘法序列一样！）
    ///  new_v = frame1to0 * frame2to1 * frame3to2 * old_v;
    /// 此操作不可交换。
    ///  注意：由于 C++ 运算符从左到右执行，在
    /// 像 w=A*B*C*v 这样的多重变换情况下，>> 运算符
    /// 执行更快，如  w=v>>C>>B>>A;
    // MotionVector<Real> operator * (const MotionVector<Real>& V) const
    //	{
    //			return this->TransformLocalToParent(V);
    //	}

    /// '/' 运算符类似于 '*' 运算符（参见），但对 A 使用逆变换，在 A/b 中。
    /// （其中 A 为 MotionFrame，b 为 MotionVector）
    /// 即：c=A*b ; b=A/c;
    MotionVector<Real> operator/(const MotionVector<Real>& V) const { return TransformParentToLocal(V); }

    /// 对当前坐标系进行左乘变换，
    /// 例如：A>>=T 表示  A'=T*A ; 或 A'=A >> T
    MotionCoordsys<Real>& operator>>=(const MotionCoordsys<Real>& T) {
        ConcatenatePreTransformation(T);
        return *this;
    }

    /// 对当前坐标系进行右乘变换，
    /// 例如：A*=T 表示  A'=A*T ; 或 A'=T >> A
    MotionCoordsys<Real>& operator*=(const MotionCoordsys<Real>& T) {
        ConcatenatePostTransformation(T);
        return *this;
    }

    // 混合类型运算符：

    /// 用向量 D 对当前坐标系进行左乘变换，使其"移动"位移 D：
    MotionCoordsys<Real>& operator>>=(const MotionVector<Real>& D) {
        this->pos += D;
        return *this;
    }
    /// 用四元数 R 对当前坐标系进行左乘变换，使其"旋转" R：
    MotionCoordsys<Real>& operator>>=(const MotionQuaternion<Real>& R) {
        this->pos = R.Rotate(this->pos);
        this->rot = R * this->rot;
        return *this;
    }

    //
    // 函数
    //

    /// 强制 z=0，且仅绕 z 轴旋转。但不对四元数进行归一化。
    void Force2D() {
        pos.z() = 0;
        rot.e1() = 0;
        rot.e2() = 0;
    }

    /// 如果坐标系与另一坐标系相同则返回 true
    bool Equals(const MotionCoordsys<Real>& other) const { return rot.Equals(other.rot) && pos.Equals(other.pos); }

    /// 如果坐标系在容差 'tol' 范围内等于另一坐标系则返回 true
    bool Equals(const MotionCoordsys<Real>& other, Real tol) const {
        return rot.Equals(other.rot, tol) && pos.Equals(other.pos, tol);
    }

    /// 设置为无平移和无旋转
    void SetIdentity() {
        pos = MotionVector<Real>(0, 0, 0);
        rot = MotionQuaternion<Real>(1, 0, 0, 0);
    }

    // 变换坐标系自身的函数

    /// 应用由另一个 MotionCoordsys T 表示的变换（旋转和平移）。
    /// 等效于用另一个坐标系 T 左乘当前坐标系：this'= T * this; 或 this' = this >> T
    void ConcatenatePreTransformation(const MotionCoordsys<Real>& T) {
        this->pos = T.TransformLocalToParent(this->pos);
        this->rot = T.rot * this->rot;
    }

    /// 应用由另一个 MotionCoordsys T 在局部坐标中表示的变换（旋转和平移）。
    /// 等效于用另一个坐标系 T 右乘当前坐标系：this'= this * T; 或 this'= T >> this
    void ConcatenatePostTransformation(const MotionCoordsys<Real>& T) {
        this->pos = this->TransformLocalToParent(T.pos);
        this->rot = this->rot * T.rot;
    }

    // 坐标变换函数

    /// 此函数将点从局部坐标系变换到父坐标系。
    /// 局部相对于父坐标系的位置由此坐标系给出，即 'origin' 平移和 'alignment' 四元数。
    /// \\return 父坐标系中的点，如 parent=origin +q*[0,(local)]*q'
    MotionVector<Real> TransformLocalToParent(const MotionVector<Real>& local) const { return pos + rot.Rotate(local); }

    MotionVector<Real> TransformPointLocalToParent(const MotionVector<Real>& local) const { return pos + rot.Rotate(local); }

    /// 此函数将点从父坐标系变换到局部坐标系，
    /// 其相对位置由此坐标系给出，即 'origin' 平移和 'alignment' 四元数。
    /// \\return 局部坐标系中的点，如 local=q'*[0,(parent-origin)]*q
    MotionVector<Real> TransformParentToLocal(const MotionVector<Real>& parent) const { return rot.RotateBack(parent - pos); }

    MotionVector<Real> TransformPointParentToLocal(const MotionVector<Real>& parent) const {
        return rot.RotateBack(parent - pos);
    }

    /// 此函数将方向从 'this' 局部坐标系变换到父坐标系。
    MotionVector<Real> TransformDirectionLocalToParent(const MotionVector<Real>& local) const { return rot.Rotate(local); }

    /// 此函数将方向从父坐标系变换到 'this' 局部坐标系。
    MotionVector<Real> TransformDirectionParentToLocal(const MotionVector<Real>& parent) const {
        return rot.RotateBack(parent);
    }

    /// 此函数将 'this' 坐标系中给出的坐标系变换到父坐标系
    MotionCoordsys<Real> TransformLocalToParent(const MotionCoordsys<Real>& local) const {
        return MotionCoordsys<Real>(TransformLocalToParent(local.pos), rot % local.rot);
    }

    /// 此函数将在父坐标系中给出的坐标系变换到 'this' 坐标系
    MotionCoordsys<Real> TransformParentToLocal(const MotionCoordsys<Real>& parent) const {
        return MotionCoordsys<Real>(TransformParentToLocal(parent.pos), rot.GetConjugate() % parent.rot);
    }

    //
    // 流操作
    //

    /// 允许将 transient 数据序列化到存档的方法。
    void ArchiveOUT(MotionArchiveOut& marchive) {
        // 建议：使用版本控制
        marchive.VersionWrite<MotionCoordsys<double>>();
        // 流输出所有成员数据
        marchive << MOTION_NVP(pos);
        marchive << MOTION_NVP(rot);
    }

    /// 允许从存档反序列化 transient 数据的方法。
    void ArchiveIN(MotionArchiveIn& marchive) {
        // 建议：使用版本控制
        /*int version =*/ marchive.VersionRead<MotionCoordsys<double>>();
        // 流输入所有成员数据
        marchive >> MOTION_NVP(pos);
        marchive >> MOTION_NVP(rot);
    }
};

MOTION_CLASS_VERSION(MotionCoordsys<double>, 0)

// -----------------------------------------------------------------------------

/// 将坐标系插入输出流。
template <typename Real>
inline std::ostream& operator<<(std::ostream& out, const MotionCoordsys<Real>& cs) {
    out << cs.pos.x() << "  " << cs.pos.y() << "  " << cs.pos.z() << "  ";
    out << cs.rot.e0() << "  " << cs.rot.e1() << "  " << cs.rot.e2() << "  " << cs.rot.e3();
    return out;
}

// -----------------------------------------------------------------------------

// 混合参数运算符

// 与 MotionVector 混合：

/// 变换'混合'类型的 '*' 运算符：
///  vector_C = frame_A * vector_B;
/// 其中 frame_A  是 MotionCoordsys
///       vector_B 是 MotionVector
/// 返回 MotionVector。
/// 效果类似将变换 frame_A 应用于 vector_B 得到 vector_C。
template <class Real>
MotionVector<Real> operator*(const MotionCoordsys<Real>& Fa, const MotionVector<Real>& Fb) {
    return Fa.TransformPointLocalToParent(Fb);
}

/// 变换'混合'类型的 '*' 运算符：
///  frame_C = vector_A * frame_B;
/// 其中 vector_A 是 MotionVector
///       frame_B  是 MotionCoordsys
/// 返回 MotionCoordsys。
/// 效果类似将平移 vector_A 应用于 frame_B 得到 frame_C。
template <class Real>
MotionCoordsys<Real> operator*(const MotionVector<Real>& Fa, const MotionCoordsys<Real>& Fb) {
    MotionCoordsys<Real> res(Fb);
    res.pos += Fa;
    return res;
}

/// 变换'混合'类型的 '>>' 运算符：
///  vector_C = vector_A >> frame_B;
/// 其中 vector_A 是 MotionVector
///       frame_B  是 MotionCoordsys
/// 返回 MotionVector。
/// 效果类似将变换 frame_B 应用于 frame_A 得到 frame_C。
template <class Real>
MotionVector<Real> operator>>(const MotionVector<Real>& Fa, const MotionCoordsys<Real>& Fb) {
    return Fb.TransformPointLocalToParent(Fa);
}

/// 变换'混合'类型的 '>>' 运算符：
///  frame_C = frame_A >> vector_B;
/// 其中 frame_A  是 MotionCoordsys
///       vector_B 是 MotionVector
/// 返回 MotionCoordsys。
/// 效果类似将平移 vector_B 应用于 frame_A 得到 frame_C。
template <class Real>
MotionCoordsys<Real> operator>>(const MotionCoordsys<Real>& Fa, const MotionVector<Real>& Fb) {
    MotionCoordsys<Real> res(Fa);
    res.pos += Fb;
    return res;
}

// 与 MotionQuaternion 混合：

/// 变换'混合'类型的 '*' 运算符：
///  quat_C = frame_A * quat_B;
/// 其中 frame_A  是 MotionCoordsys
///       quat_B   是 MotionQuaternion
/// 返回 MotionQuaternion。
/// 效果类似将变换 frame_A 应用于 quat_B 得到 quat_C。
template <class Real>
MotionQuaternion<Real> operator*(const MotionCoordsys<Real>& Fa, const MotionQuaternion<Real>& Fb) {
    return Fa.rot * Fb;
}

/// 变换'混合'类型的 '*' 运算符：
///  frame_C = quat_A * frame_B;
/// 其中 quat_A   是 MotionQuaternion
///       frame_B  是 MotionCoordsys
/// 返回 MotionCoordsys。
/// 效果类似将旋转 quat_A 应用于 frame_B 得到 frame_C。
template <class Real>
MotionCoordsys<Real> operator*(const MotionQuaternion<Real>& Fa, const MotionCoordsys<Real>& Fb) {
    MotionCoordsys<Real> res(Fa.Rotate(Fb.pos), Fa * Fb.rot);
    return res;
}

/// 变换'混合'类型的 '>>' 运算符：
///  quat_C = quat_A >> frame_B;
/// 其中 quat_A   是 MotionQuaternion
///       frame_B  是 MotionCoordsys
/// 返回 MotionQuaternion。
/// 效果类似将变换 frame_B 应用于 quat_A 得到 quat_C。
template <class Real>
MotionQuaternion<Real> operator>>(const MotionQuaternion<Real>& Fa, const MotionCoordsys<Real>& Fb) {
    return Fa >> Fb.rot;
}

/// 变换'混合'类型的 '>>' 运算符：
///  frame_C = frame_A >> quat_B;
/// 其中 frame_A 是 MotionCoordsys
///       frame_B 是 MotionQuaternion
/// 返回 MotionCoordsys。
/// 效果类似将旋转 quat_B 应用于 frame_A 得到 frame_C。
template <class Real>
MotionCoordsys<Real> operator>>(const MotionCoordsys<Real>& Fa, const MotionQuaternion<Real>& Fb) {
    MotionCoordsys<Real> res(Fb.Rotate(Fa.pos), Fa.rot >> Fb);
    return res;
}

/// 典型双精度坐标系的快捷方式，便于更快速地使用。
///  不必写    "MotionCoordsys<double> foo;"   你可以写
///  更简洁的版本   "Coordsys foo;"
///
typedef MotionCoordsys<double> Coordsys;

/// 典型单精度坐标系的快捷方式，便于更快速地使用。
///
typedef MotionCoordsys<float> CoordsysF;

//
// 静态坐标系运算
//

/// 强制三维坐标系位于 XY 平面上（注意：不对四元数归一化）
MotionApi Coordsys Force2Dcsys(const Coordsys& cs);

// 常量

MotionApi extern const MotionCoordsys<double> CSYSNULL;
MotionApi extern const MotionCoordsys<double> CSYSNORM;

}  // end namespace motion

#endif
