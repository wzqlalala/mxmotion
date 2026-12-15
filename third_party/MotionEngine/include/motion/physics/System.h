#ifndef MOTION_SYSTEM_H
#define MOTION_SYSTEM_H

#include <cfloat>
#include <memory>
#include <cstdlib>
#include <cmath>
#include <cstring>
#include <iostream>
#include <list>
#include <functional>
#include <atomic>
#include <array>

#include "motion/core/Global.h"
#include "motion/core/Log.h"
#include "motion/core/Math.h"
#include "motion/core/Timer.h"
#include "motion/collision/CollisionSystem.h"
#include "motion/utils/OpenMP.h"
#include "motion/physics/Assembly.h"
#include "motion/physics/LinkMate.h"
#include "motion/physics/LinkGear.h"
#include "motion/physics/LinkRackpinion.h"
#include "motion/physics/LinkCurveOnCurve.h"
#include "motion/physics/LinkCable.h"
#include "motion/physics/ContactContainer.h"
#include "motion/physics/SystemExtensions.h"
#include "motion/solver/SystemDescriptor.h"
#include "motion/solver/KblockGeneric.h"
#include "motion/solver/Solver.h"
#include "motion/timestepper/AssemblyAnalysis.h"
#include "motion/timestepper/Integrable.h"
#include "motion/timestepper/Timestepper.h"
#include "motion/timestepper/TimestepperHHT.h"
#include "motion/timestepper/StaticAnalysis.h"
#include "../timestepper/Timestepper.h"

namespace motion
{

using ProgressCallback = std::function<void(double current_time, double total_time, double progress)>;

struct ADMForce
{
    std::string id;

    std::string ref_marker;

    MotionVector<> direction;

    double magnitude = 0;

    /// 力幅值的时间函数表达式（非空时覆盖 magnitude，作 MotionForce 调制）
    std::string force_function;
};

struct ADMTorque
{
    std::string id;

    std::string ref_marker;

    MotionVector<> direction;

    double magnitude = 0;

    /// 力矩幅值的时间函数表达式（非空时覆盖 magnitude，作调制）
    std::string force_function;
};


struct ADMScalarForce
{
    std::string id;

    std::string marker_I;
    std::string marker_J;

    /// Direction mode: 0 = line, 1 = fixed abs, 2 = fixed local A, 3 = fixed local B
    int direction_mode = 0;

    /// Fixed direction vector (used when direction_mode != 0).
    MotionVector<> direction;

    /// Constant force magnitude (used when no function is specified).
    double magnitude = 0;

    /// Generic force function expression (optional).
    std::string force_function;

    /// If true, only body B receives the force.
    bool action_only = false;

    /// Adams受力规则
    /// 解析adm文件的标量力时，如果存在actiononly，则marker_I表示作用对象，marker_J表示作用方向
    bool from_adams_sforce = false;
};

/// UG/NX 三点力：应用点（marker_I 施加位置）+ 方向参考两点（origin→target 连线定方向）。
/// 方向参考点可挂任意体（含大地 marker），与作用点完全独立。
struct ADMThreePointForce
{
    std::string id;

    std::string marker_I;            ///< 应用点（力施加位置，动作体）
    std::string marker_origin;       ///< 出发点（方向连线起点）
    std::string marker_target;       ///< 目标点（方向连线终点）

    /// Constant force magnitude (used when no function is specified).
    double magnitude = 0;

    /// Generic force function expression (optional).
    std::string force_function;
};

/// UG/NX 三点力矩：应用点（marker_I 施加位置）+ 轴参考两点（origin→target 连线定轴）。
struct ADMThreePointTorque
{
    std::string id;

    std::string marker_I;            ///< 应用点（力矩施加位置，动作体）
    std::string marker_origin;       ///< 出发点（轴连线起点）
    std::string marker_target;       ///< 目标点（轴连线终点）

    /// Constant torque magnitude (used when no function is specified).
    double magnitude = 0;

    /// Generic torque function expression (optional).
    std::string torque_function;
};

struct ADMScalarTorque
{
    std::string id;

    std::string marker_I;
    std::string marker_J;

    /// Axis mode: 0 = line, 1 = fixed abs, 2 = fixed local A, 3 = fixed local B
    int axis_mode = 0;

    /// Fixed axis vector (used when axis_mode != 0).
    MotionVector<> axis;

    /// Constant torque magnitude (used when no function is specified).
    double magnitude = 0;

    /// Generic torque function expression (optional).
    std::string torque_function;

    /// If true, only body B receives the torque.
    bool action_only = false;
};

// 场力元：矩阵按 [行][列] 保存，数值沿用模型的一致单位。
struct ADMFieldElement
{
    std::string id;
    std::string marker_I;
    std::string marker_J;
    std::vector<std::vector<double>> matrix = std::vector<std::vector<double>>(6, std::vector<double>(6, 0.0));
    std::vector<std::vector<double>> damping_matrix = std::vector<std::vector<double>>(6, std::vector<double>(6, 0.0));
    double cratio = 0.0;
    double length[6] = {};
    double force[6] = {};
    bool has_K = false;
    bool has_C = false;
    bool has_cratio = false;
    std::string Formulation = "LINEAR";
    double length_tol = 1.0e-5;
};


struct adams_part_struct
{
    bool fixed;                // Fixed to ground
    double mass;               // Part mass
    std::string cm_marker_id;  // COM marker
    double loc[3];             // Location of part in global frame
    double rot[3];             // Orientation of part in global frame
    double inertia[6];         // Moments of inertia
    double vel[3];             // Initial linear velocity in global frame
    double omega[3] = { 0.0, 0.0, 0.0 };  // Initial angular velocity in global frame (rad/s)
};

    // 柔性体
struct adams_flex_struct : adams_part_struct
{
    std::vector<std::string> Matrices;
    std::string mnf_file;
    // 显式开关依次对应 INVAR1～INVAR9；省略字段时仅关闭 INVAR5、INVAR9。
    bool has_invariants = false;
    std::array<bool, 9> invariants{{true, true, true, true, false, true, true, true, false}};
    bool has_cratio = false;  // 是否显式指定模态阻尼比
    double cratio = 0.0;      // 常数模态阻尼比
};

struct adams_matrix
{
    std::string file;   //文件名
    std::string name;   //矩阵名称
    Eigen::Matrix<double, Eigen::Dynamic, Eigen::Dynamic> data;
};


struct adams_joint_struct {
    virtual ~adams_joint_struct() = default;

    std::string id;
    std::string type;
    std::string marker_I;
    std::string marker_J;

    // =========================================================
    // 摩擦参数
    // =========================================================

    bool has_friction = false;

    double mu_static = 0.0;
    double mu_kinetic = 0.0;
    double viscous_friction = 0.0;

    // 旋转摩擦力矩的等效半径。
    // 平移副一般不使用该参数。
    double friction_radius = 0.0;

    // Explicit bounded joint-friction constraints. Supported by the PSOR +
    // linearized implicit Euler path; false preserves the legacy force model.
    bool use_stiction_constraint = false;

    // =========================================================
    // 运动副限位
    // =========================================================

    bool has_limit = false;
    // 点在面上副：基本体侧离散曲面（marker_J 宿主体局部坐标，与接触网格同约定）
    bool has_surface = false;
    std::vector<double> surface_nodes;   // N*3 连续坐标
    std::vector<int> surface_elems;      // M*3 三角形顶点索引
    std::vector<int> surface_boundary_edges; // K*2 外轮廓边顶点索引（GUI 共面凸包求出；空则引擎按共享计数推算）
    std::vector<double> surface_boundary_inward; // K*3 每条边界边的内向单位向量（世界系；GUI 按局部内侧判定算出）

    // 点在线上副：基本体侧离散曲线折线（marker_J 宿主体局部坐标，与 surface 同约定）
    bool has_curve = false;
    std::vector<double> curve_nodes;     // N*3 连续坐标（按曲线走向串接的折线顶点，至少 2 点）

    // 线在线上副（CVCV）：两侧精确曲线采样表（点/切向/曲率/参数速度，10 分量/点）
    bool has_curve_pair = false;
    std::vector<double> curve_nodes_I;   // N*3 连续坐标（动作体曲线折线顶点）
    std::vector<double> curve_nodes_J;   // N*3 连续坐标（基本体曲线折线顶点）
    std::vector<double> curve_samples_I; // N*10 (px py pz tx ty tz kx ky kz w)
    std::vector<double> curve_samples_J;
    bool curve_I_closed = false;         // I 侧曲线是否闭合（闭环边）
    bool curve_J_closed = false;         // J 侧曲线是否闭合
    bool allow_sliding = false;          // Slide: 5 equations + 2 curve coordinates; Roll: 6 + 2.

    // 是否分别启用下限和上限
    bool lower_limit_enabled = false;
    bool upper_limit_enabled = false;

    // 旋转副：内部统一使用 rad
    // 平移副：使用求解器内部长度单位，例如 m 或 mm
    double lower_limit = 0.0;
    double upper_limit = 0.0;

    // false：
    //   上下限位置使用单边硬约束；
    //   如果 cushion > 0，还可以在硬限位前增加弹簧阻尼缓冲。
    //
    // true：
    //   不启用刚性单边约束，只使用弹簧阻尼惩罚力。
    bool limit_penalty_only = false;

    // 缓冲区宽度
    // 旋转副：rad
    // 平移副：内部长度单位
    double lower_limit_cushion = 0.0;
    double upper_limit_cushion = 0.0;

    // 下限和上限的弹簧刚度
    //
    // 旋转副：
    //   force_unit * length_unit / rad (no implicit SI conversion)
    //
    // 平移副：
    //   force_unit / length_unit
    double lower_limit_stiffness = 0.0;
    double upper_limit_stiffness = 0.0;

    // 下限和上限的阻尼
    //
    // 旋转副：
    //   force_unit * length_unit * time_unit / rad
    //
    // 平移副：
    //   force_unit * time_unit / length_unit
    double lower_limit_damping = 0.0;
    double upper_limit_damping = 0.0;
};

// 万向节专用输入数据。
// 两根轴线均使用绝对坐标方向；十字销方向由 I/J Marker 的 REULER 提供。
struct adams_universal_joint_struct : public adams_joint_struct
{
    MotionVector<> axial_I = VNULL;
    MotionVector<> axial_J = VNULL;

    bool has_axial_I = false;
    bool has_axial_J = false;
};

// 齿轮齿条副专用定义。
// 对应 MotionLinkRackpinion 的物理参数：小齿轮分度圆半径 R、压力角 alpha、
// 螺旋角 beta、初始啮合相位 phase，以及是否强制保持相位的 checkphase。
struct adams_rackpin_joint_struct : public adams_joint_struct
{
    double R = 0.1;        ///< 小齿轮分度圆半径（primitive radius）
    double alpha = 0.0;    ///< 压力角（pressure angle，弧度）
    double beta = 0.0;     ///< 螺旋角（helix angle，弧度）
    double phase = 0.0;    ///< 初始啮合相位（mounting phase，弧度）
    bool checkphase = false;  ///< 是否强制保持啮合相位
    bool has_R = false;    ///< 输入文件是否显式给出半径
};

// 3D 齿轮副专用定义。
// 对应 MotionLinkGear 的物理参数：传动比 tau（取正值）、压力角 alpha、
// 螺旋角 beta、初始相位 phase、内啮合 epicyclic、是否强制保持相位 checkphase。
// 传动比可通过齿数 Z1/Z2 或半径 R1/R2 计算，或直接给出 RATIO。
struct adams_gear_joint_struct : public adams_joint_struct
{
    double tau = 1.0;      ///< 传动比（|Z1/Z2| = |R1/R2|，取正值）
    double alpha = 0.0;    ///< 压力角（弧度）
    double beta = 0.0;     ///< 螺旋角（弧度）
    double phase = 0.0;    ///< 初始啮合相位（弧度）
    bool epicyclic = false;   ///< 是否为内啮合（行星齿轮）
    bool checkphase = false;  ///< 是否强制保持啮合相位

