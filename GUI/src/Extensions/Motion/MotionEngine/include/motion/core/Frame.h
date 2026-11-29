#ifndef MOTION_FRAME_H
#define MOTION_FRAME_H

#include "motion/core/Coordsys.h"
#include "motion/core/Matrix.h"
#include "motion/core/Matrix33.h"
#include "motion/core/MatrixMBD.h"
#include "motion/core/Transform.h"

namespace motion {

/// 三维变换的表示。
/// 一个'参考系'坐标系具有相对于'父'坐标系（通常是绝对（世界）坐标）的平移和旋转。
/// 与简单的 MotionCoordsys 对象不同，MotionFrame 还存储并维护 3x3 旋转矩阵，
/// 这使得某些优化成为可能，尤其是当大量向量需要通过同一参考系进行变换时。
///
/// 参见 @ref coordinate_transformations 手册页。
template <class Real = double>
class MotionFrame {
  public:
    MotionCoordsys<Real> coord;             ///< 旋转和位置，向量+四元数形式
    MotionMatrix33<Real> Amatrix;           ///< 3x3 正交旋转矩阵
    MotionCoordsys<Real> coord_origin;      ///< 记录中心的初始坐标

    /// 默认构造函数，或从位置和旋转（四元数形式）构造
    explicit MotionFrame(const MotionVector<Real>& mv = MotionVector<Real>(0, 0, 0),
                     const MotionQuaternion<Real>& mq = MotionQuaternion<Real>(1, 0, 0, 0))
        : coord(mv, mq), coord_origin(mv, mq), Amatrix(mq) {}

    /// 从位置和旋转（3x3 矩阵形式）构造
    MotionFrame(const MotionVector<Real>& mv, const MotionMatrix33<Real>& ma) : coord(mv, ma.Get_A_quaternion()), Amatrix(ma) {}

    /// 从坐标系构造
    explicit MotionFrame(const MotionCoordsys<Real>& mc) : coord(mc), Amatrix(mc.rot) {}

    /// 从位置 mv 和绕单位向量 mu 旋转角度 alpha 构造
    MotionFrame(const MotionVector<Real>& mv, const Real alpha, const MotionVector<Real>& mu) : coord(mv, alpha, mu) {
        Amatrix.Set_A_quaternion(coord.rot);
    }

    /// 拷贝构造函数，从另一参考系构建
    MotionFrame(const MotionFrame<Real>& other) : coord(other.coord), Amatrix(other.Amatrix) {}

    virtual ~MotionFrame() {}

    //
    // 运算符重载
    //

    /// 赋值运算符：从另一参考系复制
    MotionFrame<Real>& operator=(const MotionFrame<Real>& other) {
        if (&other == this)
            return *this;
        coord = other.coord;
        Amatrix = other.Amatrix;
        return *this;
    }

    /// 如果参考系相同则返回 true。
    bool operator==(const MotionFrame<Real>& other) const { return Equals(other); }

    /// 如果参考系不同则返回 true。
    bool operator!=(const MotionFrame<Real>& other) const { return !Equals(other); }

    /// '>>' 运算符变换一个坐标系，因此可以用此语法表示变换：
    ///  new_frame = old_frame >> tr_frame;
    /// 对于变换序列，即坐标系的链式连接，你也可以这样写（就像
    /// Denavitt-Hartenberg 矩阵乘法序列一样，但顺序_相反_……）
    ///  new_frame = old_frame >> frame3to2 >> frame2to1 >> frame1to0;
    /// 此操作不可交换。
    MotionFrame<Real> operator>>(const MotionFrame<Real>& Fb) const {
        MotionFrame<Real> res;
        Fb.TransformLocalToParent(*this, res);
        return res;
    }

    /// '>>' 运算符变换一个向量，因此可以用此语法表示变换：
    ///  new_v = old_v >> tr_frame;
    /// 对于变换序列，即坐标系的链式连接，你也可以这样写（就像
    /// Denavitt-Hartenberg 矩阵乘法序列一样，
    /// 但顺序相反……）
    ///  new_v = old_v >> frame3to2 >> frame2to1 >> frame1to0;
    /// 此操作不可交换。
    //	friend MotionVector<Real> operator >> (const MotionVector<Real>& V, const MotionFrame<Real>& mframe)
    //		{
    //			return mframe.TransformLocalToParent(V);
    //		}

