#pragma execution_character_set("utf-8")

#include "NativeMotionKinematics.h"
#include "NativeOutputSchedule.h"
#include "NativeMotionRuntime.h"
#include "NativeMotionStatics.h"

#include "motion/physics/ElectricDrive.h"
#include "motion/physics/ElectricMotor.h"
#include "motion/physics/HydraulicCircuit.h"
#include "motion/physics/HydraulicCylinder.h"
#include "motion/physics/HydraulicMotor.h"
#include "motion/physics/IntegratedActuators.h"
#include "motion/physics/LinkMotorLinearSpeed.h"
#include "motion/physics/LinkMotorRotationSpeed.h"

#include <Eigen/Dense>
#include <Eigen/QR>
#include <QJsonObject>

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <vector>

namespace MotionOcc {
namespace {

[[noreturn]] void failKinematic(const QString& text)
{
    throw std::runtime_error(text.toUtf8().constData());
}

struct SpeedMotorSlot {
    int offsetV = -1;
    std::shared_ptr<motion::MotionFunction> speedFunc;
};

struct KinematicDofMap {
    int nv = 0;
    std::vector<bool> isProtectedAuxSlot; // 一维机电液内部状态槽或速度电机积分辅助槽（不参与刚体位移/速度增量投影）
    std::vector<int> mechCols;            // 参与运动学装配的机械速度列索引
    std::vector<int> fullToMech;          // 全局 v 列 -> 紧凑机械列
    std::vector<SpeedMotorSlot> speedMotors;