    double z1 = 0.0;     ///< 第一个齿轮齿数
    double z2 = 0.0;     ///< 第二个齿轮齿数
    double r1 = 0.0;     ///< 第一个齿轮分度圆半径
    double r2 = 0.0;     ///< 第二个齿轮分度圆半径
    bool has_z1 = false; ///< 是否给出 z1
    bool has_z2 = false; ///< 是否给出 z2
    bool has_r1 = false; ///< 是否给出 r1
    bool has_r2 = false; ///< 是否给出 r2
    bool has_tau = false; ///< 是否直接给出传动比
};

// 螺纹副专用定义。
// 对应 MotionLinkScrew 的物理参数：导程 pitch（每转前进距离，单位与模型一致）。
struct adams_screw_joint_struct : public adams_joint_struct
{
    double pitch = 0.05;   ///< 螺纹导程（lead / pitch，每转前进距离）
    bool has_pitch = false; ///< 输入文件是否显式给出导程
};

// 线缆耦合器：引用两个已有移动副的 ID，而不是两个 marker。
// (q2-q20) - ratio * (reverse ? -1 : 1) * (q1-q10) = 0。
struct adams_cable_joint_struct : public adams_joint_struct
{
    std::string joint_1;
    std::string joint_2;
    double ratio = 1.0;  ///< 有限非零有符号位移比；reverse 再额外乘以 -1。
    bool reverse = false;
};

struct adams_marker_struct
{
    enum class OrientationType { AXIS_DIRECTION, EULER_313 };

    std::string part_id;  // Attached part
    double loc[3];        // Location relative to part
    double rot[3];        // Axis direction or Z-X-Z Euler angles in radians

    //柔性体
    std::string flex_id;    //绑定的柔性体
    std::string node_id;    //柔性体内的节点编号

    // Container input defaults to a direction. ADM REULER records select EULER_313.
    OrientationType orientation_type = OrientationType::AXIS_DIRECTION;
};

struct adams_motion_struct
{
    std::string id;  // MOTION id (如 "04")

    // -------- ADAMS 显式语义 --------

    // 关联的 marker（ADAMS 原生语义）
    std::string marker_I;  // I = xxxx
    std::string marker_J;  // J = xxxx

    // 运动类型（只能二选一）
    bool is_rotation = false;     // ROTATION
    bool is_translation = false;  // TRANSLATION

    // 控制模式（只能二选一）
    bool is_speed = false;     // SPEED
    bool is_position = false;  // POSITION

    // -------- 函数 --------

    // 简单情况：常数
    double func_value = 0.0;

    // 通用情况：表达式（例如 10*SIN(2*PI*TIME)）
    std::string function_expr;

    // 表格驱动：时间-值表（严格递增），has_table 时优先于表达式/常数
    std::vector<double> x_table;
    std::vector<double> f_table;
    bool has_table = false;

    // 解析阶段不填，构建阶段再绑定
    std::string resolved_joint_id;  // ← 这是“推断出来的”
};

struct ADMSpring
{
    std::string id;

    std::string marker_I;
    std::string marker_J;

    std::string model_type; // 
    std::string dof_type; // 轴向（AXIAL）、扭转（TORSION）、marker点创建（MARKER）

    // 预紧力
    double pretesin = 0.0;

    // 线性参数
    double k = 0.0;
    double c_linear = 0.0;

    // 力位移曲线
    std::vector<double> x_table;
    std::vector<double> f_table;

    std::vector<double> v_table;
    std::vector<double> t_table;

    // 函数
    std::string force_function;

    // 阻尼函数独立
    std::string damping_function;
    // 自由长度
    double free_length = 0.0;
    // 安装长度
    double install_length = 0.0;
    // FLAGS
    bool has_table = false;
    bool has_function = false;
};

/// Massless, extensible two-point tension-only cable. All values use the
/// system's consistent units (e.g. mm, kg, s implies mN, not N).
/// Marker coordinates follow the existing initial-global input convention.
struct ADMTensionCable {
    std::string id;
    std::string marker_I;
    std::string marker_J;
    double free_length = 0.0;
    double stiffness = 0.0;
    double damping = 0.0;
    double engagement_width = 0.0;  ///< length; zero selects an abrupt engagement
};

/// Independent unilateral soft stop. s = dot(point_I - point_J, direction).
/// Compression = side * (s - stop_position); inactive for compression <= 0.
/// direction is supplied in INITIAL GLOBAL coordinates in every direction mode.
struct ADMSoftStop {
    std::string id;
    std::string marker_I;
    std::string marker_J;
    int direction_mode = 1;  ///< 1: global; 2: follows body I; 3: follows body J
    MotionVector<> direction = VECT_X;
    int side = 1;  ///< +1: upper stop; -1: lower stop
    double stop_position = 0.0;
    double stiffness = 0.0;  ///< force_unit / length_unit^exponent
    double exponent = 1.5;
    double damping = 0.0;    ///< force_unit * time_unit / length_unit
    double damping_depth = 0.0;  ///< compression at which full damping is active
    std::vector<double> x_table;  ///< nonnegative compression, starts at zero
    std::vector<double> f_table;  ///< nonnegative restoring force, starts at zero
    bool has_table = false;
};

// ADAMS BUSHING（衬套）参数结构：6 自由度黏弹性连接。
// 对应 UG(NX) 衬套的"常规(General)"类型（X/Y/Z 平移 + RX/RY/RZ 扭转），
struct adams_bushing_struct
{
    std::string id;

    std::string marker_I;
    std::string marker_J;

    // 刚度：K[0..2]=平移 X/Y/Z，K[3..5]=扭转 RX/RY/RZ（N/mm、N·mm/°）
    double K[6] = {0.0, 0.0, 0.0, 0.0, 0.0, 0.0};
    // 阻尼：C[0..2]=平移 X/Y/Z，C[3..5]=扭转 RX/RY/RZ
    double C[6] = {0.0, 0.0, 0.0, 0.0, 0.0, 0.0};

    // 预载：F0=平移预载力，T0=预载扭矩
    double F0[3] = {0.0, 0.0, 0.0};
    double T0[3] = {0.0, 0.0, 0.0};

    // 预位移（偏置）：X/Y/Z 三个位移量（无旋转量），即零力点相对参考的偏移
    double D0[3] = {0.0, 0.0, 0.0};

    bool has_K = false;
    bool has_C = false;
    bool has_F0 = false;
    bool has_T0 = false;
    bool has_D0 = false;
};

// ADAMS CONTACT（3D Contact）参数结构。
// 支持从 OBJ 文件（MESH_I/MESH_J）或内联数组（NODES_I/ELEMS_I 等）定义碰撞网格。
struct adams_contact_struct
{
    // Explicit legacy zero-force deadband, in model length units.  This is
    // not NX/Adams' damping ramp depth and does not cap penetration.
    double penetration_deadband = 0.0;
    // Explicit IMPACT opt-in. The damping reaches its full physical value at
    // max_penetration_depth; this does not authorize or cap penetration.
    bool use_impact_law = false;
    double exponent = 1.5;
    double max_penetration_depth = 0.0254;

    std::string id;

    std::string body_I;  // I = <part_name>
    std::string body_J;  // J = <part_name>

    // 网格文件路径（与内联数据二选一）
    std::string mesh_file_I;
    std::string mesh_file_J;
    bool has_mesh_file_I = false;
    bool has_mesh_file_J = false;

    // 内联网格数据（xyzxyz...）
    std::vector<double> nodes_I;
    std::vector<double> nodes_J;
    std::vector<int> elems_I;
    std::vector<int> elems_J;
    bool has_nodes_I = false;
    bool has_nodes_J = false;
    bool has_elems_I = false;
    bool has_elems_J = false;

    // 接触材料参数（SMC 方法）
    double stiffness = 1.0e6;
    double damping = 100.0;
    double friction = 0.3;          ///< 动摩擦系数（滑动段）
    double static_friction = 0.3;   ///< 静摩擦系数（粘滞段上限）
    double restitution = 0.0;
    double tangential_stiffness = 0.0;
    double tangential_damping = 0.0;
    double young_modulus = 0.0;
    double poisson_ratio = 0.0;

    bool has_stiffness = false;
    bool has_damping = false;
    bool has_friction = false;
    bool has_static_friction = false;
    bool has_restitution = false;
    bool has_tangential_stiffness = false;
    bool has_tangential_damping = false;
    bool has_young_modulus = false;
    bool has_poisson_ratio = false;

    // 几何标志
    bool is_static_I = false;
    bool is_static_J = false;
    bool is_convex_I = false;
    bool is_convex_J = false;
};

struct IntegratorConfig
{
    motion::MotionTimestepper::Type type = motion::MotionTimestepper::Type::EULER_IMPLICIT;

    /* 可以选择以下的积分方法
    EULER_IMPLICIT_LINEARIZED = 0,
    EULER_IMPLICIT_PROJECTED = 1,
    EULER_IMPLICIT = 2,
    TRAPEZOIDAL = 3,
    TRAPEZOIDAL_LINEARIZED = 4,
    HHT = 5,
    HEUN = 6,
    RUNGEKUTTA45 = 7,
    EULER_EXPLICIT = 8,
    LEAPFROG = 9,
    NEWMARK = 10,
    CUSTOM = 20
    */

    double alpha = -0.2;  // HHT
    bool project_constraints = true;  // HHT 接受子步后修正速度和加速度约束。
    double beta = 0.25;   // Newmark
    double gamma = 0.5;

    int max_iters = 50;
    double tol = 1e-8;
};

struct SolverConfig
{
    mutable motion::MotionSolver::Type type = motion::MotionSolver::Type::SPARSE_QR;
    /* 可以选择以下的方程组求解器
    PSOR = 0,             ///< Projected SOR (Successive Over-Relaxation)
    PSSOR,            ///< Projected symmetric SOR
    PJACOBI,          ///< Projected Jacobi
    PMINRES,          ///< Projected MINRES
    BARZILAIBORWEIN,  ///< Barzilai-Borwein
    APGD,             ///< Accelerated Projected Gradient Descent
    ADDM,             ///< Alternating Direction Method of Multipliers
    // Direct linear solvers
    SPARSE_LU,        ///< Sparse supernodal LU factorization
    SPARSE_QR,        ///< Sparse left-looking rank-revealing QR factorization
    PARDISO_MKL,      ///< Pardiso MKL (super-nodal sparse direct solver)
    PARDISO_PROJECT,  ///< Pardiso (from PardisoProject) (super-nodal sparse direct solver)
    MUMPS,            ///< Mumps (MUltifrontal Massively Parallel sparse direct Solver)
    // Iterative linear solvers
    GMRES,     ///< Generalized Minimal RESidual Algorithm
    MINRES,    ///< MINimum RESidual method
    BICGSTAB,  ///< Bi-conjugate gradient stabilized
    // 其他
    CUSTOM,
    */

    // 通用参数
    int max_iters = 100;
    double tolerance = 1e-8;
    bool verbose = false;

    // Krylov 专用
    bool enable_preconditioner = true;
    bool warm_start = true;