    /// '*' 运算符变换一个坐标系，因此可以用此语法表示变换：
    ///  new_frame = tr_frame * old_frame;
    /// 对于变换序列，即坐标系的链式连接，你也可以这样写（就像
    /// Denavitt-Hartenberg 矩阵乘法序列一样！）
    ///  new_frame = frame1to0 * frame2to1 * frame3to2 * old_frame;
    /// 此操作不可交换。
    ///  注意：由于 C++ 运算符从左到右执行，在
    /// 像 w=A*B*C*v 这样的多重变换情况下，>> 运算符
    /// 执行更快，如  w=v>>C>>B>>A;
    MotionFrame<Real> operator*(const MotionFrame<Real>& Fb) const {
        MotionFrame<Real> res;
        TransformLocalToParent(Fb, res);
        return res;
    }

    /// '*' 运算符变换一个向量，因此可以用此语法表示变换：
    ///  new_v = tr_frame * old_v;
    /// 对于变换序列，即坐标系的链式连接，你也可以这样写（就像
    /// Denavitt-Hartenberg 矩阵乘法序列一样！）
    ///  new_v = frame1to0 * frame2to1 * frame3to2 * old_v;
    /// 此操作不可交换。
    ///  注意：由于 C++ 运算符从左到右执行，在
    /// 像 w=A*B*C*v 这样的多重变换情况下，>> 运算符
    /// 执行更快，如  w=v>>C>>B>>A;
    MotionVector<Real> operator*(const MotionVector<Real>& V) const { return TransformLocalToParent(V); }

    /// '/' 运算符类似于 '*' 运算符（参见），但对 A 使用逆变换，在 A/b 中。
    /// （其中 A 为 MotionFrame，b 为 MotionVector）
    /// 即：c=A*b ; b=A/c;
    MotionVector<Real> operator/(const MotionVector<Real>& V) const { return TransformParentToLocal(V); }

    /// 对当前参考系进行左乘变换，
    /// 例如：A>>=T 表示  A'=T*A ; 或 A'=A >> T
    MotionFrame<Real>& operator>>=(const MotionFrame<Real>& T) {
        ConcatenatePreTransformation(T);
        return *this;
    }

    /// 对当前参考系进行左乘变换，
    /// 例如：A%=T 表示  A'=T*A ; 或 A'=A >> T
    /// 注意：已废弃，请改用 >>=。
    MotionFrame<Real>& operator%=(const MotionFrame<Real>& T) {
        ConcatenatePreTransformation(T);
        return *this;
    }

    /// 对当前参考系进行右乘变换，
    /// 例如：A*=T 表示  A'=A*T ; 或 A'=T >> A
    MotionFrame<Real>& operator*=(const MotionFrame<Real>& T) {
        ConcatenatePostTransformation(T);
        return *this;
    }

    // 混合类型运算符：

    /// 用向量 D 对当前参考系进行左乘变换，使其"移动"位移 D：
    MotionFrame<Real>& operator>>=(const MotionVector<Real>& D) {
        this->coord.pos += D;
        return *this;
    }
    /// 用四元数 R 对当前参考系进行左乘变换，使其"旋转" R：
    MotionFrame<Real>& operator>>=(const MotionQuaternion<Real>& R) {
        this->SetCoord(R.Rotate(this->coord.pos), this->coord.rot >> R);
        return *this;
    }
    /// 用 MotionCoordsys F 对当前参考系进行左乘变换：
    MotionFrame<Real>& operator>>=(const MotionCoordsys<Real>& F) {
        this->SetCoord(this->coord >> F);
        return *this;
    }

    //
    // 函数
    //

    // 获取函数

    /// 以坐标系对象的形式返回当前旋转和平移，包含向量和四元数
    MotionCoordsys<Real>& GetCoord() { return coord; }
    const MotionCoordsys<Real>& GetCoord() const { return coord; }

    /// 以三维向量形式返回当前平移
    MotionVector<Real>& GetPos() { return coord.pos; }
    /// 获取记录中心的初始位置
    MotionVector<Real>& GetOriginPos() { return coord_origin.pos; }
    const MotionVector<Real>& GetPos() const { return coord.pos; }

