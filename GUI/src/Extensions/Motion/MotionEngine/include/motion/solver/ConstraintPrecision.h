#pragma once

#include "motion/core/Matrix.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace motion {
namespace solver_detail {

// 只对发生相消的约束行估算双精度点积的舍入上界。量纲与该行的加速度相同。
// 以每个非零项的一次乘法和一次加法计，gamma(2n) = 2nu / (1-2nu)，u 为单位舍入误差。
// 不引用其他行的加速度。非有限量、单项方程和超出舍入上界的残差交回原有平衡检查。
inline MotionVectorDynamic<> ResolvedAccelerationResidual(const MotionSparseMatrix& jacobian,
                                                          const MotionVectorDynamic<>& acceleration,
                                                          const MotionVectorDynamic<>& residual) {
    if (jacobian.cols() != acceleration.size() || jacobian.rows() != residual.size())
        return residual;
    const Eigen::Index rows = residual.size();
    MotionVectorDynamic<> positive = MotionVectorDynamic<>::Zero(rows);
    MotionVectorDynamic<> negative = MotionVectorDynamic<>::Zero(rows);
    Eigen::VectorXi count = Eigen::VectorXi::Zero(rows);
    for (int k = 0; k < jacobian.outerSize(); ++k) {
        for (MotionSparseMatrix::InnerIterator it(jacobian, k); it; ++it) {
            const double term = it.value() * acceleration[it.col()];
            if (!std::isfinite(term))
                return residual;
            if (term == 0.)
                continue;
            if (term > 0.)
                positive[it.row()] += term;
            else
                negative[it.row()] -= term;
            ++count[it.row()];
        }
    }
    MotionVectorDynamic<> result = residual;
    for (Eigen::Index i = 0; i < rows; ++i) {
        if (positive[i] == 0. || negative[i] == 0.)
            continue;
        const double magnitude = positive[i] + negative[i];
        const double nu = count[i] * std::numeric_limits<double>::epsilon();
        const double bound = (nu / (1. - nu)) * magnitude;
        if (std::isfinite(bound) && std::abs(result[i]) <= bound)
            result[i] = 0.;
    }
    return result;
}

}  // namespace solver_detail
}  // namespace motion