    // 投影法（接触）
    double omega = 1.0;      // PSOR
    double sharpness = 1.0;  // APGD

    // 输出控制
    bool write_matrix = false;
    std::string output_dir = "./solver_dump";
};

struct SimulationConfig
{
    double step_size = 1e-2;
    double total_time = 1.0;

    IntegratorConfig integrator;

    SolverConfig solver;

    // 调试时的输出路径
    std::string debug_output_dir;

    // 是否求解器默认设置（默认开启）
    bool use_preset = true;

    // In presets, prepare container-defined SMC mesh contacts for implicit
    // force integration with contact Jacobians and a full matrix solver.
    // False retains the legacy contact integration selected by the caller.
    bool auto_implicit_smc_contacts = true;

    enum class Preset
    {
        FAST, // 快速求解
        CONTACT, // 适合求解接触问题
        ROBUST, // 稳定求解
        HIGH_PRECISION // 适合高精度问题
    } preset = Preset::FAST;
};


struct MotionVec3
{
    double x, y, z;
};

struct state_kinematic
{
    MotionVec3 pos;  // 位移
    MotionVec3 vel;  // 速度
    MotionVec3 acc;  // 加速度

    Quaternion rpos; // 转动描述
    MotionVec3 rvel;  // 角速度
    MotionVec3 racc;  // 角加速度

    MotionVec3 dpos;  // 平动增量 Δu
};

struct body_result
{
    double time;

    state_kinematic cm;  // 质心运动

    state_kinematic ref; // 参考坐标系

    double kinetic_energy;

    double potential_energy;  // 势能
};

struct body_history
{
    std::string body_id;            // 刚体编号
    std::vector<body_result> data;  // 时间历程
};

struct joint_result
{
    double time;

    std::string marker_I;

    std::string marker_J;

    state_kinematic node_I;
    state_kinematic node_J;

    MotionVec3 reaction_force;
    MotionVec3 reaction_torque;
};

struct joint_history
{
    std::string id;
    std::string type;  // REVOLUTE / PRISMATIC

    std::vector<joint_result> data;
};

struct motion_result
{
    double time;

    std::string marker_I;

    std::string marker_J;

    state_kinematic abscoord;

    // 驱动输入（核心）
    double imposed_value;  // 位移 
    double imposed_speed;  // 速度
    double imposed_acc;    // 加速度

    // 驱动力（关键物理量）
    MotionVec3 actuation_force;
    MotionVec3 actuation_torque;

    // 约束反力（可选）
    MotionVec3 reaction_force;
    MotionVec3 reaction_torque;
};

struct motion_history
{
    std::string id;
    std::string type;  // ROTATION, TRANSLATION, CYLINDER, UJOINT

    std::vector<motion_result> data;
};

struct marker_result
{
    double time;
    state_kinematic kinematic;
};

struct marker_history
{
    std::string marker_id;
    std::vector<marker_result> data;
};

/// Actual force-element output, sampled at the accepted system state.
/// Wrenches use GLOBAL axes; torques are about their respective application
/// points, not body centres. Positive power means work delivered to the bodies.
/// coordinate/deformation/speed are length quantities for axial elements and
/// radians for torsional elements. signed_force preserves the native force-law
/// sign; magnitude is nonnegative. engaged is the geometric contact/taut state.
struct force_element_result {
    double time = 0.0;
    double coordinate = 0.0;
    double deformation = 0.0;
    double speed = 0.0;
    bool has_kinematics = false;
    double signed_force = 0.0;
    double magnitude = 0.0;
    bool engaged = false;
    double power = 0.0;
    bool has_elastic_energy = false;
    double elastic_energy = 0.0;
    MotionVec3 point_I{};
    MotionVec3 point_J{};
    MotionVec3 force_I{};
    MotionVec3 torque_I{};
    MotionVec3 force_J{};
    MotionVec3 torque_J{};
};

struct force_element_history {
    std::string id;
    std::string type;
    std::string marker_I;
    std::string marker_J;
    std::string body_I;
    std::string body_J;
    std::vector<force_element_result> data;
};

template <class HistoryMap>
void RemoveLastFrame(HistoryMap& results)
{
    for (auto& item : results) 
    {
        auto& history = item.second;

        if (!history.data.empty()) 
        {
            history.data.pop_back();
        }
    }
}

static void FillStateKinematic(const MotionFrameMoving<>& frame,
                               const MotionFrameMoving<>& frame_dt,
                               const MotionFrameMoving<>& frame_dtdt,
                               state_kinematic& out)
{
    // position
    out.pos = {frame.GetPos().x(), frame.GetPos().y(), frame.GetPos().z()};
    // velocity
    out.vel = {frame_dt.GetPos().x(), frame_dt.GetPos().y(), frame_dt.GetPos().z()};
    // acceleration
    out.acc = {frame_dtdt.GetPos().x(), frame_dtdt.GetPos().y(), frame_dtdt.GetPos().z()};
    // quaternion
    auto q = frame.GetRot();
    out.rpos = {q.e0(), q.e1(), q.e2(), q.e3()};
    // angular velocity
    auto w = frame.GetWvel_par();
    out.rvel = {w.x(), w.y(), w.z()};
    // angular acceleration
    auto a = frame.GetWacc_par();
    out.racc = {a.x(), a.y(), a.z()};
}

// 载荷点的输出来源
enum class LoadSourceType
{
    JOINT,
    MOTION,
    FORCE,
    BUSHING,
    SPRING,
    CONTACT,
    UNKNOWN
};

enum class LoadExportMode
{
    SINGLE_FRAME,
    MAX_FRAME
};

struct LoadExportTask
{
    std::string name;

    LoadSourceType source_type = LoadSourceType::UNKNOWN;

    std::string source_id;

    std::string marker_id;

    int node_id = 1;

    LoadExportMode mode = LoadExportMode::MAX_FRAME;

    int frame_index = 0;

    bool export_force = true;

    bool export_torque = true;

    bool use_global = true;

    bool export_fx = true;
    bool export_fy = true;
    bool export_fz = true;

    bool export_mx = true;
    bool export_my = true;
    bool export_mz = true;

    double scale = 1.0;
};

struct SpatialLoad
{
    MotionVec3 force;
    MotionVec3 torque;
};

static bool ExtractSpatialLoad(const LoadExportTask& task,
                               size_t step,

                               const std::map<std::string, joint_history>& joint_results,
                               const std::map<std::string, motion_history>& motion_results,

                               SpatialLoad& out_load)
{
    // JOINT
    if (task.source_type == LoadSourceType::JOINT) 
    {
        auto it = joint_results.find(task.source_id);

        if (it == joint_results.end())
            return false;

        const auto& hist = it->second;

        if (step >= hist.data.size())
            return false;

        const auto& res = hist.data[step];

        out_load.force = res.reaction_force;
        out_load.torque = res.reaction_torque;

        return true;
    }

    if (task.source_type == LoadSourceType::MOTION) 
    {
        auto it = motion_results.find(task.source_id);

        if (it == motion_results.end())
            return false;

        const auto& hist = it->second;

        if (step >= hist.data.size())
            return false;

        const auto& res = hist.data[step];

        out_load.force = res.actuation_force;
        out_load.torque = res.actuation_torque;

        return true;
    }

    return false;
}


static size_t FindExportFrame(const LoadExportTask& task,

                              const std::map<std::string, joint_history>& joint_results,

                              const std::map<std::string, motion_history>& motion_results)
{

    // SINGLE FRAME
    if (task.mode == LoadExportMode::SINGLE_FRAME) 
    {
        return (size_t)task.frame_index;
    }

    // MAX FRAME
    double best_value = -1.0;

    size_t best_step = 0;

    // JOINT
    if (task.source_type == LoadSourceType::JOINT) 
    {
        auto it = joint_results.find(task.source_id);

        if (it == joint_results.end())
            return 0;

        const auto& hist = it->second;

        for (size_t i = 0; i < hist.data.size(); ++i) 
        {
            const auto& res = hist.data[i];

            //
            // resultant force
            //

            double fx = res.reaction_force.x;

            double fy = res.reaction_force.y;

            double fz = res.reaction_force.z;

            double value = std::sqrt(fx * fx + fy * fy + fz * fz);

            if (value > best_value) 
            {
                best_value = value;

                best_step = i;
            }
        }
    }
    else if (task.source_type == LoadSourceType::MOTION) 
    {
        auto it = motion_results.find(task.source_id);

        if (it == motion_results.end())
            return 0;

        const auto& hist = it->second;

        for (size_t i = 0; i < hist.data.size(); ++i) 
        {
            const auto& res = hist.data[i];

            double fx = res.actuation_force.x;

            double fy = res.actuation_force.y;

            double fz = res.actuation_force.z;

            double value = std::sqrt(fx * fx + fy * fy + fz * fz);

            if (value > best_value) 
            {
                best_value = value;

                best_step = i;
            }
        }
    }

    return best_step;
}


// Forward references
class MotionVisualSystem;
namespace modal
{
class MotionModalAssembly;
}

/// Physical system.
///
/// This class is used to represent a multibody 物理系统,
/// so it acts also as a database for most items involved in
/// simulations, most noticeably objects of MotionBody and MotionLink
/// classes, which are used to represent mechanisms.
///
/// Moreover, it also owns some global settings and features,
/// like the gravity acceleration, the global time and so on.
///
/// This object will be responsible of performing the entire
/// physical simulation (dynamics, kinematics, statics, etc.),
/// so you need at least one MotionSystem object in your program, in
/// order to perform simulations (you'll insert rigid bodies and
/// links into it..)
///
/// Note that this is an abstract class, in your code you must
/// create a system from one of the concrete classes: 
///   @ref motion::MotionSystemNSC (for non-smooth contacts) or
///   @ref motion::MotionSystemSMC (for smooth 'penalty' contacts).
///
/// Further info at the @ref simulation_system  manual page.

class MotionApi MotionSystem : public MotionIntegrableIIorder
{

  public:
    /// 初始加速度初始化状态；后两种状态表示交由非光滑求解处理，不表示已求得有限初始加速度。
    enum class InitialAccelerationStatus {
        PENDING,              ///< 尚未初始化、结果已失效或初始化失败，等待下次初始化。
        COMPUTING,            ///< 正在初始化；用于阻止递归重入及初始化期间修改系统配置。
        READY,                ///< 初始加速度及约束反力已就绪，可供结果记录和时间积分使用。
        NSC_IMPULSE,          ///< 检测到活跃 NSC 非光滑接触，交由既有冲量/互补求解路径处理。
        UNILATERAL_DEFERRED   ///< 闭合硬限位、特定非线性单边约束或盒式静摩擦约束，交由后续非光滑步进处理。
    };

    /// Create a 物理系统.
    MotionSystem();

    /// 拷贝构造函数
    MotionSystem(const MotionSystem& other);

    /// 析构函数
    virtual ~MotionSystem();

    /// "Virtual" copy constructor.
    /// Concrete derived classes must implement this.
    virtual MotionSystem* Clone() const = 0;

    /// 设置 time step used for integration (dynamical simulation).
    /// The lower this value, the more precise the simulation. Usually, values
    /// about 0.01 s are enough for simple simulations. It may be modified automatically
    /// by integration methods, if they support automatic time adaption.
    void SetStep(double m_step) {
        if (m_step > 0)
            step = m_step;
    }

    /// 获取 current time step used for the integration (dynamical simulation).
    double GetStep() const { return step; }

