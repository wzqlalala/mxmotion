#include "NativeModalRadau.h"

#include "motion/physics/Assembly.h"
#include "motion/physics/Body.h"
#include "motion/physics/Link.h"
#include <Eigen/Geometry>
#include <Eigen/QR>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <vector>

namespace MotionOcc {
namespace {

using Matrix = Eigen::MatrixXd;
using Vector = Eigen::VectorXd;
using motion::MotionState;
using motion::MotionStateDelta;

Eigen::Matrix3d radauTableau()
{
    const double r = std::sqrt(6.);
    Eigen::Matrix3d coefficients;
    coefficients << (88-7*r)/360, (296-169*r)/1800, (-2+3*r)/225,
                    (296+169*r)/1800, (88+7*r)/360, (-2-3*r)/225,
                    (16-r)/36, (16+r)/36, 1./9.;
    return coefficients;
}

void collectRotationOffsets(const motion::MotionAssembly& assembly, std::vector<int>& offsets)
{
    for (const auto& bodies : {&assembly.Get_bodylist(), &assembly.Get_flexlist()}) {
        for (const auto& body : *bodies) {
            if (body->IsActive())
                offsets.push_back(body->GetOffset_w() + 3);
        }
    }
    for (const auto& item : assembly.Get_otherphysicslist()) {
        if (auto nested = std::dynamic_pointer_cast<motion::MotionAssembly>(item))
            collectRotationOffsets(*nested, offsets);
    }
}

// 约束求值的舍入尺度来自该行所涉及的坐标。刚体局部旋转量使用单位尺度，
// 大世界坐标只会通过平移列进入位置约束。
void collectPositionScales(const motion::MotionAssembly& assembly, const MotionState& position,
                           Vector& coordinateScale, const Matrix& absoluteJacobian, Vector& groundScale)
{
    for (const auto& bodies : {&assembly.Get_bodylist(), &assembly.Get_flexlist()}) {
        for (const auto& body : *bodies) {
            if (!body->IsActive())
                continue;
            const int offset = body->GetOffset_w();
            coordinateScale.segment<3>(offset) = body->GetPos().eigen().cwiseAbs();
            const int modes = body->GetDOF_w()-6;
            if (modes > 0)
                coordinateScale.segment(offset+6,modes) = position.segment(body->GetOffset_x()+7,modes).cwiseAbs();
        }
    }
    // 固定端没有系统平移列。由另一端的平移方向估算固定参考点的坐标相消。
    for (const auto& item : assembly.Get_linklist()) {
        const auto joint = std::dynamic_pointer_cast<motion::MotionLink>(item);
        if (!joint || !joint->IsActive())
            continue;
        auto* first = dynamic_cast<motion::MotionBody*>(joint->GetBody1());
        auto* second = dynamic_cast<motion::MotionBody*>(joint->GetBody2());
        if (!first || !second || first->IsActive() == second->IsActive())
            continue;
        const auto* fixed = first->IsActive() ? second : first;
        auto* active = first->IsActive() ? first : second;
        const int offset = joint->GetOffset_L();
        const int count = joint->GetDOC_c();
        if (count > 0 && offset+count <= groundScale.size())
            groundScale.segment(offset,count) = absoluteJacobian.block(offset,active->GetOffset_w(),count,3)
                                              * fixed->GetPos().eigen().cwiseAbs();
    }
    for (const auto& item : assembly.Get_otherphysicslist()) {
        if (auto nested = std::dynamic_pointer_cast<motion::MotionAssembly>(item))
            collectPositionScales(*nested,position,coordinateScale,absoluteJacobian,groundScale);
    }
}

// q_i = q_0 exp(phi_i)，本体角速度由 SO(3) 右雅可比的逆变换为 phi 的导数。
Eigen::Vector3d rotationRate(const Eigen::Vector3d& angle, const Eigen::Vector3d& omega)
{
    const double squared = angle.squaredNorm();
    const double half = 0.5 * std::sqrt(squared);
    const double coefficient = squared < 1e-4 ? 1./12. + squared/720.
                                               : (1. - half/std::tan(half))/squared;
    const Eigen::Vector3d cross = angle.cross(omega);
    return omega + 0.5*cross + coefficient*angle.cross(cross);
}

}  // namespace

struct NativeModalRadau::Impl {
    Impl(motion::MotionSystem& sys, double step, double tolerance)
        : system(sys), maxStep(step), relativeForceTolerance(tolerance) {}

