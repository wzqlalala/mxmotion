#pragma once

#include <Eigen/Core>
#include <array>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace motion {
class MotionBody;
class MotionLoadable;
class MotionSystem;
class MotionVariables;

namespace flex_contact {

// 所有输入均为一致单位 mm、kg、s、mN。参考节点与振型方向属于同一初始世界系。
struct Mesh {
    std::vector<Eigen::Vector3d> points_mm;
    std::vector<std::array<int,3>> faces;  // 外表面三角形，零起始行号
    Eigen::MatrixXd shapes;                // 3N × m，不含刚体或静态约束列
};

struct Modes {
    MotionVariables* variables = nullptr;   // 借用缩减体实际的模态变量
    std::function<unsigned()> offset;
    std::function<Eigen::VectorXd()> q;
    std::function<Eigen::VectorXd()> qdot;
};

class Surface;
using SurfacePtr = std::shared_ptr<Surface>;

/// 以当前刚性标架为参考。后续每次残差、切线与输出均使用完整的当前试探状态。
SurfacePtr makeSurface(const std::shared_ptr<MotionBody>& frame, const Mesh& initial,
                       const Modes& modes = Modes());

enum class Sampling { Balanced, Action, Base };

struct Parameters {
    double stiffness_mN_mm_n = 0.;  // mN/mm^n，每个采样点
    double exponent = 1.;
    double damping_mNs_mm = 0.;
    double fullDepth_mm = .1;        // 阻尼渐入至全值的压入量
    double muStatic = 0.;
    double muDynamic = 0.;
    double transition_mm_s = .1;
    double sliding_mm_s = 1.;
    Sampling sampling = Sampling::Balanced;
};

// 合力作用于第一侧。代表点、单位法向、弹性位移与滑速取最大压入处。
// count 为零时代表点无效。非零压入在快速卸载时也可能没有法向载荷。
struct Reading {
    int count = 0;
    double normal_mN = 0., friction_mN = 0., depth_mm = 0., totalDepth_mm = 0.;
    double slip_mm_s = 0., loss_mNmm_s = 0., power_mNmm_s = 0., elasticEnergy_mNmm = 0.;
    Eigen::Vector3d point_mm = Eigen::Vector3d::Zero();
    Eigen::Vector3d normal = Eigen::Vector3d::Zero();
    Eigen::Vector3d force_mN = Eigen::Vector3d::Zero();
    Eigen::Vector3d tangent_mN = Eigen::Vector3d::Zero();
    Eigen::Vector3d displacementA_mm = Eigen::Vector3d::Zero();
    Eigen::Vector3d displacementB_mm = Eigen::Vector3d::Zero();
};

struct Pair {
    std::function<Reading()> read;
};

/// 单对、单次装配。id 同时是扩展键和结果通道前缀，不能重复。
Pair addPair(MotionSystem& sys, const std::string& id, const SurfacePtr& action,
             const SurfacePtr& base, const Parameters& material);

// 线缆球心与变形面。单点输入 mN/mm、mN·s/mm，分布输入 mN/mm²、mN·s/mm²。
// 仅分布模式提供第二个节点，安装弦积分权重与材料原长、当前弧长相互独立。
struct CableSpan {
    std::shared_ptr<MotionLoadable> first, second;
    double radius_mm = 0.;
    double installation_mm = 0.;
    int intervals = 1;
};
Pair addCableContact(MotionSystem& sys, const std::string& id, const CableSpan& cable,
                     const SurfacePtr& base, const Parameters& material);

} // namespace flex_contact
} // namespace motion