    /// 设置 method for time integration (time stepper type).
    ///   - Suggested for fast dynamics with hard (NSC) contacts: EULER_IMPLICIT_LINEARIZED
    ///   - Suggested for fast dynamics with hard (NSC) contacts and low inter-penetration: EULER_IMPLICIT_PROJECTED
    ///   - Suggested for finite element smooth dynamics: HHT, EULER_IMPLICIT_LINEARIZED
    ///
    /// *Notes*:
    ///   - for more advanced customization, use SetTimestepper()
    ///   - old methods ANITESCU and TASORA were replaced by EULER_IMPLICIT_LINEARIZED and EULER_IMPLICIT_PROJECTED,
    ///     respectively
    void SetTimestepperType(MotionTimestepper::Type type);

    /// 获取 current method for time integration (time stepper type).
    MotionTimestepper::Type GetTimestepperType() const { return timestepper->GetType(); }

    /// 设置 timestepper object to be used for time integration.
    void SetTimestepper(std::shared_ptr<MotionTimestepper> mstepper) { timestepper = mstepper; }

    /// 获取 timestepper currently used for time integration
    std::shared_ptr<MotionTimestepper> GetTimestepper() const { return timestepper; }

    /// Sets outer iteration limit for assembly constraints. When trying to keep constraints together,
    /// the iterative process is stopped if this max.number of iterations (or tolerance) is reached.
    void SetMaxiter(int m_maxiter) { maxiter = m_maxiter; }

    /// Gets iteration limit for assembly constraints.
    int GetMaxiter() const { return maxiter; }

    /// Change the default composition laws for contact surface materials
    /// (coefficient of friction, cohesion, compliance, etc.)
    virtual void SetMaterialCompositionStrategy(std::unique_ptr<MotionMaterialCompositionStrategy>&& strategy);

    /// Accessor for the current composition laws for contact surface material.
    const MotionMaterialCompositionStrategy& GetMaterialCompositionStrategy() const { return *composition_strategy; }

    /// For elastic collisions, with objects that have nonzero
    /// restitution coefficient: objects will rebounce only if their
    /// relative colliding speed is above this threshold. Default 0.15 m/s.
    /// If this is too low, aliasing problems can happen with small high frequency
    /// rebounces, and settling to static stacking might be more difficult.
    void SetMinBounceSpeed(double mval) { min_bounce_speed = mval; }
    
    /// Objects will rebounce only if their relative colliding speed is above this threshold.
    double GetMinBounceSpeed() const { return min_bounce_speed; }

    /// For the default stepper, you can limit the speed of exiting from penetration
    /// situations. Usually set a positive value, about 0.1 .. 2 . (as exiting speed, in m/s)
    void SetMaxPenetrationRecoverySpeed(double mval) { max_penetration_recovery_speed = mval; }

    /// 获取 limit on the speed for exiting from penetration situations (for Anitescu stepper)
    double GetMaxPenetrationRecoverySpeed() const { return max_penetration_recovery_speed; }

    /// Attach a solver (derived from MotionSolver) for use by this system.
    virtual void SetSolver(std::shared_ptr<MotionSolver> newsolver);

    /// Access the solver currently associated with this system.
    virtual std::shared_ptr<MotionSolver> GetSolver();

    /// Choose the solver type, to be used for the simultaneous solution of the constraints
    /// in dynamical simulations (as well as in kinematics, statics, etc.)
    ///   - Suggested solver for speed, but lower precision: PSOR
    ///   - Suggested solver for higher precision: BARZILAIBORWEIN or APGD
    ///   - For problems that involve a stiffness matrix: GMRES, MINRES
    ///
    /// *Notes*:
    ///   - This function is a shortcut, internally equivalent to a call to SetSolver().
    ///   - Only a subset of available Motion solvers can be set through this mechanism.
    ///   - Prefer explicitly creating a solver, setting solver parameters, and then attaching the solver with
    ///     SetSolver.
    ///
    /// \deprecated This function does not support all available Motion solvers. Prefer using SetSolver.
    void SetSolverType(MotionSolver::Type type);

    /// 获取 current solver type.
    MotionSolver::Type GetSolverType() const { return solver->GetType(); }

    /// 设置 maximum number of iterations, if using an iterative solver.
    /// \deprecated Prefer using SetSolver and setting solver parameters directly.
    void SetSolverMaxIterations(int max_iters);

    /// 获取 current maximum number of iterations, if using an iterative solver.
    /// \deprecated Prefer using GetSolver and accessing solver statistics directly.
    int GetSolverMaxIterations() const;

    /// 设置 solver tolerance threshold (used with iterative solvers only).
    /// Note that the stopping criteria differs from solver to solver.
    void SetSolverTolerance(double tolerance);

    /// 获取 current tolerance value (used with iterative solvers only).
    double GetSolverTolerance() const;

    /// 设置一个 solver tolerance threshold at force level (default: not specified).
    /// Specify this value **only** if solving the problem at velocity level (e.g. solving a DVI problem).
    /// If this tolerance is specified, it is multiplied by the current integration stepsize and overwrites the current
    /// solver tolerance.  By default, this tolerance is invalid and hence the solver's own tolerance threshold is used.
    void SetSolverForceTolerance(double tolerance) { tol_force = tolerance; }

    /// 获取 current value of the force-level tolerance (used with iterative solvers only).
    double GetSolverForceTolerance() const { return tol_force; }

    /// Instead of using the default 'system descriptor', you can create your own custom descriptor
    /// (inherited from MotionSystemDescriptor) and plug it into the system using this function.
    void SetSystemDescriptor(std::shared_ptr<MotionSystemDescriptor> newdescriptor);

    /// Access directly the 'system descriptor'.
    std::shared_ptr<MotionSystemDescriptor> GetSystemDescriptor() { return descriptor; }

    /// 设置 G (gravity) acceleration vector, affecting all the bodies in the system.
    void Set_G_acc(const MotionVector<>& m_acc) { InvalidateInitialAcceleration(); G_acc = m_acc; }

    /// 获取 G (gravity) acceleration vector affecting all the bodies in the system.
    const MotionVector<>& Get_G_acc() const { return G_acc; }

    /// 获取 simulation time of this system.
    double GetMotionTime() const { return ch_time; }

    /// Set (overwrite) the simulation time of this system.
    void SetMotionTime(double time) { ch_time = time; }

    void SetTotalTime(double time) { total_time = time; }

    // void 

    /// Set the number of OpenMP threads used by Motion itself, Eigen, and the 碰撞检测 system.
    /// <pre>
    ///   num_threads_motion    - used in FEA (parallel evaluation of internal forces and Jacobians) and
    ///                           in SCM deformable terrain calculations.
    ///   num_threads_collision - used in parallelization of 碰撞检测 (if applicable).
    ///                           If passing 0, then num_threads_collision = num_threads_motion.
    ///   num_threads_eigen     - used in the Eigen sparse direct solvers and a few linear algebra operations.
    ///                           Note that Eigen enables multi-threaded execution only under certain size conditions.
    ///                           See the Eigen documentation.
    ///                           If passing 0, then num_threads_eigen = num_threads_motion.
    /// By default (if this function is not called), the following values are used:
    ///   num_threads_motion = omp_get_num_procs()
    ///   num_threads_collision = 1
    ///   num_threads_eigen = 1
    /// </pre>
    /// Note that a derived class may ignore some or all of these settings.
    virtual void SetNumThreads(int num_threads_motion, int num_threads_collision = 0, int num_threads_eigen = 0);

    int GetNumThreadsMotion() const { return nthreads_motion; }
    int GetNumthreadsCollision() const { return nthreads_collision; }
    int GetNumthreadsEigen() const { return nthreads_eigen; }

    //
    // DATABASE HANDLING
    //

    /// 获取 underlying assembly containing all physics items.
    const MotionAssembly& GetAssembly() const { return assembly; }

    /// Attach a body to the underlying assembly.
    virtual void AddBody(std::shared_ptr<MotionBody> body);
    
    virtual void AddFlex(std::shared_ptr<MotionBody> flex);

    /// Attach a shaft to the underlying assembly.
    virtual void AddShaft(std::shared_ptr<MotionShaft> shaft);

    /// Attach a link to the underlying assembly.
    virtual void AddLink(std::shared_ptr<MotionLinkBase> link);

    /// Attach a mesh to the underlying assembly.
    virtual void AddMesh(std::shared_ptr<fea::MotionMesh> mesh);

    /// Attach a MotionPhysicsItem object that is not a body, link, or mesh.
    virtual void AddOtherPhysicsItem(std::shared_ptr<MotionPhysicsItem> item);

    /// Attach an arbitrary MotionPhysicsItem (e.g. MotionBody, MotionParticles, MotionLink, etc.) to the assembly.
    /// It will take care of adding it to the proper list of bodies, links, meshes, or generic physic item. (i.e. it
    /// calls AddBody, AddShaft(), AddLink(), AddMesh(), or AddOtherPhysicsItem()). Note, you cannot call Add() during
    /// an Update (i.e. items like particle generators that are already inserted in the assembly cannot call this)
    /// because not thread safe; instead, use AddBatch().
    void Add(std::shared_ptr<MotionPhysicsItem> item);

    /// Items added in this way are added like in the Add() method, but not instantly,
    /// they are simply queued in a batch of 'to add' items, that are added automatically
    /// at the first Setup() call. This is thread safe.
    void AddBatch(std::shared_ptr<MotionPhysicsItem> item) { InvalidateInitialAcceleration(); assembly.AddBatch(item); }

    /// If some items are queued for addition in the assembly, using AddBatch(), this will
    /// effectively add them and clean the batch. Called automatically at each Setup().
    void FlushBatch() { InvalidateInitialAcceleration(); assembly.FlushBatch(); }

    /// Remove a body from this assembly.
    virtual void RemoveBody(std::shared_ptr<MotionBody> body) { InvalidateInitialAcceleration(); assembly.RemoveBody(body); }

    /// Remove a shaft from this assembly.
    virtual void RemoveShaft(std::shared_ptr<MotionShaft> shaft) { InvalidateInitialAcceleration(); assembly.RemoveShaft(shaft); }

    /// Remove a link from this assembly.
    virtual void RemoveLink(std::shared_ptr<MotionLinkBase> link) { InvalidateInitialAcceleration(); assembly.RemoveLink(link); }

    /// Remove a mesh from the assembly.
    virtual void RemoveMesh(std::shared_ptr<fea::MotionMesh> mesh) { InvalidateInitialAcceleration(); assembly.RemoveMesh(mesh); }

    /// Remove a MotionPhysicsItem object that is not a body or a link
    virtual void RemoveOtherPhysicsItem(std::shared_ptr<MotionPhysicsItem> item) { InvalidateInitialAcceleration(); assembly.RemoveOtherPhysicsItem(item); }

    /// Remove arbitrary MotionPhysicsItem that was added to the underlying assembly.
    void Remove(std::shared_ptr<MotionPhysicsItem> item);

    /// Remove all bodies from the underlying assembly.
    void RemoveAllBodies() { InvalidateInitialAcceleration(); assembly.RemoveAllBodies(); }
    /// Remove all shafts from the underlying assembly.
    void RemoveAllShafts() { InvalidateInitialAcceleration(); assembly.RemoveAllShafts(); }
    /// Remove all links from the underlying assembly.
    void RemoveAllLinks() { InvalidateInitialAcceleration(); assembly.RemoveAllLinks(); }
    /// Remove all meshes from the underlying assembly.
    void RemoveAllMeshes() { InvalidateInitialAcceleration(); assembly.RemoveAllMeshes(); }
    /// Remove all physics items not in the body, link, or mesh lists.
    void RemoveAllOtherPhysicsItems() { InvalidateInitialAcceleration(); assembly.RemoveAllOtherPhysicsItems(); }