    motion::MotionSystem& system;
    double maxStep;
    double relativeForceTolerance;
    const Eigen::Matrix3d tableau = radauTableau();
    const Eigen::Matrix3d positionWeights = tableau * tableau;
    const Eigen::Vector3d stageTimes = tableau.rowwise().sum();
    Eigen::ColPivHouseholderQR<Matrix> factor;
    Vector rowScale;
    Vector colScale;
    Vector constraintResolution;
    std::vector<int> rotationOffsets;
    static constexpr int refreshInterval = 16;
    int tangentAge = refreshInterval;
    double lastStep = 0;

    void factorTangent(int velocities, int constraints, double h, const MotionState& position)
    {
        motion::MotionSparseMatrix massSparse, stiffnessSparse, dampingSparse, jacobianSparse;
        system.GetMassMatrix(&massSparse);
        system.GetDampingMatrix(&dampingSparse);
        system.GetStiffnessMatrix(&stiffnessSparse);
        system.GetConstraintJacobianMatrix(&jacobianSparse);
        if (massSparse.rows() != velocities || jacobianSparse.rows() != constraints ||
            jacobianSparse.cols() != velocities)
            throw std::runtime_error("Radau 配点方程与活动变量、双边约束的维数不匹配。");
        const Matrix mass(massSparse), damping(dampingSparse), stiffness(stiffnessSparse), jacobian(jacobianSparse);
        const Matrix absoluteJacobian = jacobian.cwiseAbs();
        Vector coordinateScale = Vector::Ones(velocities);
        Vector groundScale = Vector::Zero(constraints);
        collectPositionScales(system.GetAssembly(),position,coordinateScale,absoluteJacobian,groundScale);
        constraintResolution = (absoluteJacobian * coordinateScale + groundScale).array().max(1.)
                             * (8 * std::numeric_limits<double>::epsilon());
        const int block = velocities + constraints;
        Matrix tangent = Matrix::Zero(3*block, 3*block);
        for (int i = 0; i < 3; ++i) {
            for (int j = 0; j < 3; ++j) {
                tangent.block(i*block, j*block, velocities, velocities) =
                    h*tableau(i,j)*damping + h*h*positionWeights(i,j)*stiffness;
                tangent.block(i*block+velocities, j*block, constraints, velocities) =
                    positionWeights(i,j)*jacobian;
            }
            tangent.block(i*block, i*block, velocities, velocities) += mass;
            tangent.block(i*block, i*block+velocities, velocities, constraints) = -jacobian.transpose();
        }
        // 质量、模态刚度和无量纲约束数量级差异大，先行列平衡，再做带列主元的 QR。
        rowScale = tangent.cwiseAbs().rowwise().maxCoeff().array().max(1e-30).inverse();
        tangent = rowScale.asDiagonal() * tangent;
        colScale = tangent.cwiseAbs().colwise().maxCoeff().transpose().array().max(1e-30).inverse();
        tangent = tangent * colScale.asDiagonal();
        if (!tangent.allFinite())
            throw std::runtime_error("Radau 配点矩阵包含非有限值。");
        factor.compute(tangent);
        tangentAge = 0;
        lastStep = h;
    }

    bool resolveRotationStages(Matrix& increments, const Matrix& velocity, double h) const
    {
        for (int offset : rotationOffsets) {
            auto angles = increments.middleRows<3>(offset);
            // 控制局部旋转参数范围，保证阶内角速度迭代可收敛。
            if (angles.colwise().norm().maxCoeff() > 0.25)
                return false;
            bool converged = false;
            for (int iteration = 0; iteration < 14; ++iteration) {
                Eigen::Matrix3d rates;
                for (int i = 0; i < 3; ++i)
                    rates.col(i) = rotationRate(angles.col(i), velocity.block<3,1>(offset,i));
                const Eigen::Matrix3d next = h*rates*tableau.transpose();
                const double change = (next-angles).cwiseAbs().maxCoeff();
                angles = next;
                if (change <= 8*std::numeric_limits<double>::epsilon()) {
                    converged = true;
                    break;
                }
            }
            if (!converged)
                return false;
        }
        return true;
    }