    static KinematicDofMap build(NativeMotionSystem& system)
    {
        KinematicDofMap out;
        out.nv = system.GetNcoords_v();
        if (out.nv <= 0)
            return out;

        out.isProtectedAuxSlot.assign(static_cast<std::size_t>(out.nv), false);
        out.fullToMech.assign(static_cast<std::size_t>(out.nv), -1);

        auto markProtected = [&](int off, int ndof) {
            if (off < 0 || ndof <= 0)
                return;
            for (int k = 0; k < ndof && (off + k) < out.nv; ++k)
                out.isProtectedAuxSlot[static_cast<std::size_t>(off + k)] = true;
        };

        // 标记速度型驱动器的内部积分辅助状态槽（v[off] 存放累积角位移/线位移 aux_dt）
        for (const auto& link : system.Get_linklist()) {
            if (!link || !link->IsActive())
                continue;
            if (const auto rotSpd = std::dynamic_pointer_cast<motion::MotionLinkMotorRotationSpeed>(link)) {
                const int off = static_cast<int>(rotSpd->GetOffset_w());
                markProtected(off, static_cast<int>(rotSpd->GetDOF_w()));
                if (off >= 0 && off < out.nv && rotSpd->GetSpeedFunction())
                    out.speedMotors.push_back({off, rotSpd->GetSpeedFunction()});
            } else if (const auto linSpd = std::dynamic_pointer_cast<motion::MotionLinkMotorLinearSpeed>(link)) {
                const int off = static_cast<int>(linSpd->GetOffset_w());
                markProtected(off, static_cast<int>(linSpd->GetDOF_w()));
                if (off >= 0 && off < out.nv && linSpd->GetSpeedFunction())
                    out.speedMotors.push_back({off, linSpd->GetSpeedFunction()});
            }
        }

        // 标记一维液压与电驱内部微分状态槽
        for (const auto& kv : system.hydraulicCylinders) {
            if (kv.second && kv.second->cylinder && kv.second->cylinder->IsActive())
                markProtected(static_cast<int>(kv.second->cylinder->GetOffset_w()),
                              static_cast<int>(kv.second->cylinder->GetDOF_w()));
        }
        for (const auto& kv : system.hydraulicMotors) {
            if (kv.second && kv.second->motor && kv.second->motor->IsActive())
                markProtected(static_cast<int>(kv.second->motor->GetOffset_w()),
                              static_cast<int>(kv.second->motor->GetDOF_w()));
        }
        if (system.hydraulicCircuit && system.hydraulicCircuit->circuit && system.hydraulicCircuit->circuit->IsActive()) {
            markProtected(static_cast<int>(system.hydraulicCircuit->circuit->GetOffset_w()),
                          static_cast<int>(system.hydraulicCircuit->circuit->GetDOF_w()));
        }
        for (const auto& kv : system.electricMotors) {
            if (kv.second && kv.second->motor && kv.second->motor->IsActive())
                markProtected(static_cast<int>(kv.second->motor->GetOffset_w()),
                              static_cast<int>(kv.second->motor->GetDOF_w()));
        }
        for (const auto& kv : system.ehaActuators) {
            if (kv.second && kv.second->actuator && kv.second->actuator->IsActive())
                markProtected(static_cast<int>(kv.second->actuator->GetOffset_w()),
                              static_cast<int>(kv.second->actuator->GetDOF_w()));
        }
        for (const auto& kv : system.emaActuators) {
            if (kv.second && kv.second->actuator && kv.second->actuator->IsActive())
                markProtected(static_cast<int>(kv.second->actuator->GetOffset_w()),
                              static_cast<int>(kv.second->actuator->GetDOF_w()));
        }
        if (system.electricDrive && system.electricDrive->network && system.electricDrive->network->IsActive()) {
            markProtected(static_cast<int>(system.electricDrive->network->GetOffset_w()),
                          static_cast<int>(system.electricDrive->network->GetDOF_w()));
        }

        for (int j = 0; j < out.nv; ++j) {
            if (!out.isProtectedAuxSlot[static_cast<std::size_t>(j)]) {
                out.fullToMech[static_cast<std::size_t>(j)] = static_cast<int>(out.mechCols.size());
                out.mechCols.push_back(j);
            }
        }
        return out;
    }
};

// 提取当前活动双边约束雅可比子矩阵 J_mech (m_bi x n_mech) 及双边行全局索引
void extractActiveBilateralJacobian(NativeMotionSystem& system,
                                    const KinematicDofMap& dofMap,
                                    Eigen::MatrixXd& outJMech,
                                    std::vector<int>& outRowOffsets)
{
    outRowOffsets.clear();
    system.prepareStaticDescriptor();
    system.ConstraintsLoadJacobians();

    const int nc = system.GetNconstr();
    const int nMech = static_cast<int>(dofMap.mechCols.size());
    if (nc <= 0 || nMech <= 0) {
        outJMech.resize(0, std::max(0, nMech));
        return;
    }

    const auto& rows = system.GetSystemDescriptor()->GetConstraintsList();
    outRowOffsets.reserve(rows.size());
    std::vector<int> fullRowToBi(static_cast<std::size_t>(nc), -1);
    for (const auto* row : rows) {
        if (!row || !row->IsActive() || row->IsUnilateral() || !row->IsLinear())
            continue;
        const int off = row->GetOffset();
        if (off >= 0 && off < nc && fullRowToBi[static_cast<std::size_t>(off)] < 0) {
            fullRowToBi[static_cast<std::size_t>(off)] = static_cast<int>(outRowOffsets.size());
            outRowOffsets.push_back(off);
        }
    }

    const int mBi = static_cast<int>(outRowOffsets.size());
    outJMech.setZero(mBi, nMech);
    if (mBi == 0)
        return;

    motion::MotionSparseMatrix Cq;
    system.GetSystemDescriptor()->ConvertToMatrixForm(&Cq, nullptr, nullptr, nullptr, nullptr, nullptr);
    for (int outer = 0; outer < Cq.outerSize(); ++outer) {
        for (motion::MotionSparseMatrix::InnerIterator it(Cq, outer); it; ++it) {
            if (it.row() < 0 || it.row() >= nc || it.col() < 0 || it.col() >= dofMap.nv)
                continue;
            const int biRow = fullRowToBi[static_cast<std::size_t>(it.row())];
            const int mCol = dofMap.fullToMech[static_cast<std::size_t>(it.col())];
            if (biRow >= 0 && mCol >= 0)
                outJMech(biRow, mCol) += it.value();
        }
    }
}

// 列平衡缩放主元 QR 求解最小范数解 J * x = rhs（天然兼容过约束冗余闭环机构与欠驱动机构）
Eigen::VectorXd solveMinimumNormQr(const Eigen::MatrixXd& J,
                                   const Eigen::VectorXd& rhs,
                                   int* outRank = nullptr)
{
    const int m = static_cast<int>(J.rows());
    const int n = static_cast<int>(J.cols());
    if (m == 0 || n == 0 || rhs.size() != m) {
        if (outRank) *outRank = 0;
        return Eigen::VectorXd::Zero(std::max(0, n));
    }

    Eigen::VectorXd colScale = Eigen::VectorXd::Ones(n);
    for (int j = 0; j < n; ++j) {
        const double cNorm = J.col(j).lpNorm<Eigen::Infinity>();
        if (std::isfinite(cNorm) && cNorm > 1e-12)
            colScale(j) = 1.0 / cNorm;
    }

    const Eigen::MatrixXd JScaled = J * colScale.asDiagonal();
    Eigen::ColPivHouseholderQR<Eigen::MatrixXd> qr(JScaled);
    qr.setThreshold(1e-10);
    if (outRank)
        *outRank = static_cast<int>(qr.rank());

    // 当存在多余自由度 (rank < n) 时，对转置做 QR 求严格最小欧氏范数解，避免非驱动自由度产生伪跳变
    const int r = static_cast<int>(qr.rank());
    Eigen::VectorXd xScaled;
    if (r < n && m <= n) {
        Eigen::CompleteOrthogonalDecomposition<Eigen::MatrixXd> cod(JScaled);
        cod.setThreshold(1e-10);
        xScaled = cod.solve(rhs);
    } else {
        xScaled = qr.solve(rhs);
    }
    if (!xScaled.allFinite())
        return Eigen::VectorXd::Zero(n);
    return (colScale.array() * xScaled.array()).matrix();
}

void recordKinematicPidStep(NativeMotionSystem& system, double timeSec)
{
    for (auto& rt : system.controllers) {
        double targetVal = 0.0;
        if (!rt.trajectory.isEmpty())
            targetVal = rt.trajectory.value("targetValue").toDouble(0.0);
        rt.lastTime = timeSec;
        rt.hasSample = true;
        rt.history.push_back({timeSec, targetVal, rt.lastFeedback, targetVal - rt.lastFeedback, 0.0});
    }
}

} // namespace

QString NativeKinematicReport::description() const
{
    return QStringLiteral("运动学与逆动力学序列分析完成：共 %1 个时间步（累计 %2 次位置装配迭代，单步峰值 %3 次），"
                          "机构广义速度维数 %4，约束雅可比秩 %5（剩余自由度 %6），"
                          "全程最大位置约束残差 %7，最大速度约束残差 %8%9。")
        .arg(stepCount)
        .arg(totalIterations)
        .arg(maxStepIterations)
        .arg(mechanicalDof)
        .arg(constraintRank)
        .arg(residualMobility)
        .arg(maxPositionResidual, 0, 'g', 8)
        .arg(maxVelocityResidual, 0, 'g', 8)
        .arg(inverseDynamicsSolved ? QStringLiteral("；已通过逆动力学同步反求关节支反力与驱动载荷") : QString());
}

NativeKinematicReport solveKinematicNativeMotion(NativeMotionSystem& system,
                                                 const QJsonObject& scenario,
                                                 double durationSec,
                                                 double stepSizeSec,
                                                 const SolverCallbacks& callbacks,
                                                 const std::function<void(double, int)>& onStepAccepted)
{
    return solveScheduledKinematicNativeMotion(system, scenario, durationSec, stepSizeSec,
                                               callbacks, onStepAccepted, {});
}

NativeKinematicReport solveScheduledKinematicNativeMotion(
    NativeMotionSystem& system, const QJsonObject& scenario, double durationSec, double stepSizeSec,
    const SolverCallbacks& callbacks, const std::function<void(double, int)>& onStepAccepted,
    const std::function<double(double, double)>& nextFrame)
{
    if (!std::isfinite(durationSec) || durationSec <= 0.0)
        failKinematic(QStringLiteral("运动学分析总时间必须为正有限数。"));
    if (!std::isfinite(stepSizeSec) || stepSizeSec <= 0.0)
        failKinematic(QStringLiteral("运动学分析步长必须为正有限数。"));

    const int nx = system.GetNcoords_x();
    const int nv = system.GetNcoords_v();
    const int maxPosIters = std::clamp(scenario.value("positionAssemblyIterations").toInt(50), 15, 200);
    const double userTolerance = std::clamp(scenario.value("staticConstraintTolerance").toDouble(1e-7), 1e-12, 1e-3);
    const bool sequenced = scenario.value("sequenceEnabled").toBool();
    const double posTol = sequenced ? std::min(userTolerance, sequencePositionTolerance) : userTolerance;

    const KinematicDofMap dofMap = KinematicDofMap::build(system);
    const int nMech = static_cast<int>(dofMap.mechCols.size());

    for (auto& rt : system.controllers) {
        rt.history.clear();
        rt.hasSample = false;
        rt.hasAngle = false;
        rt.integral = 0.0;
    }

    NativeOutputSchedule schedule;
    QString scheduleError;
    if (!schedule.read(scenario,durationSec,stepSizeSec,scheduleError)) failKinematic(scheduleError);
    const double rawSteps = durationSec / stepSizeSec;
    const int numSteps = !schedule.frames.empty()?int(schedule.frames.size())-1:std::max(
        1, static_cast<int>(std::ceil(rawSteps - 32.0 * std::numeric_limits<double>::epsilon() * std::max(1.0, rawSteps))));

    NativeKinematicReport report;
    report.mechanicalDof = nMech;

    motion::MotionState prevX(nx, &system);
    motion::MotionStateDelta prevV(nv, &system);
    motion::MotionStateDelta prevA(nv, &system);
    prevX.setZero(nx, &system);
    prevV.setZero(nv, &system);
    prevA.setZero(nv, &system);
    {
        double tInit = 0.0;
        system.StateGather(prevX, prevV, tInit);
    }

    double lastTime = 0.0;

    // 事件可以在两输出帧之间插入求解点。只有到达原目标时才移动输出序号。
    int outputIdx = 0;
    for (int stepIdx = 0; outputIdx <= numSteps; ++stepIdx) {
        if (callbacks.stopRequested && callbacks.stopRequested())
            throw NativeStaticCancelled{};

        const double target = !schedule.frames.empty()?schedule.frames[outputIdx]:
            (outputIdx == numSteps)?durationSec:std::min(durationSec,outputIdx*stepSizeSec);
        const double t = (stepIdx > 0 && nextFrame) ? nextFrame(lastTime, target) : target;
        if (stepIdx > 0 && (!std::isfinite(t) || t <= lastTime || t > target))
            failKinematic(QStringLiteral("运动学时间无法继续推进，请检查方案步长和条件采样上限。"));
        if (t == target)
            ++outputIdx;

        motion::MotionState curX = prevX;
        motion::MotionStateDelta curV = prevV;

        // 1) 时间推进预测：对速度驱动器使用 Simpson 精确积分更新辅助角/线位移槽，对机械坐标按二阶泰勒切线预测初值
        if (stepIdx > 0 && nv > 0) {
            const double dt = t - lastTime;
            for (const auto& sm : dofMap.speedMotors) {
                const double f0 = sm.speedFunc->Get_y(lastTime);
                const double fm = sm.speedFunc->Get_y(0.5 * (lastTime + t));
                const double f1 = sm.speedFunc->Get_y(t);
                curV(sm.offsetV) += (dt / 6.0) * (f0 + 4.0 * fm + f1);
            }

            motion::MotionStateDelta dvPred;
            dvPred.setZero(nv, &system);
            for (int j : dofMap.mechCols)
                dvPred(j) = prevV(j) * dt + 0.5 * prevA(j) * dt * dt;

            motion::MotionState xPred(nx, &system);
            xPred.setZero(nx, &system);
            system.StateIncrement(xPred, prevX, dvPred);
            curX = xPred;
        }

        system.StateScatter(curX, curV, t, true);

        // 2) 非线性位置约束 Newton-Raphson 精确几何装配：\Phi(q_k, t_k) = 0
        int usedIters = 0;
        double stepPosErr = 0.0;
        Eigen::MatrixXd JMech;
        std::vector<int> biRows;

        for (int iter = 0; iter < maxPosIters; ++iter) {
            extractActiveBilateralJacobian(system, dofMap, JMech, biRows);
            const int nc = system.GetNconstr();
            const int mBi = static_cast<int>(biRows.size());
            if (nc <= 0 || mBi == 0 || nMech == 0) {
                stepPosErr = 0.0;
                break;
            }

            motion::MotionVectorDynamic<> cFull = motion::MotionVectorDynamic<>::Zero(nc);
            system.LoadConstraint_C(cFull, 1.0, false);
            Eigen::VectorXd cBi(mBi);
            for (int r = 0; r < mBi; ++r)
                cBi(r) = cFull(biRows[static_cast<std::size_t>(r)]);

            stepPosErr = cBi.lpNorm<Eigen::Infinity>();
            if (!std::isfinite(stepPosErr))
                failKinematic(QStringLiteral("运动学位置装配在 t=%1 s 出现非有限约束残差。").arg(t, 0, 'g', 8));

            const Eigen::VectorXd normalGrad = JMech.transpose() * cBi;
            const double jScale = std::max(1.0, JMech.lpNorm<Eigen::Infinity>());
            const double normalErr = normalGrad.size() > 0 ? (normalGrad.lpNorm<Eigen::Infinity>() / jScale) : 0.0;
            if (stepPosErr <= posTol || (!sequenced && stepPosErr <= 1e-3 && normalErr <= 1e-10))
                break;

            int rankNow = 0;
            const Eigen::VectorXd dqMech = solveMinimumNormQr(JMech, -cBi, &rankNow);
            if (stepIdx == 0 && iter == 0) {
                report.constraintRank = rankNow;
                report.residualMobility = std::max(0, nMech - rankNow);
            }
            if (dqMech.lpNorm<Eigen::Infinity>() <= 1e-13)
                break;

            // 回溯阻尼线搜索，防止大步长旋转或近死点位置超调发散
            const motion::MotionState baseX = curX;
            double alpha = 1.0;
            bool acceptedLine = false;
            for (int ls = 0; ls < 5; ++ls) {
                motion::MotionStateDelta deltaFull;
                deltaFull.setZero(nv, &system);
                for (int k = 0; k < nMech; ++k)
                    deltaFull(dofMap.mechCols[static_cast<std::size_t>(k)]) = alpha * dqMech(k);

                motion::MotionState trialX(nx, &system);
                trialX.setZero(nx, &system);
                system.StateIncrement(trialX, baseX, deltaFull);
                system.StateScatter(trialX, curV, t, true);

                motion::MotionVectorDynamic<> cTrialFull = motion::MotionVectorDynamic<>::Zero(system.GetNconstr());
                system.LoadConstraint_C(cTrialFull, 1.0, false);
                double trialErr = 0.0;
                for (int r = 0; r < mBi; ++r) {
                    const int roff = biRows[static_cast<std::size_t>(r)];
                    if (roff < cTrialFull.size())
                        trialErr = std::max(trialErr, std::abs(cTrialFull(roff)));
                }
                if (std::isfinite(trialErr) && (trialErr < stepPosErr || ls == 4)) {
                    curX = trialX;
                    stepPosErr = trialErr;
                    acceptedLine = true;
                    break;
                }
                alpha *= 0.5;
            }
            ++usedIters;
            if (!acceptedLine) {
                system.StateScatter(baseX, curV, t, true);
                break;
            }
        }

        if (stepPosErr > std::max(1e-2, 1e3 * posTol)) {
            failKinematic(QStringLiteral("运动学几何位置装配在 t=%1 s 未能闭合（最大约束残差 %2 > 许用阈值），"
                                         "请检查驱动行程是否越过机构几何死点或存在矛盾过约束。")
                              .arg(t, 0, 'g', 8)
                              .arg(stepPosErr, 0, 'g', 8));
        }

        // 3) 一阶运动学速度精确解析：\Phi_q \dot{q}_k = -\Phi_t
        extractActiveBilateralJacobian(system, dofMap, JMech, biRows);
        if (stepIdx == 0 && report.constraintRank == 0 && JMech.rows() > 0 && nMech > 0) {
            Eigen::ColPivHouseholderQR<Eigen::MatrixXd> qr0(JMech);
            qr0.setThreshold(1e-10);
            report.constraintRank = static_cast<int>(qr0.rank());
            report.residualMobility = std::max(0, nMech - report.constraintRank);
        }

        double stepVelErr = 0.0;
        if (!biRows.empty() && nMech > 0) {
            const int nc = system.GetNconstr();
            const int mBi = static_cast<int>(biRows.size());
            motion::MotionVectorDynamic<> ctFull = motion::MotionVectorDynamic<>::Zero(nc);
            system.LoadConstraint_Ct(ctFull, 1.0);

            Eigen::VectorXd ctBi(mBi);
            Eigen::VectorXd vMechPred(nMech);
            for (int r = 0; r < mBi; ++r)
                ctBi(r) = ctFull(biRows[static_cast<std::size_t>(r)]);
            for (int k = 0; k < nMech; ++k) {
                const int col = dofMap.mechCols[static_cast<std::size_t>(k)];
                const double dt = (stepIdx > 0) ? (t - lastTime) : 0.0;
                vMechPred(k) = (stepIdx > 0) ? (prevV(col) + prevA(col) * dt) : curV(col);
            }

            // 以预测速度为基准求最小范数速度修正，保证欠驱动方向连续光滑，全驱动机构精确唯一
            const Eigen::VectorXd velViolation = ctBi + JMech * vMechPred;
            const Eigen::VectorXd dvMech = solveMinimumNormQr(JMech, -velViolation);
            const Eigen::VectorXd vMechSolved = vMechPred + dvMech;
            for (int k = 0; k < nMech; ++k)
                curV(dofMap.mechCols[static_cast<std::size_t>(k)]) = vMechSolved(k);

            stepVelErr = (ctBi + JMech * vMechSolved).lpNorm<Eigen::Infinity>();
        }
        system.StateScatter(curX, curV, t, true);

        // 4) 二阶运动学加速度与逆动力学拉格朗日乘子反求：
        //    利用内核精确 KKT 加速度/反力求解器计算 \ddot{q}_k 及关节支反力、驱动所需力/力矩 \lambda_k
        motion::MotionStateDelta solvedA;
        solvedA.setZero(nv, &system);
        bool stepInvDynOk = false;
        try {
            system.InvalidateInitialAcceleration();
            system.InitializeInitialAcceleration();
            if (system.GetInitialAccelerationStatus() == motion::MotionSystem::InitialAccelerationStatus::READY) {
                system.StateGatherAcceleration(solvedA);
                stepInvDynOk = solvedA.allFinite();
            }
        } catch (...) {
            stepInvDynOk = false;
        }

        if (!stepInvDynOk) {
            // 含单边接触/摩擦或冗余奇异时的稳健差分加速度 + 最小二乘逆动力学兜底：\Phi_q^T \lambda = F_{ext} - M \ddot{q}
            if (stepIdx > 0 && (t - lastTime) > 1e-12) {
                const double invDt = 1.0 / (t - lastTime);
                for (int j : dofMap.mechCols)
                    solvedA(j) = (curV(j) - prevV(j)) * invDt;
            }
            system.StateScatter(curX, curV, t, true);
            system.StateScatterAcceleration(solvedA);

            const int nc = system.GetNconstr();
            if (nc > 0 && !biRows.empty() && nMech > 0) {
                motion::MotionVectorDynamic<> fExt = motion::MotionVectorDynamic<>::Zero(nv);
                motion::MotionVectorDynamic<> mAcc = motion::MotionVectorDynamic<>::Zero(nv);
                system.LoadResidual_F(fExt, 1.0);
                system.LoadResidual_Mv(mAcc, solvedA, 1.0);
                Eigen::VectorXd rhsMech(nMech);
                for (int k = 0; k < nMech; ++k) {
                    const int col = dofMap.mechCols[static_cast<std::size_t>(k)];
                    rhsMech(k) = fExt(col) - mAcc(col);
                }
                const Eigen::VectorXd lambdaBi = solveMinimumNormQr(JMech.transpose(), rhsMech);
                motion::MotionVectorDynamic<> lambdaFull = motion::MotionVectorDynamic<>::Zero(nc);
                for (int r = 0; r < static_cast<int>(biRows.size()) && r < lambdaBi.size(); ++r)
                    lambdaFull(biRows[static_cast<std::size_t>(r)]) = lambdaBi(r);
                system.StateScatterReactions(lambdaFull);
            }
            system.Update(t, false);
            system.markAccelerationReadyForRecord();
        }

        recordKinematicPidStep(system, t);

        prevX = curX;
        prevV = curV;
        prevA = solvedA;
        lastTime = t;

        ++report.stepCount;
        report.totalIterations += usedIters;
        report.maxStepIterations = std::max(report.maxStepIterations, usedIters);
        report.maxPositionResidual = std::max(report.maxPositionResidual, stepPosErr);
        report.maxVelocityResidual = std::max(report.maxVelocityResidual, stepVelErr);

        if (onStepAccepted)
            onStepAccepted(t, stepIdx);
        if (callbacks.progress)
            callbacks.progress(std::clamp(t / durationSec, 0.0, 1.0));
    }

    return report;
}

} // namespace MotionOcc
