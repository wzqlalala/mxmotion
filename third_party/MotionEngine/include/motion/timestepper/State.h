#ifndef MOTION_STATE_H
#define MOTION_STATE_H

#include <cstdlib>

#include "motion/core/ApiCE.h"
#include "motion/core/Matrix.h"

namespace motion {

// Forward reference
class MotionIntegrable;

//// RADU
//// Consider deriving MotionStateDelta from MotionState
//// as this could reduce code duplication

/// 类： state of time-integrable objects.
/// This is a vector (one-column matrix) which extends MotionVectorDynamic.
class MotionState : public MotionVectorDynamic<double> {
  public:
    explicit MotionState(MotionIntegrable* intgr = 0) : MotionVectorDynamic<double>(1) { integrable = intgr; }

    explicit MotionState(Eigen::Index size, MotionIntegrable* intgr) : MotionVectorDynamic<double>(size) { integrable = intgr; }

    explicit MotionState(MotionVectorConstRef vec, MotionIntegrable* intgr) : MotionVectorDynamic<double>(vec) {
        integrable = intgr;
    }

    /// 拷贝构造函数
    MotionState(const MotionState& other) : MotionVectorDynamic<double>(other) { integrable = other.integrable; }

    /// This method allows assigning Eigen expressions to MotionStateDelta.
    template <typename OtherDerived>
    MotionState& operator=(const Eigen::MatrixBase<OtherDerived>& other) {
        this->Eigen::Matrix<double, Eigen::Dynamic, 1, Eigen::ColMajor>::operator=(other);
        return *this;
    }

    /*
    /// Multiplies this matrix by a factor, in place
    template <class Real>
    MotionState& operator*=(const Real factor) {
        MatrScale(factor);
        return *this;
    }

    /// Increments this matrix by another matrix, in place
    template <class RealB>
    MotionState& operator+=(const MotionMatrix<RealB>& matbis) {
        MatrInc(matbis);
        return *this;
    }

    /// Decrements this matrix by another matrix, in place
    template <class RealB>
    MotionState& operator-=(const MotionMatrix<RealB>& matbis) {
        MatrDec(matbis);
        return *this;
    }
    */

    /// Unary minus operator.
    MotionState operator-() {
        MotionState result(*this);
        result = result.MotionVectorDynamic<>::operator-();
        return result;
    }

    /// 返回 sum of this state and another vector.
    MotionState operator+(MotionVectorConstRef vec) const {
        MotionState result(*this);
        result.MotionVectorDynamic<>::operator+=(vec);
        return result;
    }

    /// 返回 difference of this state vector and another vector.
    MotionState operator-(MotionVectorConstRef vec) const {
        MotionState result(*this);
        result.MotionVectorDynamic<>::operator-=(vec);
        return result;
    }

    /// Return this state vector scaled by the given value.
    MotionState operator*(double factor) const {
        MotionState result(*this);
        result.MotionVectorDynamic<>::operator*=(factor);
        return result;
    }

    /// Reset to zeroes and (if needed) changes the size.
    void setZero(Eigen::Index size, MotionIntegrable* intgr) {
        MotionVectorDynamic<>::setZero(size);
        integrable = intgr;
    }

    MotionIntegrable* GetIntegrable() const { return integrable; }

  private:
    MotionIntegrable* integrable;
};

/// 类： incremental form of state of time-integrable objects.
/// Note that for many cases, this would be superfluous, because one could
/// do y_new = y_old + dydt*td, where dydt is a MotionState just like y and y_new, but there
/// are cases where such simple "+" operations between vectors is not practical, for instance
/// when integrating rotations in 3D space, where it is better to work with quaternions in y
/// and y_new, but with spinors/angular velocities/etc. in dydt; so dim(y) is not dim(dydt);
/// hence the need of this specific class for increments in states.
/// This is a vector (one-column matrix) which extends MotionVectorDynamic.
class MotionStateDelta : public MotionVectorDynamic<double> {
  public:
    /// 构造函数
    explicit MotionStateDelta(MotionIntegrable* intgr = 0) : MotionVectorDynamic<double>(1) { integrable = intgr; }

    explicit MotionStateDelta(Eigen::Index size, MotionIntegrable* intgr) : MotionVectorDynamic<double>(size) { integrable = intgr; }

    explicit MotionStateDelta(MotionVectorConstRef vec, MotionIntegrable* intgr) : MotionVectorDynamic<double>(vec) {
        integrable = intgr;
    }

    /// 拷贝构造函数
    MotionStateDelta(const MotionStateDelta& other) : MotionVectorDynamic<double>(other) { integrable = other.integrable; }

    /// This method allows assigning Eigen expressions to MotionStateDelta.
    template <typename OtherDerived>
    MotionStateDelta& operator=(const Eigen::MatrixBase<OtherDerived>& other) {
        this->Eigen::Matrix<double, Eigen::Dynamic, 1, Eigen::ColMajor>::operator=(other);
        return *this;
    }

    /*
    /// Multiplies this matrix by a factor, in place
    template <class Real>
    MotionStateDelta operator*=(const Real factor) {
        MatrScale(factor);
        return *this;
    }

    /// Increments this matrix by another matrix, in place
    template <class RealB>
    MotionStateDelta operator+=(const MotionMatrix<RealB>& matbis) {
        MatrInc(matbis);
        return *this;
    }

    /// Decrements this matrix by another matrix, in place
    template <class RealB>
    MotionStateDelta operator-=(const MotionMatrix<RealB>& matbis) {
        MatrDec(matbis);
        return *this;
    }
    */

    /// Unary minus operator.
    MotionStateDelta operator-() {
        MotionStateDelta result(*this);
        result = result.MotionVectorDynamic<>::operator-();
        return result;
    }

    /// Scale this state by the given value.
    MotionStateDelta& operator *=(double factor) {
        MotionVectorDynamic<>::operator*=(factor);
        return *this;
    }

    /// 返回 sum of this state and another vector.
    MotionStateDelta operator+(MotionVectorConstRef vec) const {
        MotionStateDelta result(*this);
        result.MotionVectorDynamic<>::operator+=(vec);
        return result;
    }

    /// 返回 difference of this state vector and another vector.
    MotionStateDelta operator-(MotionVectorConstRef vec) const {
        MotionStateDelta result(*this);
        result.MotionVectorDynamic<>::operator-=(vec);
        return result;
    }

    /// Return this state vector scaled by the given value.
    MotionStateDelta operator*(double factor) const {
        MotionStateDelta result(*this);
        result.MotionVectorDynamic<>::operator*=(factor);
        return result;
    }

    /// Reset to zeroes and (if needed) changes the size.
    void setZero(Eigen::Index size, MotionIntegrable* intgr) {
        MotionVectorDynamic<>::setZero(size);
        integrable = intgr;
    }

    MotionIntegrable* GetIntegrable() const { return integrable; }

  private:
    MotionIntegrable* integrable;
};

}  // end namespace motion

#endif