    bool tryStep(MotionState& position, MotionStateDelta& velocity, MotionStateDelta& acceleration,
                 Vector& multipliers, double& time, double h)
    {
        const int n = velocity.size();
        const int m = multipliers.size();
        const int block = n + m;
        Matrix stageAcceleration = acceleration.replicate(1,3);
        Matrix stageMultipliers = multipliers.replicate(1,3);
        Vector rhs(3*block);
        Matrix stageConstraints(m,3);
        MotionState stagePosition(position);
        MotionStateDelta stageVelocity(velocity), stageAccel(acceleration), increment(n,&system);
        Vector force(n), reaction(n), inertia(n), constraint(m);
        const double positionFloor = 64 * std::numeric_limits<double>::epsilon()
                                   * std::max(1., position.cwiseAbs().maxCoeff());
        bool refresh = tangentAge >= refreshInterval || lastStep != h || rowScale.size() != rhs.size();
        for (int iteration = 0; iteration < 10; ++iteration) {
            const Matrix velocities = velocity.replicate(1,3) + h*stageAcceleration*tableau.transpose();
            Matrix increments = h*velocities*tableau.transpose();
            if (!resolveRotationStages(increments, velocities, h))
                return false;
            double maxConstraint = 0;
            double maxConstraintInUlps = 0;
            double maxForceResidual = 0;
            for (int i = 0; i < 3; ++i) {
                increment = increments.col(i);
                system.StateIncrementX(stagePosition, position, increment);
                stageVelocity = velocities.col(i);
                stageAccel = stageAcceleration.col(i);
                system.StateScatter(stagePosition, stageVelocity, time+h*stageTimes[i], false);
                if (refresh && i == 2) {
                    // 装配切线时 GetConstraintJacobianMatrix 已刷新活动约束行。
                    factorTangent(n, m, h, stagePosition);
                } else {
                    // 普通刚体运动副将约束行缓存在 mask 中。每个配点的反力必须用当前 Jᵀ，
                    // 只有牛顿修正的近似切线允许跨迭代或子步复用。
                    system.ConstraintsLoadJacobians();
                }

                force.setZero();
                reaction.setZero();
                inertia.setZero();
                constraint.setZero();
                system.LoadResidual_F(force, 1.);
                system.LoadResidual_CqL(reaction, stageMultipliers.col(i), 1.);
                system.LoadResidual_Mv(inertia, stageAccel, 1.);
                system.LoadConstraint_C(constraint, 1., false);
                const Vector residual = force + reaction - inertia;
                if (!residual.allFinite() || !constraint.allFinite())
                    return false;
                maxForceResidual = std::max(maxForceResidual,
                    (residual.array().abs() / (1.+force.array().abs()+reaction.array().abs()+inertia.array().abs())).maxCoeff());
                if (m)
                    maxConstraint = std::max(maxConstraint, constraint.cwiseAbs().maxCoeff());
                rhs.segment(i*block, n) = residual;
                stageConstraints.col(i) = constraint;
            }
            for (int i = 0; i < 3; ++i) {
                for (int j = 0; j < m; ++j) {
                    const double violation = stageConstraints(j,i);
                    const double resolution = constraintResolution[j];
                    maxConstraintInUlps = std::max(maxConstraintInUlps, std::abs(violation)/resolution);
                    // 首轮保留完整位置修正。后续避免用 h² 放大已在浮点舍入范围内的误差。
                    rhs[i*block+n+j] = iteration > 0 && std::abs(violation) <= resolution
                                     ? 0. : -violation/(h*h);
                }
            }
            const Vector correction = colScale.asDiagonal() * factor.solve(rowScale.asDiagonal()*rhs);
            if (!correction.allFinite())
                return false;
            double maxCorrection = 0;
            for (int i = 0; i < 3; ++i)
                maxCorrection = std::max(maxCorrection, correction.segment(i*block,n).cwiseAbs().maxCoeff());

            // 位置层约束求两次导数会将舍入误差放大 1/h²，按实际坐标精度判断位形修正。
            if (iteration > 0 && h*h*maxCorrection <= positionFloor &&
                maxConstraint <= 4*positionFloor && maxConstraintInUlps <= 32 && maxForceResidual <= relativeForceTolerance) {
                position = stagePosition;
                velocity = stageVelocity;
                acceleration = stageAccel;
                multipliers = stageMultipliers.col(2);
                system.StateScatterAcceleration(acceleration);
                system.StateScatterReactions(multipliers);
                time += h;
                // 节点、Marker 的二阶运动缓存依赖刚写入的角加速度与模态加速度。
                system.StateScatter(position, velocity, time, false);
                ++tangentAge;
                return true;
            }
            for (int i = 0; i < 3; ++i) {
                stageAcceleration.col(i) += correction.segment(i*block,n);
                stageMultipliers.col(i) += correction.segment(i*block+n,m);
            }
            refresh = iteration == 3;
        }
        return false;
    }