    /// 获取 list of bodies.
    const std::vector<std::shared_ptr<MotionBody>>& Get_bodylist() const { return assembly.bodylist; }
    /// 获取独立存储的柔性体列表。
    const std::vector<std::shared_ptr<MotionBody>>& Get_flexlist() const { return assembly.flexlist; }
    /// 获取 list of shafts.
    const std::vector<std::shared_ptr<MotionShaft>>& Get_shaftlist() const { return assembly.shaftlist; }
    /// 获取 list of links.
    const std::vector<std::shared_ptr<MotionLinkBase>>& Get_linklist() const { return assembly.linklist; }
    /// 获取 list of meshes.
    const std::vector<std::shared_ptr<fea::MotionMesh>>& Get_meshlist() const { return assembly.meshlist; }
    /// 获取 list of physics items that are not in the body or link lists.
    const std::vector<std::shared_ptr<MotionPhysicsItem>>& Get_otherphysicslist() const {
        return assembly.otherphysicslist;
    }

    /// Search a body by its name.
    std::shared_ptr<MotionBody> SearchBody(const char* name) { return assembly.SearchBody(name); }
    ///查找柔性体
    std::shared_ptr<MotionBody> SearchFlex(const char* name) { return assembly.SearchFlex(name); }
    /// Search a body by its ID
    std::shared_ptr<MotionBody> SearchBodyID(int bodyID) { return assembly.SearchBodyID(bodyID); }
    /// Search a shaft by its name.
    std::shared_ptr<MotionShaft> SearchShaft(const char* name) { return assembly.SearchShaft(name); }
    /// Search a link by its name.
    std::shared_ptr<MotionLinkBase> SearchLink(const char* name) { return assembly.SearchLink(name); }
    /// Search a mesh by its name.
    std::shared_ptr<fea::MotionMesh> SearchMesh(const char* name) { return assembly.SearchMesh(name); }
    /// Search from other MotionPhysics items (not bodies, links, or meshes) by name.
    std::shared_ptr<MotionPhysicsItem> SearchOtherPhysicsItem(const char* name) {
        return assembly.SearchOtherPhysicsItem(name);
    }
    /// Search a marker by its name.
    std::shared_ptr<MotionMarker> SearchMarker(const char* name) { return assembly.SearchMarker(name); }
    /// Search a marker by its unique ID.
    std::shared_ptr<MotionMarker> SearchMarker(int markID) { return assembly.SearchMarker(markID); }
    /// Search an item (body, link or other MotionPhysics items) by name.
    std::shared_ptr<MotionPhysicsItem> Search(const char* name) { return assembly.Search(name); }

    /// 获取 number of active bodies (excluding those that are sleeping or are fixed to ground).
    int GetNbodies() const { return assembly.GetNbodies(); }
    /// 获取 number of bodies that are in sleeping mode (excluding fixed bodies).
    int GetNbodiesSleeping() const { return assembly.GetNbodiesSleeping(); }
    /// 获取 number of bodies that are fixed to ground.
    int GetNbodiesFixed() const { return assembly.GetNbodiesFixed(); }
    /// 获取 total number of bodies in the assembly, including the grounded and sleeping bodies.
    int GetNbodiesTotal() const { return assembly.GetNbodiesTotal(); }

    /// 获取 number of shafts.
    int GetNshafts() const { return assembly.GetNshafts(); }
    /// 获取 number of shafts that are in sleeping mode (excluding fixed shafts).
    int GetNshaftsSleeping() const { return assembly.GetNbodiesSleeping(); }
    /// 获取 number of shafts that are fixed to ground.
    int GetNshaftsFixed() const { return assembly.GetNshaftsFixed(); }
    /// 获取 total number of shafts added to the assembly, including the grounded and sleeping shafts.
    int GetNshaftsTotal() const { return assembly.GetNshaftsTotal(); }

    /// 获取 number of links.
    int GetNlinks() const { return assembly.GetNlinks(); }

    /// 获取 number of meshes.
    int GetNmeshes() const { return assembly.GetNmeshes(); }

    /// 获取 number of other physics items (other than bodies, links, or meshes).
    int GetNphysicsItems() const { return assembly.GetNphysicsItems(); }

    /// 获取 number of coordinates (considering 7 coords for rigid bodies because of the 4 dof of quaternions).
    int GetNcoords() const { return ncoords; }
    /// 获取 number of degrees of freedom of the assembly.
    int GetNdof() const { return ndof; }
    /// 获取 number of scalar constraints added to the assembly, including constraints on quaternion norms.
    int GetNdoc() const { return ndoc; }
    /// 获取 number of system variables (coordinates plus the constraint multipliers, in case of quaternions).
    int GetNsysvars() const { return nsysvars; }
    /// 获取 number of coordinates (considering 6 coords for rigid bodies, 3 transl.+3rot.)
    int GetNcoords_w() const { return ncoords_w; }
    /// 获取 number of scalar constraints added to the assembly.
    int GetNdoc_w() const { return ndoc_w; }
    /// 获取 number of scalar constraints added to the assembly (only bilaterals).
    int GetNdoc_w_C() const { return ndoc_w_C; }
    /// 获取 number of scalar constraints added to the assembly (only unilaterals).
    int GetNdoc_w_D() const { return ndoc_w_D; }
    /// 获取 number of system variables (coordinates plus the constraint multipliers).
    int GetNsysvars_w() const { return nsysvars_w; }

    /// 获取 number of scalar coordinates (ex. dim of position vector)
    int GetDOF() const { return GetNcoords(); }
    /// 获取 number of scalar coordinates of variables derivatives (ex. dim of speed vector)
    int GetDOF_w() const { return GetNcoords_w(); }
    /// 获取 number of scalar constraints, if any, in this item
    int GetDOC() const { return GetNdoc_w(); }
    /// 获取 number of scalar constraints, if any, in this item (only bilateral constr.)
    int GetDOC_c() const { return GetNdoc_w_C(); }
    /// 获取 number of scalar constraints, if any, in this item (only unilateral constr.)
    int GetDOC_d() const { return GetNdoc_w_D(); }

    /// Write the hierarchy of contained bodies, markers, etc. in ASCII
    /// readable form, mostly for debugging purposes. Level is the tab spacing at the left.
    void ShowHierarchy(MotionStreamOutAscii& m_file, int level = 0) const { assembly.ShowHierarchy(m_file, level); }

    /// Removes all bodies/marker/forces/links/contacts, also resets timers and events.
    void Clear();

    /// 返回 contact method supported by this system.
    /// Contactables (bodies, FEA nodes, FEA traiangles, etc.) added to this system must be compatible.
    virtual MotionContactMethod GetContactMethod() const = 0;

    /// Create and return the pointer to a new body.
    /// The body is consistent with the type of the collision system currently associated with this MotionSystem.
    /// Note that the body is *not* attached to this system.
    virtual MotionBody* NewBody();

    /// Create and return the pointer to a new body with auxiliary reference frame.
    /// The body is consistent with the type of the collision system currently associated with this MotionSystem.
    /// Note that the body is *not* attached to this system.
    virtual MotionBodyAuxRef* NewBodyAuxRef();

    /// Given inserted markers and links, restores the
    /// pointers of links to markers given the information
    /// about the marker IDs. Will be made obsolete in future with new serialization systems.
    void Reference_LM_byID();

    //
    // STATISTICS
    //

    /// 获取 number of contacts.
    int GetNcontacts();

    /// 返回 time (in seconds) spent for computing the time step.
    virtual double GetTimerStep() const { return timer_step(); }
    /// 返回 time (in seconds) for time integration, within the time step.
    virtual double GetTimerAdvance() const { return timer_advance(); }
    /// 返回 time (in seconds) for the solver, within the time step.
    /// Note that this time excludes any calls to the solver's Setup function.
    virtual double GetTimerLSsolve() const { return timer_ls_solve(); }
    /// 返回 time (in seconds) for the solver Setup phase, within the time step.
    virtual double GetTimerLSsetup() const { return timer_ls_setup(); }
    /// 返回 time (in seconds) for calculating/loading Jacobian information, within the time step.
    virtual double GetTimerJacobian() const { return timer_jacobian(); }
    /// 返回 time (in seconds) for runnning the 碰撞检测 step, within the time step.
    virtual double GetTimerCollision() const { return timer_collision(); }
    /// 返回 time (in seconds) for system setup, within the time step.
    virtual double GetTimerSetup() const { return timer_setup(); }
    /// 返回 time (in seconds) for updating auxiliary data, within the time step.
    virtual double GetTimerUpdate() const { return timer_update(); }

    /// 返回 time (in seconds) for broadphase 碰撞检测, within the time step.
    double GetTimerCollisionBroad() const { return collision_system->GetTimerCollisionBroad(); }
    /// 返回 time (in seconds) for narrowphase 碰撞检测, within the time step.
    double GetTimerCollisionNarrow() const { return collision_system->GetTimerCollisionNarrow(); }

    /// Resets the timers.
    void ResetTimers() {
        timer_step.reset();
        timer_advance.reset();
        timer_ls_solve.reset();
        timer_ls_setup.reset();
        timer_jacobian.reset();
        timer_collision.reset();
        timer_setup.reset();
        timer_update.reset();
        collision_system->ResetTimers();
    }

  protected:
    /// Pushes all MotionConstraints and MotionVariables contained in links, bodies, etc. into the system descriptor.
    virtual void DescriptorPrepareInject(MotionSystemDescriptor& mdescriptor);

    // Note: SetupInitial need not be typically called by a user, so it is currently marked protected
    // (as it may need to be called by derived classes)

    /// Initial system setup before analysis.
    /// This function performs an initial system setup, once system construction is completed and before an analysis.
    void SetupInitial();

    /// 返回 resultant applied force on the specified body.
    /// This resultant force includes all external applied loads acting on the body (from gravity, loads, springs,
    /// etc). However, this does *not* include any constraint forces. In particular, 接触力s are not included if
    /// using the NSC formulation, but are included when using the SMC formulation.
    virtual MotionVector<> GetBodyAppliedForce(MotionBody* body);

    /// 返回 resultant applied torque on the specified body.
    /// This resultant torque includes all external applied loads acting on the body (from gravity, loads, springs,
    /// etc). However, this does *not* include any constraint forces. In particular, contact torques are not included if
    /// using the NSC formulation, but are included when using the SMC formulation.
    virtual MotionVector<> GetBodyAppliedTorque(MotionBody* body);

  public:
    /// Counts the number of bodies and links.
    /// Computes the offsets of object states in the global state. Assumes that offset_x, offset_w, and offset_L are
    /// already set as starting point for offsetting all the contained sub objects.
    virtual void Setup();

    /// Updates all the auxiliary data and children of
    /// bodies, forces, links, given their current state.
    void Update(double mytime, bool update_assets = true);

    /// Updates all the auxiliary data and children of bodies, forces, links, given their current state.
    void Update(bool update_assets = true);

    /// In normal usage, no system update is necessary at the beginning of a new dynamics step (since an update is
    /// performed at the end of a step). However, this is not the case if external changes to the system are made. Most
    /// such changes are discovered automatically (addition/removal of items, input of mesh loads). For special cases,
    /// this function allows the user to trigger a system update at the beginning of the step immediately following this
    /// call.
    void ForceUpdate();