    /// 以四元数形式返回当前旋转
    MotionQuaternion<Real>& GetRot() { return coord.rot; }
    const MotionQuaternion<Real>& GetRot() const { return coord.rot; }

    /// 以 3x3 矩阵形式返回当前旋转
    MotionMatrix33<Real>& GetA() { return Amatrix; }
    const MotionMatrix33<Real>& GetA() const { return Amatrix; }

    /// 获取有限旋转的轴，在父空间中表达
    MotionVector<Real> GetRotAxis() {
        MotionVector<Real> vtmp;
        Real angle;
        coord.rot.Q_to_AngAxis(angle, vtmp);
        return vtmp;
    }

    /// 获取绕有限旋转轴的角度
    Real GetRotAngle() {
        MotionVector<Real> vtmp;
        Real angle;
        coord.rot.Q_to_AngAxis(angle, vtmp);
        return angle;
    }

    // 设置函数

    /// 以单个 MotionCoordsys 的形式设置平移和旋转。
    /// 注意：四元数部分必须已经归一化！
    void SetCoord(const MotionCoordsys<Real>& mcoord) {
        coord = mcoord;
        Amatrix.Set_A_quaternion(mcoord.rot);
    }

    /// 设置平移和旋转。
    /// 注意：四元数部分必须已经归一化！
    void SetCoord(const MotionVector<Real>& mv, const MotionQuaternion<Real>& mq) {
        coord.pos = mv;
        coord.rot = mq;
        Amatrix.Set_A_quaternion(mq);
    }

    /// 以四元数形式设置旋转。
    /// 注意：四元数必须已经归一化！
    void SetRot(const MotionQuaternion<Real>& mrot) {
        coord.rot = mrot;
        Amatrix.Set_A_quaternion(mrot);
    }

    /// 以 3x3 矩阵形式设置旋转。
    /// 注意：旋转矩阵必须已经是正交的！
    void SetRot(const MotionMatrix33<Real>& mA) {
        coord.rot = mA.Get_A_quaternion();
        Amatrix = mA;
    }

    /// 设置平移
    void SetPos(const MotionVector<Real>& mpos) { coord.pos = mpos; }
    /// 设置记录中心的初始位置
    void SetOriginPos(const MotionVector<Real>& mpos) { coord_origin.pos = mpos; }

    // 变换参考系自身的函数

    /// 应用由另一个 MotionFrame T 表示的变换（旋转和平移）。
    /// 等效于用另一个参考系 T 左乘当前参考系：this'= T * this; 或 this' = this >> T
    void ConcatenatePreTransformation(const MotionFrame<Real>& T) {
        this->SetCoord(T.TransformLocalToParent(coord.pos), T.coord.rot % coord.rot);
    }

    /// 应用由另一个 MotionFrame T 在局部坐标中表示的变换（旋转和平移）。
    /// 等效于用另一个参考系 T 右乘当前参考系：this'= this * T; 或 this'= T >> this
    void ConcatenatePostTransformation(const MotionFrame<Real>& T) {
        this->SetCoord(TransformLocalToParent(T.coord.pos), coord.rot % T.coord.rot);
    }

    /// 将参考系按向量 V 指定的量移动的简便方法
    /// （假设 V 在父坐标中表达）
    void Move(const MotionVector<Real>& V) { this->coord.pos += V; }

    /// 同时应用平移和旋转，假设两者均在父坐标中表达，
    /// 平移为向量形式，旋转为四元数形式，
    void Move(const MotionCoordsys<Real>& VR) { this->SetCoord(VR.TransformLocalToParent(coord.pos), VR.rot % coord.rot); }

    // 坐标变换函数

    /// 此函数将点从局部参考系坐标变换到父坐标系。
    /// 速度优化。
    /// 由于它将使用 MotionFrame 对象的辅助旋转矩阵，
    /// 此函数比 MotionCoordsys 的 TransformParentToLocal 快约 50%。
    /// \\return 父坐标系中的点
    MotionVector<Real> TransformLocalToParent(const MotionVector<Real>& local) const {
        return MotionTransform<Real>::TransformLocalToParent(local, coord.pos, Amatrix);
    }

