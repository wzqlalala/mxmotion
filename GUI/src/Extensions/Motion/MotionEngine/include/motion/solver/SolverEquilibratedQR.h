#ifndef MOTION_SOLVER_EQUILIBRATED_QR_H
#define MOTION_SOLVER_EQUILIBRATED_QR_H

#include <cstddef>
#include <cstdint>
#include <vector>

#include "motion/core/ApiCE.h"
#include "motion/solver/DirectSolverLS.h"
#include "motion/solver/KblockGeneric.h"

#include <Eigen/QR>
#include <Eigen/SparseCholesky>
#include <Eigen/SparseLU>
#include <Eigen/SparseQR>

namespace motion {

class MotionSystem;

/// 双边 Ruiz 平衡缩放 QR 求解器（含小维稠密 COD-QR、共回转大维稀疏鞍点阵 SimplicialLDLT/LU 舒尔补、
/// 稀疏模板一次性锁定以及平衡缩放稀疏 QR 兜底）。
class MotionApi MotionSolverEquilibratedQR : public MotionSolverSparseQR {
  public:
    explicit MotionSolverEquilibratedQR(const MotionSystem* sys = nullptr, bool enable_schur = true);

    void SetSystem(const MotionSystem* sys) { m_system = sys; }
    void SetEnableSchur(bool enable) { m_enableSchur = enable; }

    bool Setup(MotionSystemDescriptor& sysd) override;

  protected:
    bool FactorizeMatrix() override;
    bool SolveSystem() override;

  private:
    struct DestSlot {
        std::uint8_t block = 0;
        int offset = 0;
    };

    static bool SamePattern(const Eigen::SparseMatrix<double>& mat,
                            const std::vector<int>& outer,
                            const std::vector<int>& inner);
    static void SavePattern(const Eigen::SparseMatrix<double>& mat,
                            std::vector<int>& outer,
                            std::vector<int>& inner);
    static bool SameRowMajorPattern(const MotionSparseMatrix& mat,
                                    const std::vector<int>& outer,
                                    const std::vector<int>& inner);

    bool TryFactorizeSchur(Eigen::Index nv, Eigen::Index nc);
    bool FactorizeQrFallback();

    const MotionSystem* m_system = nullptr;
    bool m_enableSchur = true;
    int m_setupDim = -1;
    std::size_t m_setupKBlocks = 0;
    int m_sameConfigCalls = 0;
    bool m_patternLocked = false;
    bool m_useSchur = false;
    bool m_schurUseLu = false;
    bool m_ldltPatternSymmetric = true;
    bool m_luAnalyzed = false;
    Eigen::Index m_nv = 0, m_nc = 0;
    Eigen::Index m_cachedNv = -1, m_cachedNc = -1;
    std::vector<Eigen::Index> m_idx1, m_idx2;
    std::vector<int> m_aOuter, m_aInner;
    std::vector<DestSlot> m_aDest;
    Eigen::SparseMatrix<double> m_H, m_C;
    Eigen::MatrixXd m_denseB, m_D, m_U;
    Eigen::SimplicialLDLT<Eigen::SparseMatrix<double>> m_ldlt;
    Eigen::SparseLU<Eigen::SparseMatrix<double>> m_hLu;
    Eigen::ColPivHouseholderQR<Eigen::MatrixXd> m_schurQr;

    Eigen::VectorXd m_scale, m_factors;
    bool m_useDenseQr = false;
    Eigen::MatrixXd m_denseScaled;
    Eigen::CompleteOrthogonalDecomposition<Eigen::MatrixXd> m_denseQr;
    Eigen::SparseQR<Eigen::SparseMatrix<double>, Eigen::COLAMDOrdering<int>> m_qr;
    std::vector<int> m_qrOuter, m_qrInner;
};

/// 柔性体模态切线复用 QR 求解器（缓存通用 Kblock 并锁定一般姿态稀疏模板）。
class MotionApi MotionSolverModalTangentQR : public MotionSolverSparseQR {
  public:
    enum class Action { None, Save, Reuse };

    explicit MotionSolverModalTangentQR(MotionKblockGeneric& block);

    void ResetPatternLock();
    bool Setup(MotionSystemDescriptor& descriptor) override;

    MotionKblockGeneric& tangent;
    Eigen::MatrixXd saved;
    Action action = Action::None;

  private:
    int m_setupDim = -1;
    std::size_t m_setupKBlocks = 0;
    int m_hhtCalls = 0;
    bool m_patternLocked = false;
};

}  // namespace motion

#endif