    void IntToDescriptor(const unsigned int off_v,
                         const MotionStateDelta& v,
                         const MotionVectorDynamic<>& R,
                         const unsigned int off_L,
                         const MotionVectorDynamic<>& L,
                         const MotionVectorDynamic<>& Qc);
    void IntFromDescriptor(const unsigned int off_v, MotionStateDelta& v, const unsigned int off_L, MotionVectorDynamic<>& L);

    void InjectVariables(MotionSystemDescriptor& mdescriptor);

    void InjectConstraints(MotionSystemDescriptor& mdescriptor);
    void ConstraintsLoadJacobians() override;

    void InjectKRMmatrices(MotionSystemDescriptor& mdescriptor);
    void KRMmatricesLoad(double Kfactor, double Rfactor, double Mfactor);

    // Old bookkeeping system
    void VariablesFbReset();
    void VariablesFbLoadForces(double factor = 1);
    void VariablesQbLoadSpeed();
    void VariablesFbIncrementMq();
    void VariablesQbSetSpeed(double step = 0);
    void VariablesQbIncrementPosition(double step);
    void ConstraintsBiReset();
    void ConstraintsBiLoad_C(double factor = 1, double recovery_clamp = 0.1, bool do_clamp = false);
    void ConstraintsBiLoad_Ct(double factor = 1);
    void ConstraintsBiLoad_Qc(double factor = 1);
    void ConstraintsFbLoadForces(double factor = 1);
    void ConstraintsFetch_react(double factor = 1);

    //
    // TIMESTEPPER INTERFACE
    //

    /// Tells the number of position coordinates x in y = {x, v}
    virtual int GetNcoords_x() override { return GetNcoords(); }

    /// Tells the number of speed coordinates of v in y = {x, v} and  dy/dt={v, a}
    virtual int GetNcoords_v() override { return GetNcoords_w(); }

    /// Tells the number of lagrangian multipliers (constraints)
    virtual int GetNconstr() override { return GetNdoc_w(); }

    /// From system to state y={x,v}
    virtual void StateGather(MotionState& x, MotionStateDelta& v, double& T) override;

    /// From state Y={x,v} to system. This also triggers an update operation.
    virtual void StateScatter(const MotionState& x,
                              const MotionStateDelta& v,
                              const double T,
                              bool full_update) override;

    /// From system to state derivative (acceleration), some timesteppers might need last computed accel.
    virtual void StateGatherAcceleration(MotionStateDelta& a) override;

    /// From state derivative (acceleration) to system, sometimes might be needed
    virtual void StateScatterAcceleration(const MotionStateDelta& a) override;

    /// From system to reaction forces (last computed) - some timestepper might need this
    virtual void StateGatherReactions(MotionVectorDynamic<>& L) override;

    /// From reaction forces to system, ex. store last computed reactions in MotionLink objects for plotting etc.
    virtual void StateScatterReactions(const MotionVectorDynamic<>& L) override;

    /// Perform x_new = x + dx, for x in Y = {x, dx/dt}.\n
    /// It takes care of the fact that x has quaternions, dx has angular vel etc.
    /// NOTE: the system is not updated automatically after the state increment, so one might
    /// need to call StateScatter() if needed.
    virtual void StateIncrementX(MotionState& x_new,         ///< resulting x_new = x + Dx
                                 const MotionState& x,       ///< initial state x
                                 const MotionStateDelta& Dx  ///< state increment Dx
                                 ) override;

    /// Assuming a DAE of the form
    /// <pre>
    ///       M*a = F(x,v,t) + Cq'*L
    ///       C(x,t) = 0
    /// </pre>
    /// this function computes the solution of the change Du (in a or v or x) for a Newton
    /// iteration within an implicit integration scheme.
    /// <pre>
    ///  |Du| = [ G   Cq' ]^-1 * | R |
    ///  |DL|   [ Cq  0   ]      | Qc|
    /// </pre>
    /// for residual R and  G = [ c_a*M + c_v*dF/dv + c_x*dF/dx ].\n
    /// This function returns true if successful and false otherwise.
    virtual bool StateSolveCorrection(
        MotionStateDelta& Dv,             ///< result: computed Dv
        MotionVectorDynamic<>& L,         ///< result: computed lagrangian multipliers, if any
        const MotionVectorDynamic<>& R,   ///< the R residual
        const MotionVectorDynamic<>& Qc,  ///< the Qc residual
        const double c_a,             ///< the factor in c_a*M
        const double c_v,             ///< the factor in c_v*dF/dv
        const double c_x,             ///< the factor in c_x*dF/dv
        const MotionState& x,             ///< current state, x part
        const MotionStateDelta& v,        ///< current state, v part
        const double T,               ///< current time T
        bool force_state_scatter,     ///< if false, x and v are not scattered to the system
        bool full_update,             ///< if true, perform a full update during scatter
        bool force_setup              ///< if true, call the solver's Setup() function
        ) override;

    // 保存下一轮隐式切线所需的当前惯性乘数与关节反力。
    void SetImplicitTangentState(const MotionVectorDynamic<>& mass_vector,
                                 const MotionVectorDynamic<>& reactions) override;

    /// Increment a vector R with the term c*F:
    ///    R += c*F
    virtual void LoadResidual_F(MotionVectorDynamic<>& R,  ///< result: the R residual, R += c*F
                                const double c         ///< a scaling factor
                                ) override;

    /// Increment a vector R with a term that has M multiplied a given vector w:
    ///    R += c*M*w
    virtual void LoadResidual_Mv(MotionVectorDynamic<>& R,        ///< result: the R residual, R += c*M*v
                                 const MotionVectorDynamic<>& w,  ///< the w vector
                                 const double c               ///< a scaling factor
                                 ) override;

    /// Increment a vectorR with the term Cq'*L:
    ///    R += c*Cq'*L
    virtual void LoadResidual_CqL(MotionVectorDynamic<>& R,        ///< result: the R residual, R += c*Cq'*L
                                  const MotionVectorDynamic<>& L,  ///< the L vector
                                  const double c               ///< a scaling factor
                                  ) override;

    /// Increment a vector Qc with the term C:
    ///    Qc += c*C
    virtual void LoadConstraint_C(MotionVectorDynamic<>& Qc,        ///< result: the Qc residual, Qc += c*C
                                  const double c,               ///< a scaling factor
                                  const bool do_clamp = false,  ///< enable optional clamping of Qc
                                  const double clamp = 1e30     ///< clamping value
                                  ) override;

    /// Increment a vector Qc with the term Ct = partial derivative dC/dt:
    ///    Qc += c*Ct
    virtual void LoadConstraint_Ct(MotionVectorDynamic<>& Qc,  ///< result: the Qc residual, Qc += c*Ct
                                   const double c          ///< a scaling factor
                                   ) override;

    //
    // UTILITY FUNCTIONS
    //

    /// Executes custom processing at the end of step. By default it does nothing,
    /// but if you inherit a special MotionSystem you can implement this.
    virtual void CustomEndOfStep() {}

    /// Perform the 碰撞检测.
    /// New contacts are inserted in the MotionContactContainer object(s), and old ones are removed.
    /// This is mostly called automatically by time integration.
    double ComputeCollisions();

    /// 类： be used as a callback interface for user defined actions performed 
    /// at each 碰撞检测 step.  For example, additional contact points can
    /// be added to the underlying 接触容器.
    class MotionApi CustomCollisionCallback {
      public:
        virtual ~CustomCollisionCallback() {}
        virtual void OnCustomCollision(MotionSystem* msys) {}
    };

    /// Specify a callback object to be invoked at each 碰撞检测 step.
    /// Multiple such callback objects can be registered with a system. If present,
    /// their OnCustomCollision() method is invoked.
    /// Use this if you want that some specific callback function is executed at each
    /// 碰撞检测 step (ex. all the times that ComputeCollisions() is automatically
    /// called by the integration method). For example some other collision engine could
    /// add further contacts using this callback.
    void RegisterCustomCollisionCallback(std::shared_ptr<CustomCollisionCallback> callback);

    /// 移除 given collision callback from this system.
    void UnregisterCustomCollisionCallback(std::shared_ptr<CustomCollisionCallback> callback);

    /// Change the underlying 碰撞检测 system to the specified type.
    /// By default, a MotionSystem uses a Bullet-based 碰撞检测 engine
    /// (collision::MotionCollisionSystemType::BULLET).
    virtual void SetCollisionSystemType(collision::MotionCollisionSystemType type);

    /// Change the underlying collision system.
    /// By default, a MotionSystem uses a Bullet-based 碰撞检测 engine.
    virtual void SetCollisionSystem(std::shared_ptr<collision::MotionCollisionSystem> coll_sys);

    /// Access the underlying collision system.
    /// Usually this is not needed, as the collision system is automatically handled by the MotionSystem.
    std::shared_ptr<collision::MotionCollisionSystem> GetCollisionSystem() const { return collision_system; }

    /// Change the underlying 接触容器 given the specified type of the collision detection system.
    /// Usually this is not needed, as the 接触容器 is automatically handled by the MotionSystem.
    /// The default implementation is a no-op, since the default 接触容器 for a MotionSystem is suitable for all
    /// types of supported 碰撞检测 systems.
    virtual void SetContactContainer(collision::MotionCollisionSystemType type) {}

    /// Change the underlying 接触容器.
    /// The 接触容器 collects information from the underlying collision detection system required for contact
    /// force generation. Usually this is not needed, as the 接触容器 is automatically handled by the MotionSystem.
    /// Make sure the provided 接触容器 is compatible with both the collision detection system and the contact
    /// force formulation (NSC or SMC).
    virtual void SetContactContainer(std::shared_ptr<MotionContactContainer> contactcontainer);

    /// Access the underlying 接触容器.
    /// Usually this is not needed, as the 接触容器 is automatically handled by the MotionSystem.
    std::shared_ptr<MotionContactContainer> GetContactContainer() const { return contact_container; }

    /// Turn on this feature to let the system put to sleep the bodies whose
    /// motion has almost come to a rest. This feature will allow faster simulation
    /// of large scenarios for real-time purposes, but it will affect the precision!
    /// This functionality can be turned off selectively for specific MotionBodies.
    void SetUseSleeping(bool ms) { use_sleeping = ms; }

    /// Tell if the system will put to sleep the bodies whose motion has almost come to a rest.
    bool GetUseSleeping() const { return use_sleeping; }

  private:
    /// Put bodies to sleep if possible. Also awakens sleeping bodies, if needed.
    /// Returns true if some body changed from sleep to no sleep or viceversa,
    /// returns false if nothing changed. In the former case, also performs Setup()
    /// because the sleeping policy changed the totalDOFs and offsets.
    bool ManageSleepingBodies();

    /// Performs a single dynamical simulation step, according to
    /// current values of:  Y, time, step  (and other minor settings)
    /// Depending on the integration type, it switches to one of the following:
    virtual bool Integrate_Y();

  public:
    // ---- DYNAMICS

    /// Advances the dynamical simulation for a single step, of length step_size.
    /// This function is typically called many times in a loop in order to simulate up to a desired end time.
    int DoStepDynamics(double step_size);

    /// Performs integration until the m_endtime is exactly
    /// reached, but current time step may be automatically "retouched" to
    /// meet exactly the m_endtime after n steps.
    /// Useful when you want to advance the simulation in a
    /// simulations (3d modeling software etc.) which needs updates
    /// of the screen at a fixed rate (ex.30th of second)  while
    /// the integration must use more steps.
    bool DoFrameDynamics(double end_time);

    /// Given the current state, the sw simulates the
    /// dynamical behavior of the system, until the end
    /// time is reached, repeating many steps (maybe the step size
    /// will be automatically changed if the integrator method supports
    /// step size adaption).
    bool DoEntireDynamics(double end_time);

