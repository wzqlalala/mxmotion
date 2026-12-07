#ifndef MOTION_FLEXBODYBUILDER_H
#define MOTION_FLEXBODYBUILDER_H

#include "motion/modal/ApiModal.h"
#include "motion/modal/ModalAssembly.h"

#include <memory>
#include <vector>

namespace motion {
namespace modal {

/// Parameters to build one flexible body from raw tetrahedral mesh data (path A:
/// mesh + material + attachment points, everything computed inside the engine).
struct MotionApiModal MotionFlexBodyParams {
    // --- mesh (mandatory) ---
    std::vector<double> node_coords;   ///< 3*N flattened node coordinates; use one consistent unit system (native GUI: mm, kg, s)
    std::vector<int> tet_node_ids;     ///< 4*T flattened node indices of linear tetra4 elements

    // --- material (mandatory) ---
    double young_modulus = 0;          ///< E [force/length^2]; Pa in SI, mN/mm^2 in the native GUI
    double poisson_ratio = 0;          ///< nu
    double density = 0;                ///< rho [mass/length^3]; kg/m^3 in SI, kg/mm^3 in the native GUI

    // --- reduction (mandatory) ---
    int n_modes = 6;                   ///< number of modal coordinates to keep

    /// Keep all tetrahedral degrees of freedom for dynamics. Independent
    /// interfaces then couple through the actual corotational finite elements,
    /// not the small-rotation reference matrices of the CMS implementation.
    /// A clamped modal basis is still computed for inspection, but is NOT used
    /// as a dynamic state or presented as modal coordinate history.
    bool full_fem_dynamics = false;
    bool inspection_only = false;     ///< free-free eigenbasis without creating a transient CMS body

    // --- attachment (optional, one interface body per attach group) ---
    /// External interface bodies (recommended: pass the target rigid body itself, so its
    /// joints stay valid). When provided, attach groups weld nodes to THESE bodies instead
    /// of creating new ones, and the original body is NOT removed from the system.
    std::vector<std::shared_ptr<MotionBody>> external_interfaces;

    /// Each entry: node indices welded to one boundary "interface" rigid body (RBE2-like:
    /// the patch nodes follow the body exactly; joints/forces from the rest of the model
    /// act on that body). Leave empty for a fully floating flexible body.
    std::vector<std::vector<int>> attach_groups;

    // --- damping / mode cutoff（GUI AutoFlex 面板直通） ---
    /// 0=none, 1=per-mode ratio (modal_damping_ratio), 2=Rayleigh(rayleigh_alpha/beta)。
    /// 对齐 GUI 的 FlexDampingType 枚举值。
    int damping_type = 2;
    double modal_damping_ratio = 0.02;   ///< damping_type==1 时各阶阻尼比 ζ
    /// Rayleigh R = α·M + β·K。默认 (10, 2e-4)：16.5Hz 低阶模态合计 ~6% 阻尼——
    /// 机构耦合下约束线性化的微小能量注入需要这个量级压制（曲柄摇杆柔性连杆验证值）
    double rayleigh_alpha = 10.0;
    double rayleigh_beta = 2.0e-4;
    /// >0：丢弃高于该频率的模态（缩减基在 SetupModalData 前截断）；<=0 不截断
    double freq_cutoff_hz = 0.0;
    /// 是否启用残余矢量模态分析模式（Residual Vector Modes）：在固定界面主模态基础上增广静力残余柔度模态
    bool include_residual_vectors = false;
};

/// Result of a flexible body build.
struct MotionApiModal MotionFlexBodyResult {
    std::shared_ptr<MotionModalAssembly> assembly;  ///< already added; reduced_dynamics distinguishes CMS from the full FEM assembly
    std::vector<std::shared_ptr<MotionBody>> interface_bodies;  ///< one boundary body per attach group, in order
    int n_mesh_nodes = 0;
    int n_mesh_elements = 0;
    int n_modes = 0;
    int n_residual_modes = 0;          ///< 末尾包含的残余矢量模态阶数（0 表示常规纯模态模式）
    //【刚柔耦合】渲染/导出所需数据，引擎 DLL 内收集（跨 DLL dynamic_cast 不可靠，已实测失败丢节点）
    std::vector<double> node_x0;       ///< 3N 参考节点坐标（与 Psi internal 行同序）
    std::vector<int> surface_tris;     ///< 3M 边界面三角（节点局部索引）
    std::vector<double> psi_internal;  ///< N x (6K+m) 行优先，Psi 的 internal 行
    bool reduced_dynamics = true;
    std::vector<double> mode_frequencies_hz;  ///< actual inspection/reduction basis, no padded modes
};

/// Build a flexible body and add it to the system:
/// 1. mesh (tetra4 corotational + isotropic elastic material) as INTERNAL of a MotionModalAssembly;
/// 2. for each attach group: a lightweight boundary "interface" body placed at the group centroid,
///    welded to every group node through MotionLinkPointFrame constraints (internal links);
///    their effect is eliminated exactly by the Herting reduction, and post-reduction they
///    keep the interface bodies attached to the reduced mesh.
/// With full_fem_dynamics, the actual nodes and point-frame constraints remain
/// active. The clamped basis is inspection metadata, not the dynamic state.
/// With inspection_only and no attachment, compute free-free modes only; this
/// does not make a disconnected original rigid body a coupled flexible body.
/// Returns {}; on empty/invalid input throws MotionException.
MotionApiModal MotionFlexBodyResult BuildFlexBody(MotionSystem& system, const MotionFlexBodyParams& params);

struct MotionApiModal TetraResidualModeOutput {
    std::vector<double> frequencies_hz;    ///< 增广残余矢量模态等效频率 [Hz]
    std::vector<double> shapes_row_major;  ///< 3N x r' 行优先节点位移振型（关于质量矩阵单位归一化，附着节点处严格为 0）
    std::vector<double> lumped_node_mass;  ///< N 节点集总质量（供 MNF INVAR3/4/8 惯性耦合积分使用）
};

/// 针对独立接口/外部缩减基，在原始四面体有限元网格 (M_II, K_II) 上计算与既有振型空间 M-正交的静力残余矢量模态。
MotionApiModal bool ComputeTetraResidualVectorModes(
    const std::vector<double>& node_coords,
    const std::vector<int>& tet_node_ids,
    double young_modulus,
    double poisson_ratio,
    double density,
    const std::vector<int>& clamped_nodes,
    const std::vector<double>& existing_shapes_row_major,
    int n_existing_modes,
    TetraResidualModeOutput& out_residual,
    int max_residual_modes = 6);

}  // end namespace modal
}  // end namespace motion

#endif