    MotionVector<Real> TransformPointLocalToParent(const MotionVector<Real>& local) const {
        return MotionTransform<Real>::TransformLocalToParent(local, coord.pos, Amatrix);
    }

    /// 此函数将点从父坐标系变换到局部参考系坐标系。
    /// 速度优化。
    /// 由于它将使用 MotionFrame 对象的辅助旋转矩阵，
    /// 此函数比 MotionCoordsys 的 TransformParentToLocal 方法快约 50%。
    /// \\return 局部参考系坐标中的点
    MotionVector<Real> TransformParentToLocal(const MotionVector<Real>& parent) const {
        return MotionTransform<Real>::TransformParentToLocal(parent, coord.pos, Amatrix);
    }

    MotionVector<Real> TransformPointParentToLocal(const MotionVector<Real>& parent) const {
        return MotionTransform<Real>::TransformParentToLocal(parent, coord.pos, Amatrix);
    }

    /// 此函数将参考系从 'this' 局部坐标系变换到父参考系坐标系。
    /// \\return 父参考系坐标中的参考系
    void TransformLocalToParent(
        const MotionFrame<Real>& local,  ///< 要变换的参考系，在局部参考系坐标中给出
        MotionFrame<Real>& parent        ///< 变换后的参考系，在父坐标中，将存储在此处
        ) const {
        parent.SetCoord(TransformLocalToParent(local.coord.pos), coord.rot % local.coord.rot);
    }

    /// 此函数将参考系从父坐标系变换到 'this' 局部参考系坐标系。
    /// \\return 局部参考系坐标中的参考系
    void TransformParentToLocal(
        const MotionFrame<Real>& parent,  ///< 要变换的参考系，在父坐标中给出
        MotionFrame<Real>& local          ///< 变换后的参考系，在局部坐标中，将存储在此处
        ) const {
        auto tmpe = coord.rot.GetConjugate() % parent.coord.rot;
        local.SetCoord(TransformParentToLocal(parent.coord.pos), coord.rot.GetConjugate() % parent.coord.rot);
        
    }

    /// 此函数将方向从 'this' 局部坐标系变换到父参考系坐标系。
    /// \\return 局部参考系坐标中的方向
    MotionVector<Real> TransformDirectionParentToLocal(const MotionVector<Real>& mdirection) const {
        return Amatrix.transpose() * mdirection;
    }

    /// 此函数将方向从父参考系坐标系变换到 'this' 局部坐标系。
    /// \\return 父参考系坐标中的方向
    MotionVector<Real> TransformDirectionLocalToParent(const MotionVector<Real>& mdirection) const {
        return Amatrix * mdirection;
    }

    // 其他函数

    /// 如果坐标系与另一坐标系相同则返回 true
    bool Equals(const MotionFrame<Real>& other) const { return coord.Equals(other.coord); }

    /// 如果坐标系在容差 'tol' 范围内等于另一坐标系则返回 true
    bool Equals(const MotionFrame<Real>& other, Real tol) const { return coord.Equals(other.coord, tol); }

    /// 归一化旋转，使四元数具有单位长度
    void Normalize() {
        coord.rot.Normalize();
        Amatrix.Set_A_quaternion(coord.rot);
    }

    /// 设置为无平移和无旋转
    virtual void SetIdentity() {
        coord.SetIdentity();
        Amatrix.setIdentity();
    }

    /// 原地反转变换。
    /// 即如果 w=A*v，则 A.Invert(); v=A*w;
    virtual void Invert() {
        coord.rot.Conjugate();
        Amatrix.transposeInPlace();
        coord.pos = -(Amatrix * coord.pos);
    }

    MotionFrame<Real> GetInverse() const {
        MotionFrame<Real> tmp(*this);
        tmp.Invert();
        return tmp;
    }

    /// 允许将 transient 数据序列化到存档的方法。
    virtual void ArchiveOUT(MotionArchiveOut& marchive) {
        // 建议：使用版本控制
        marchive.VersionWrite<MotionFrame<double>>();
        // 流输出所有成员数据
        marchive << MOTION_NVP(coord);
    }