    /// Like "DoEntireDynamics", but results are provided at uniform
    /// steps "frame_step", using the DoFrameDynamics() many times.
    bool DoEntireUniformDynamics(double end_time, double frame_step);

    /// 返回 total number of time steps taken so far.
    size_t GetStepcount() const { return stepcount; }

    /// Reset to 0 the total number of time steps.
    void ResetStepcount() { stepcount = 0; }

    /// 返回 number of calls to the solver's Solve() function.
    /// This counter is reset at each timestep.
    int GetSolverCallsCount() const { return solvecount; }

    /// 返回 number of calls to the solver's Setup() function.
    /// This counter is reset at each timestep.
    int GetSolverSetupCount() const { return setupcount; }

    /// Set this to "true" to enable automatic saving of solver matrices at each time
    /// step, for debugging purposes. Note that matrices will be saved in the
    /// working directory of the exe, with format 0001_01_H.dat 0002_01_H.dat
    /// (if the timestepper requires multiple solves, also 0001_01. 0001_02.. etc.)
    /// The matrices being saved are:
    ///    dump_Z.dat   has the assembled optimization matrix (Matlab sparse format)
    ///    dump_rhs.dat has the assembled RHS
    ///    dump_H.dat   has usually H=M (mass), but could be also H=a*M+b*K+c*R or such. (Matlab sparse format)
    ///    dump_Cq.dat  has the jacobians (Matlab sparse format)
    ///    dump_E.dat   has the constr.compliance (Matlab sparse format)
    ///    dump_f.dat   has the applied loads
    ///    dump_b.dat   has the constraint rhs
    /// as passed to the solver in the problem
    /// <pre>
    ///  | H -Cq'|*|q|- | f|= |0|
    ///  | Cq -E | |l|  |-b|  |c|
    /// </pre>
    /// where l \f$\in Y, c \in Ny\f$, normal cone to Y

    /// Enable/disable debug output of system matrices.
    void EnableSolverMatrixWrite(bool val, const std::string& out_dir = ".");
    bool IsSolverMatrixWriteEnabled() const { return write_matrix; }

    /// Dump the current M mass matrix, K damping matrix, R damping matrix, Cq constraint jacobian
    /// matrix (at the current configuration). 
    /// These can be later used for linearized motion, modal analysis, buckling analysis, etc.
    /// The name of the files will be [path]_M.dat [path]_K.dat [path]_R.dat [path]_Cq.dat 
    /// Might throw MotionException if file can't be saved.
    void DumpSystemMatrices(bool save_M, bool save_K, bool save_R, bool save_Cq, const char* path);

    /// Compute the system-level mass matrix. 
    /// This function has a small overhead, because it must assembly the
    /// sparse matrix -which is used only for the purpose of this function.
    void GetMassMatrix(MotionSparseMatrix* M);    ///< fill this system mass matrix

    /// Compute the system-level stiffness matrix, i.e. the jacobian -dF/dq where F are stiff loads.
    /// Note that not all loads provide a jacobian, as this is optional in their implementation.
    /// This function has a small overhead, because it must assembly the
    /// sparse matrix -which is used only for the purpose of this function.
    void GetStiffnessMatrix(MotionSparseMatrix* K);    ///< fill this system stiffness matrix

    /// Compute the system-level damping matrix, i.e. the jacobian -dF/dv where F are stiff loads.
    /// Note that not all loads provide a jacobian, as this is optional in their implementation.
    /// This function has a small overhead, because it must assembly the
    /// sparse matrix -which is used only for the purpose of this function.
    void GetDampingMatrix(MotionSparseMatrix* R);    ///< fill this system damping matrix

    /// Compute the system-level constraint jacobian matrix, i.e. the jacobian
    /// Cq=-dC/dq where C are constraints (the lower left part of the KKT matrix).
    /// This function has a small overhead, because it must assembly the
    /// sparse matrix -which is used only for the purpose of this function.
    void GetConstraintJacobianMatrix(MotionSparseMatrix* Cq);  ///< fill this system damping matrix

    // ---- KINEMATICS

    /// Advances the kinematic simulation for a single step of given length.
    bool DoStepKinematics(double step_size);

    /// Performs kinematics until the end time is exactly reached.
    /// The current time step may be automatically adjusted to meet exactly the m_endtime after n steps.
    bool DoFrameKinematics(double end_time);

    /// Given the current state, this kinematic simulation satisfies all the constraints with the "DoStepKinematics"
    /// procedure for each time step, from the current time to the end time.
    bool DoEntireKinematics(double end_time);

    // ---- CONSTRAINT ASSEMBLATION

    /// Given the current time and state, attempt to satisfy all constraints, using
    /// a Newton-Raphson iteration loop. Used iteratively in inverse kinematics.
    /// Action can be one of AssemblyLevel::POSITION, AssemblyLevel::VELOCITY, or 
    /// AssemblyLevel::ACCELERATION (or a combination of these)
    /// Returns true if no errors and false if an error occurred (impossible assembly?)
    bool DoAssembly(int action);

    /// Shortcut for full position/velocity/acceleration assembly.
    bool DoFullAssembly();

    // ---- STATICS

    /// Perform a generic static analysis. Low level API, where the user creates and configures a
    /// MotionStaticAnalysis-inherited object by his own. For ready-to-use analysis, use 
    /// DoStaticLinear, DoStaticNonLinear, DoStaticNonlinearRheonomic etc. instead.
    bool DoStaticAnalysis(MotionStaticAnalysis& analysis);

    /// Solve the position of static equilibrium (and the reactions).
    /// This is a one-step only approach that solves the **linear** equilibrium.
    /// Appropriate mostly for FEM problems with small deformations.
    bool DoStaticLinear();

    /// Solve the position of static equilibrium (and the reactions).
    /// This function solves the equilibrium for the nonlinear problem (large displacements).
    /// This version uses a nonlinear static analysis solver with default parameters.
    bool DoStaticNonlinear(int nsteps = 10, bool verbose = false);

    /// Solve the position of static equilibrium (and the reactions).
    /// This function solves the equilibrium for the nonlinear problem (large displacements),
    /// but differently from DoStaticNonlinear, it considers rheonomic constraints (ex. MotionLinkMotorRotationSpeed) 
    /// that can impose steady-state speeds&accelerations to the mechanism, ex. to generate centrifugal forces in turbine blades.
    /// This version uses a nonlinear static analysis solver with default parameters.
    bool DoStaticNonlinearRheonomic(int nsteps = 10, bool verbose = false, std::shared_ptr<MotionStaticNonLinearRheonomicAnalysis::IterationCallback> callback = nullptr);

    /// Finds the position of static equilibrium (and the reactions) starting from the current position.
    /// Since a truncated iterative method is used, you may need to call this method multiple times in case of large
    /// nonlinearities before coming to the precise static solution.
    bool DoStaticRelaxing(int nsteps = 10);

    //
    // SERIALIZATION
    //

    /// Method to allow serialization of transient data to archives.
    virtual void ArchiveOUT(MotionArchiveOut& marchive);

    /// Method to allow deserialization of transient data from archives.
    virtual void ArchiveIN(MotionArchiveIn& marchive);

    /// Process a ".chr" binary file containing the full system object
    /// hierarchy as exported -for example- by the R3D modeler, with motion plug-in version,
    /// or by using the FileWriteMotionR() function.
    int FileProcessMotionR(MotionStreamInBinary& m_file);

    /// Write a ".chr" binary file containing the full system object
    /// hierarchy (bodies, forces, links, etc.) (deprecated function - obsolete)
    int FileWriteMotionR(MotionStreamOutBinary& m_file);

  protected:
    MotionAssembly assembly;

    std::shared_ptr<MotionContactContainer> contact_container;  ///< the container of contacts

    MotionVector<> G_acc;  ///< gravitational acceleration

    bool is_initialized;  ///< if false, an initial setup is required (i.e. a call to SetupInitial)
    bool is_updated;      ///< if false, a new update is required (i.e. a call to Update)

    int ncoords;     ///< number of scalar coordinates (including 4th dimension of quaternions) for all active bodies
    int ndoc;        ///< number of scalar constraints (including constr. on quaternions)
    int nsysvars;    ///< number of variables (coords+lagrangian mult.), i.e. = ncoords+ndoc  for all active bodies
    int ncoords_w;   ///< number of scalar coordinates when using 3 rot. dof. per body;  for all active bodies
    int ndoc_w;      ///< number of scalar constraints  when using 3 rot. dof. per body;  for all active bodies
    int nsysvars_w;  ///< number of variables when using 3 rot. dof. per body; i.e. = ncoords_w+ndoc_w
    int ndof;        ///< number of degrees of freedom, = ncoords-ndoc =  ncoords_w-ndoc_w ,
    int ndoc_w_C;    ///< number of scalar constraints C, when using 3 rot. dof. per body (excluding unilaterals)
    int ndoc_w_D;    ///< number of scalar constraints D, when using 3 rot. dof. per body (only unilaterals)

    double ch_time;  ///< simulation time of the system
    double step;     ///< time step

    double total_time; ///< total times;

    double tol_force;  ///< tolerance for forces (used to obtain a tolerance for impulses)

    int maxiter;  ///< max iterations for nonlinear convergence in DoAssembly()

    bool use_sleeping;  ///< if true, put to sleep objects that come to rest

    // 柔性系统使用完整残差的局部切空间中心差分补齐非线性切线。
    void LoadImplicitTangent(const MotionState& x, const MotionStateDelta& v, double time,
                             double velocity_factor, double position_factor,
                             const MotionVectorDynamic<>& mass_vector,
                             const MotionVectorDynamic<>& reactions);
    MotionKblockGeneric implicit_tangent_block;
    bool implicit_tangent_enabled = false;
    bool implicit_tangent_context_valid = false;
    MotionVectorDynamic<> implicit_mass_vector;
    MotionVectorDynamic<> implicit_reactions;

    std::shared_ptr<MotionSystemDescriptor> descriptor;  ///< system descriptor
    std::shared_ptr<MotionSolver> solver;                ///< solver for DVI or DAE problem

    double min_bounce_speed;                ///< minimum speed for rebounce after impacts. Lower speeds are clamped to 0
    double max_penetration_recovery_speed;  ///< limit for the speed of penetration recovery (positive, speed of exiting)

    size_t stepcount;  ///< internal counter for steps

    int setupcount;  ///< number of calls to the solver's Setup()
    int solvecount;  ///< number of StateSolveCorrection (reset to 0 at each timestep of static analysis)

    bool write_matrix;       ///< write current system matrix to file(s); for debugging
    std::string output_dir;  ///< output directory for writing system matrices

    int ncontacts;  ///< total number of contacts

    collision::MotionCollisionSystemType collision_system_type;                     ///< type of the collision engine
    std::shared_ptr<collision::MotionCollisionSystem> collision_system;             ///< collision engine
    std::vector<std::shared_ptr<CustomCollisionCallback>> collision_callbacks;  ///< user-defined collision callbacks
    std::unique_ptr<MotionMaterialCompositionStrategy> composition_strategy;        /// material composition strategy

    MotionVisualSystem* visual_system;  ///< run-time visualization engine

    // OpenMP
    int nthreads_motion;
    int nthreads_eigen;
    int nthreads_collision;

