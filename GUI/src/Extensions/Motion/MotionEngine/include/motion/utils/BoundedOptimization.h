#ifndef MOTION_BOUNDED_OPTIMIZATION_H
#define MOTION_BOUNDED_OPTIMIZATION_H

#include <functional>
#include <vector>

#include "motion/core/ApiCE.h"
#include "motion/core/Matrix.h"

#include <Eigen/Core>

namespace motion {
namespace utils {

enum class DoeMethod : int {
    LatinHypercube = 0,
    OrthogonalArray = 1
};

struct BoundedOptimizationResult {
    Eigen::VectorXd bestX;
    double bestObjective = 0.0;
    bool converged = false;
    int iterations = 0;
};

/// 生成拉丁超立方 (LHS) 或标准正交试验表 (L9 / L18 / L27) 样本点。
MotionApi std::vector<Eigen::VectorXd> GenerateDoeSamples(const Eigen::VectorXd& lb,
                                                          const Eigen::VectorXd& ub,
                                                          const Eigen::VectorXd& x0,
                                                          DoeMethod method,
                                                          int requestedSamples,
                                                          int randomSeed = 2026);

/// 有界 Powell 共轭方向法 + 黄金分割一维线搜索。
MotionApi BoundedOptimizationResult SolveBoundedPowell(
    const Eigen::VectorXd& xStart,
    double fStart,
    const Eigen::VectorXd& lb,
    const Eigen::VectorXd& ub,
    int maxIterations,
    double functionTolerance,
    const std::function<double(const Eigen::VectorXd&)>& evalObjective,
    const std::function<bool()>& stopRequested = {},
    const std::function<void(int iter, const Eigen::VectorXd& bestX, double bestF)>& onIteration = {});

/// 有界 Nelder-Mead 单纯形法（支持外部收敛早停谓词）。
MotionApi BoundedOptimizationResult SolveBoundedNelderMead(
    const Eigen::VectorXd& xStart,
    double fStart,
    const Eigen::VectorXd& lb,
    const Eigen::VectorXd& ub,
    int maxIterations,
    double functionTolerance,
    const std::function<double(const Eigen::VectorXd&)>& evalObjective,
    const std::function<bool()>& stopRequested = {},
    const std::function<bool(int iter, const Eigen::VectorXd& bestX, double bestF)>& onIterationCheckEarlyStop = {});

}  // namespace utils
}  // namespace motion

#endif