    void advanceSubstep(MotionState& position, MotionStateDelta& velocity, MotionStateDelta& acceleration,
                        Vector& multipliers, double& time, double h, int depth)
    {
        if (tryStep(position, velocity, acceleration, multipliers, time, h))
            return;
        system.StateScatter(position, velocity, time, false);
        system.StateScatterAcceleration(acceleration);
        system.StateScatterReactions(multipliers);
        system.StateScatter(position, velocity, time, false);
        tangentAge = refreshInterval;
        if (depth == 8)
            throw std::runtime_error("Radau 约束配点迭代连续减半步长后仍未收敛。");
        advanceSubstep(position, velocity, acceleration, multipliers, time, h/2, depth+1);
        advanceSubstep(position, velocity, acceleration, multipliers, time, h/2, depth+1);
    }
};

NativeModalRadau::NativeModalRadau(motion::MotionSystem& system, double maxStep, double relativeForceTolerance)
    : MotionTimestepperIIorder(&system), impl(std::make_unique<Impl>(system, maxStep, relativeForceTolerance))
{
    if (!std::isfinite(maxStep) || maxStep <= 0)
        throw std::invalid_argument("Radau 最大内部步长必须为有限正数。");
    if (!std::isfinite(relativeForceTolerance) || relativeForceTolerance <= 0 || relativeForceTolerance >= 1)
        throw std::invalid_argument("Radau 动力学相对残差容限必须位于 0 与 1 之间。");
}

NativeModalRadau::~NativeModalRadau() = default;

void NativeModalRadau::Advance(double dt)
{
    if (!std::isfinite(dt) || dt <= 0)
        throw std::invalid_argument("Radau 输出时间间隔必须为有限正数。");
    auto& system = impl->system;
    // 为配点矩阵、QR 因子、平衡及装配临时矩阵预留六个同阶稠密矩阵的空间。
    const double equations = 3. * (double(system.GetNcoords_v()) + system.GetNconstr());
    const double estimatedBytes = 6. * sizeof(double) * equations * equations;
    if (estimatedBytes > 64. * 1024 * 1024)
        throw std::runtime_error("当前降阶系统超出 Radau 稠密配点矩阵的 64 MiB 预算，请使用稀疏积分器。");
    X.setZero(system.GetNcoords_x(), &system);
    V.setZero(system.GetNcoords_v(), &system);
    A.setZero(system.GetNcoords_a(), &system);
    L.setZero(system.GetNconstr());
    system.StateGather(X,V,T);
    system.StateGatherAcceleration(A);
    system.StateGatherReactions(L);
    if (X.size() == 0 || V.size() == 0 || V.size() != A.size())
        throw std::runtime_error("Radau 需要含活动坐标的二阶动力学模型。");
    impl->rotationOffsets.clear();
    collectRotationOffsets(system.GetAssembly(), impl->rotationOffsets);
    const double count = std::max(1., std::ceil(std::nextafter(dt/impl->maxStep,0.)));
    if (!std::isfinite(count) || count >= static_cast<double>(std::numeric_limits<std::int64_t>::max()))
        throw std::invalid_argument("Radau 内部步长过小，超出可表示的积分步数。");
    const double end = T+dt;
    const double step = dt/count;
    const MotionState startPosition = X;
    const MotionStateDelta startVelocity = V, startAcceleration = A;
    const Vector startReactions = L;
    const double startTime = T;
    try {
        for (std::int64_t i = 0; i < static_cast<std::int64_t>(count); ++i)
            impl->advanceSubstep(X,V,A,L,T,step,0);
        T = end;
        system.StateScatter(X,V,T,true);
    } catch (...) {
        // 配点散布会直接更新机构。输出间隔失败时恢复到上一个已提交的结果帧。
        X = startPosition;
        V = startVelocity;
        A = startAcceleration;
        L = startReactions;
        T = startTime;
        impl->tangentAge = Impl::refreshInterval;
        system.StateScatter(X,V,T,false);
        system.StateScatterAcceleration(A);
        system.StateScatterReactions(L);
        system.StateScatter(X,V,T,true);
        throw;
    }
}

}  // namespace MotionOcc