    // timers for profiling execution speed
    MotionTimer<double> timer_step;       ///< timer for integration step
    MotionTimer<double> timer_advance;    ///< timer for time integration
    MotionTimer<double> timer_ls_solve;   ///< timer for solver (excluding setup phase)
    MotionTimer<double> timer_ls_setup;   ///< timer for solver setup
    MotionTimer<double> timer_jacobian;   ///< timer for computing/loading Jacobian information
    MotionTimer<double> timer_collision;  ///< timer for 碰撞检测
    MotionTimer<double> timer_setup;      ///< timer for system setup
    MotionTimer<double> timer_update;     ///< timer for system update

    std::shared_ptr<MotionTimestepper> timestepper;  ///< time-stepper object

    void EnsureInitialAcceleration();
    std::atomic<InitialAccelerationStatus> initial_acceleration_status = InitialAccelerationStatus::PENDING;

    bool last_err;  ///< indicates error over the last kinematic/dynamics/statics

    MotionVectorDynamic<> applied_forces;  ///< system-wide vector of applied forces (lazy evaluation)
    bool applied_forces_current;       ///< indicates if system-wide vector of forces is up-to-date

    // Friend class declarations

    friend class MotionAssembly;
    friend class MotionBody;
    friend class fea::MotionMesh;

    friend class MotionContactContainerNSC;
    friend class MotionContactContainerSMC;

    friend class MotionVisualSystem;

    friend class modal::MotionModalAssembly;

private:
    std::atomic_bool _stopSolve{false};
    bool _positionAssemblyPerStep = false;   //【刚柔耦合】每步后位置装配（见 SetPositionAssemblyPerStep）

  public:
    
    // ---------------------------
    // 结果数据库
    // ---------------------------
    // 刚体结果
    std::map<std::string, body_history> body_results;
    // 连接副
    std::map<std::string, joint_history> joint_results;
    // 驱动
    std::map<std::string, motion_history> motion_results;
    // marker点
    std::map<std::string, marker_history> marker_results;
    /// Keys are "TYPE:id" to avoid collisions between independent input maps.
    /// Types include SPRING, TORSION_SPRING, TENSION_CABLE, SOFT_STOP,
    /// SCALAR_FORCE, SCALAR_TORQUE, THREE_POINT_FORCE, THREE_POINT_TORQUE,
    /// FORCE and TORQUE. See FindForceResult and ExportForceResultsCSV.
    std::map<std::string, force_element_history> force_results;
    /// 通用命名标量遥测与结果通道（供接触、机电液、航空缓冲器/轮胎、柔体应力等扩展模块直接输出，无需修改 System.h）
    std::map<std::string, ScalarChannelHistory> channel_results;

    // ADM 输入质量和惯量除以 UCF，转换为与力、长度、时间一致的内部单位。
    double adams_ucf = 1.0;
    // 一个模型时间单位对应的秒数，用于按 Hz 判断默认模态阻尼分段。
    double adams_time_unit_seconds = 1.0;

    // 输入时储存的容器
    // Maps the part id to an adams part
    std::map<std::string, adams_part_struct> parts_map;
    //柔性体容器
    std::map<std::string, adams_flex_struct> flex_map;
    //矩阵容器
    std::map<std::string, adams_matrix> matrix_map;
    // Maps the joint id to an adams joint
    // 使用多态关节定义，使万向节、齿轮齿条等特殊副可以保存各自的扩展参数。
    std::map<std::string, std::shared_ptr<adams_joint_struct>> joints_map;
    // Maps the marker id to an adams marker
    std::map<std::string, adams_marker_struct> markers_map;
    // List of adams graphics and their corresponding reference markers
    std::vector<std::vector<std::pair<int, std::string>>> graphics_token_list;
    // Maps the motion id to an adams motion
    std::map<std::string, adams_motion_struct> motions_map;
    // Maps the force id to an adams force
    std::map<std::string, ADMForce> forces_map;
    // Maps the torque id to an adams torque
    std::map<std::string, ADMTorque> torques_map;
    // Maps the spring id to an adams spring
    std::map<std::string, ADMSpring> springs_map;
    std::map<std::string, ADMTensionCable> tension_cables_map;
    std::map<std::string, ADMSoftStop> soft_stops_map;
    // Maps the scalar force id to an adams scalar force
    std::map<std::string, ADMScalarForce> scalar_forces_map;
    // Maps the scalar torque id to an adams scalar torque
    std::map<std::string, ADMScalarTorque> scalar_torques_map;
    // Maps the three-point force id to an adams three-point force
    std::map<std::string, ADMThreePointForce> three_point_forces_map;
    // Maps the three-point torque id to an adams three-point torque
    std::map<std::string, ADMThreePointTorque> three_point_torques_map;
    // Maps the bushing id to an adams bushing
    std::map<std::string, adams_bushing_struct> bushings_map;
    // Maps the contact id to an adams contact
    std::map<std::string, adams_contact_struct> contacts_map;
    // 通用声明式扩展组件输入容器（由 MotionExtensionRegistry 自注册构建器解析，无需修改 ParserAdams.cpp）
    std::map<std::string, ExtensionComponentSpec> extensions_map;
    //场力元容器
    std::map<std::string, ADMFieldElement> field_map;


    // 求解器初始化
    SimulationConfig config;

    // 输出载荷文件设置
    std::vector<LoadExportTask> tasks;

    void RequestStopSolve() noexcept { _stopSolve.store(true, std::memory_order_release); }

    bool IsStopSolveRequested() const noexcept { return _stopSolve.load(std::memory_order_acquire); }

    void ResetStopSolve() noexcept { _stopSolve.store(false, std::memory_order_release); }

    ///【刚柔耦合】每步后位置装配（投影回约束流形）。Euler 隐式线性化只在速度层满足
    /// 约束，旋转副的非线性项使位置级约束每步漏 O(ω²·dt·L)——含模态装配体的机构
    /// 实测关节间隙漂 0.6~1.7mm（副孔偏心），每步 DoAssembly(POSITION) 压到 ~0.01mm。
    /// 默认关；含柔体求解时由 GUI 置开（纯刚体模型维持原行为）。
    void SetPositionAssemblyPerStep(bool on) noexcept { _positionAssemblyPerStep = on; }

    bool IsPositionAssemblyPerStep() const noexcept { return _positionAssemblyPerStep; }

    // 调试求解器
    void RunSimulation(double& timestep);

    // 初始化求解器
    void InitSolver(const SimulationConfig& config);

    // 开始计算
    void StartSolver(const SimulationConfig& config);

    // 保存计算结果
    /// 初始化当前状态的加速度和约束反力，不推进正式积分。
    /// 初始位置/速度须满足约束；用户载荷回调须与求解器试算契约一致（求值不推进历史）。
    void InitializeInitialAcceleration();
    /// 修改子对象初始条件或载荷后调用；继续已有仿真不需要调用。
    void InvalidateInitialAcceleration();
    InitialAccelerationStatus GetInitialAccelerationStatus() const { return initial_acceleration_status; }

    void RecordStepResults();

    /// Clear sampled outputs without removing the model or input definitions.
    void ClearRecordedResults();
    const force_element_history* FindForceResult(const std::string& type, const std::string& id) const;
    /// Export all force histories. Throws on an inaccessible output file/write
    /// failure; CSV values remain in the system's consistent units.
    void ExportForceResultsCSV(const std::string& filename) const;

    /// 注册命名标量输出通道（在 RecordStepResults 时自动采样并校验有限性；保留跨越 InitSolver/ClearRecordedResults）
    void RegisterOutputChannel(const std::string& name,
                               const std::string& unit,
                               ScalarChannelCallback evaluator,
                               const std::string& description = "");
    void UnregisterOutputChannel(const std::string& name);
    void ClearOutputChannels();
    const ScalarChannelHistory* FindChannelResult(const std::string& name) const;
    void ExportChannelResultsCSV(const std::string& filename) const;

    /// 注册步进事件与变拓扑钩子（用于过零事件定位、起落架上下锁切换与条件停机）
    void RegisterStepEventHook(std::shared_ptr<MotionStepEventHook> hook);
    void UnregisterStepEventHook(const std::shared_ptr<MotionStepEventHook>& hook);
    void ClearStepEventHooks();
    void ReassembleAfterTopologyChange();

    // 获取连接副对应的运动学参数
    void FillKinematicsFromMarker(MotionMarker* marker, state_kinematic& s);
    // 根据frame获取相应的坐标信息
    void FillKinematicsFromFrame(const MotionFrameMoving<>& frame, state_kinematic& ou);

    // 获取连接副对应的类型
    std::string GetJointType(const std::shared_ptr<MotionLinkBase>& link)
    {
        if (std::dynamic_pointer_cast<MotionLinkCable>(link))
            return "CABLE";
        if (std::dynamic_pointer_cast<MotionLinkCurveOnCurve>(link))
            return "CURVEONCURVE";
        if (std::dynamic_pointer_cast<MotionLinkLockRevolute>(link))
            return "REVOLUTE";
        if (std::dynamic_pointer_cast<MotionLinkLockPrismatic>(link))
            return "TRANSLATIONAL";
        if (std::dynamic_pointer_cast<MotionLinkLockPointLine>(link))
            return "POINTLINE";
        if (std::dynamic_pointer_cast<MotionLinkLockSpherical>(link))
            return "SPHERICAL";
        if (std::dynamic_pointer_cast<MotionLinkLockCylindrical>(link))
            return "CYLINDRICAL";
        if (std::dynamic_pointer_cast<MotionLinkLockPointPlane>(link))
            return "POINTPLANE";
        if (std::dynamic_pointer_cast<MotionLinkLockLock>(link))
            return "FIXED";
        if (std::dynamic_pointer_cast<MotionLinkLockOrientation>(link))
            return "ORIENTATION";
        if (std::dynamic_pointer_cast<MotionLinkScrew>(link))
            return "SCREW";

        if (std::dynamic_pointer_cast<MotionLinkRevolute>(link))
            return "REVOLUTE";
        if (std::dynamic_pointer_cast<MotionLinkGear>(link))
            return "GEAR";
        if (std::dynamic_pointer_cast<MotionLinkRackpinion>(link))
            return "RACKPIN";
        if (std::dynamic_pointer_cast<MotionLinkMatePlane>(link))
            return "PLANAR";
        if (std::dynamic_pointer_cast<MotionLinkMateParallel>(link))
            return "PARALLEL";
        if (std::dynamic_pointer_cast<MotionLinkMateOrthogonal>(link))
            return "PERPENDICULAR";
        if (std::dynamic_pointer_cast<MotionLinkUniversal>(link))
            return "UNIVERSAL";
        if (std::dynamic_pointer_cast<MotionLinkConstantVelocity>(link))
            return "CONVEL";

        return "UNKNOWN";
    }

    // 输出载荷文件
    void ExportLoadFile(std::string& filename, std::vector<LoadExportTask>& tasks);

  private:
    struct OutputChannelDef {
        std::string name;
        std::string unit;
        std::string description;
        ScalarChannelCallback evaluator;
    };
    std::map<std::string, OutputChannelDef> m_output_channel_defs;
    std::vector<std::shared_ptr<MotionStepEventHook>> m_step_event_hooks;
    ProgressCallback progress_callback = nullptr;
    void RecordForceElementResults();
    void RecordChannelResults();
    void NotifyBeforeStepHooks(double time, double& step_dt);
    StepEventAction ProcessAfterStepHooks(double prev_time, double current_time);
    bool HasUnilateralForceElements() const;

  public:
    void SetProgressCallback(ProgressCallback cb) { progress_callback = cb; }

};

MOTION_CLASS_VERSION(MotionSystem, 1)

}  // end namespace motion

#endif