    /// 允许从存档反序列化 transient 数据的方法。
    virtual void ArchiveIN(MotionArchiveIn& marchive) {
        // 建议：使用版本控制
        /*int version =*/ marchive.VersionRead<MotionFrame<double>>();
        // 流输入所有成员数据
        marchive >> MOTION_NVP(coord);
        Amatrix.Set_A_quaternion(coord.rot);
    }

  public:
    EIGEN_MAKE_ALIGNED_OPERATOR_NEW
};

MOTION_CLASS_VERSION(MotionFrame<double>, 0)

//
// 混合参数运算符
//

// 与 MotionCoordsys 混合：

/// 变换'混合'类型坐标系的 '*' 运算符：
///  frame_C = frame_A * frame_B;
/// 其中 frame_A 是 MotionFrame
///       frame_B 是 MotionCoordsys
/// 返回 MotionCoordsys。
/// 效果类似将变换 frame_A 应用于 frame_B 得到 frame_C。
template <class Real>
MotionCoordsys<Real> operator*(const MotionFrame<Real>& Fa, const MotionCoordsys<Real>& Fb) {
    return Fa.coord.TransformLocalToParent(Fb);
}

/// 变换'混合'类型坐标系的 '*' 运算符：
///  frame_C = frame_A * frame_B;
/// 其中 frame_A 是 MotionCoordsys
///       frame_B 是 MotionFrame
/// 返回 MotionFrame。
/// 效果类似将变换 frame_A 应用于 frame_B 得到 frame_C。
/// 性能警告：此运算符将 frame_A 提升为临时 MotionFrame。
template <class Real>
MotionFrame<Real> operator*(const MotionCoordsys<Real>& Fa, const MotionFrame<Real>& Fb) {
    MotionFrame<Real> res;
    MotionFrame<Real> Fam(Fa);
    Fam.TransformLocalToParent(Fb, res);
    return res;
}

/// 变换'混合'类型坐标系的 '>>' 运算符：
///  frame_C = frame_A >> frame_B;
/// 其中 frame_A 是 MotionCoordsys
///       frame_B 是 MotionFrame
/// 返回 MotionCoordsys。
/// 效果类似将变换 frame_B 应用于 frame_A 得到 frame_C。
template <class Real>
MotionCoordsys<Real> operator>>(const MotionCoordsys<Real>& Fa, const MotionFrame<Real>& Fb) {
    return Fb.coord.TransformLocalToParent(Fa);
}

/// 变换'混合'类型坐标系的 '>>' 运算符：
///  frame_C = frame_A >> frame_B;
/// 其中 frame_A 是 MotionFrame
///       frame_B 是 MotionCoordsys
/// 返回 MotionFrame。
/// 效果类似将变换 frame_B 应用于 frame_A 得到 frame_C。
/// 性能警告：此运算符将 frame_B 提升为临时 MotionFrame。
template <class Real>
MotionFrame<Real> operator>>(const MotionFrame<Real>& Fa, const MotionCoordsys<Real>& Fb) {
    MotionFrame<Real> res;
    MotionFrame<Real> Fbm(Fb);
    Fbm.TransformLocalToParent(Fa, res);
    return res;
}

// 与 MotionVector 混合：

/// 变换'混合'类型的 '*' 运算符：
///  vector_C = frame_A * vector_B;
/// 其中 frame_A  是 MotionFrame
///       vector_B 是 MotionVector
/// 返回 MotionVector。
/// 效果类似将变换 frame_A 应用于 vector_B 得到 vector_C。
template <class Real>
MotionVector<Real> operator*(const MotionFrame<Real>& Fa, const MotionVector<Real>& Fb) {
    return Fa.TransformLocalToParent(Fb);
}

/// 变换'混合'类型的 '*' 运算符：
///  frame_C = vector_A * frame_B;
/// 其中 vector_A 是 MotionVector
///       frame_B  是 MotionFrame
/// 返回 MotionFrame。
/// 效果类似将平移 vector_A 应用于 frame_B 得到 frame_C。
template <class Real>
MotionFrame<Real> operator*(const MotionVector<Real>& Fa, const MotionFrame<Real>& Fb) {
    MotionFrame<Real> res(Fb);
    res.coord.pos += Fa;
    return res;
}

/// 变换'混合'类型的 '>>' 运算符：
///  vector_C = vector_A >> frame_B;
/// 其中 vector_A 是 MotionVector
///       frame_B  是 MotionFrame
/// 返回 MotionVector。
/// 效果类似将变换 frame_B 应用于 vector_A 得到 vector_C。
/// 对于变换序列，即坐标系的链式连接，你也可以这样写（就像
/// Denavitt-Hartenberg 矩阵乘法序列一样，
/// 但顺序相反……）
///  new_v = old_v >> frame3to2 >> frame2to1 >> frame1to0;
/// 此操作不可交换。
template <class Real>
MotionVector<Real> operator>>(const MotionVector<Real>& Fa, const MotionFrame<Real>& Fb) {
    return Fb.TransformLocalToParent(Fa);
}

/// 变换'混合'类型的 '>>' 运算符：
///  frame_C = frame_A >> vector_B;
/// 其中 frame_A 是 MotionFrame
///       frame_B 是 MotionVector
/// 返回 MotionFrame。
/// 效果类似将平移 vector_B 应用于 frame_A 得到 frame_C。
template <class Real>
MotionFrame<Real> operator>>(const MotionFrame<Real>& Fa, const MotionVector<Real>& Fb) {
    MotionFrame<Real> res(Fa);
    res.coord.pos += Fb;
    return res;
}

// 与 MotionQuaternion 混合：

/// 变换'混合'类型的 '*' 运算符：
///  quat_C = frame_A * quat_B;
/// 其中 frame_A  是 MotionFrame
///       quat_B   是 MotionQuaternion
/// 返回 MotionQuaternion。
/// 效果类似将变换 frame_A 应用于 quat_B 得到 quat_C。
template <class Real>
MotionQuaternion<Real> operator*(const MotionFrame<Real>& Fa, const MotionQuaternion<Real>& Fb) {
    return Fa.coord.rot * Fb;
}

/// 变换'混合'类型的 '*' 运算符：
///  frame_C = quat_A * frame_B;
/// 其中 quat_A   是 MotionQuaternion
///       frame_B  是 MotionFrame
/// 返回 MotionFrame。
/// 效果类似将旋转 quat_A 应用于 frame_B 得到 frame_C。
template <class Real>
MotionFrame<Real> operator*(const MotionQuaternion<Real>& Fa, const MotionFrame<Real>& Fb) {
    MotionFrame<Real> res(Fa.Rotate(Fb.coord.pos), Fa * Fb.coord.rot);
    return res;
}

/// 变换'混合'类型的 '>>' 运算符：
///  quat_C = quat_A >> frame_B;
/// 其中 quat_A   是 MotionQuaternion
///       frame_B  是 MotionFrame
/// 返回 MotionQuaternion。
/// 效果类似将变换 frame_B 应用于 quat_A 得到 quat_C。
template <class Real>
MotionQuaternion<Real> operator>>(const MotionQuaternion<Real>& Fa, const MotionFrame<Real>& Fb) {
    return Fa >> Fb.coord.rot;
}

/// 变换'混合'类型的 '>>' 运算符：
///  frame_C = frame_A >> quat_B;
/// 其中 frame_A 是 MotionFrame
///       frame_B 是 MotionQuaternion
/// 返回 MotionFrame。
/// 效果类似将旋转 quat_B 应用于 frame_A 得到 frame_C。
template <class Real>
MotionFrame<Real> operator>>(const MotionFrame<Real>& Fa, const MotionQuaternion<Real>& Fb) {
    MotionFrame<Real> res(Fb.Rotate(Fa.coord.pos), Fa.coord.rot >> Fb);
    return res;
}

// 插入输出流
template <typename Real>
inline std::ostream& operator<<(std::ostream& out, const MotionFrame<Real>& f) {
    out << f.coord.pos.x() << "  " << f.coord.pos.y() << "  " << f.coord.pos.z() << "\n";
    out << f.coord.rot.e0() << "  " << f.coord.rot.e1() << "  " << f.coord.rot.e2() << "  " << f.coord.rot.e3();
    return out;
}

}  // end namespace motion

#endif
