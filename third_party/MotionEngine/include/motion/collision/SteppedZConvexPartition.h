#ifndef MOTION_STEPPED_Z_CONVEX_PARTITION_H
#define MOTION_STEPPED_Z_CONVEX_PARTITION_H

#include <string>
#include <vector>

#include "motion/core/Vector.h"
#include "motion/geometry/TriangleMesh.h"

namespace motion {
namespace collision {

/// 分层凸棱柱碰撞分片结果。
/// 输入限定为封闭的直拉伸（prismatic）三角网格：所有顶点落在有限的 Z 高度级
/// 上，面片要么水平（端盖），要么竖直（侧壁）。实现思路（对齐 Codex 移植文档
/// §3，用网格截面替代 OCC Common 取截面）：
///  1. 闭合流形校验 + 精确体积（散度定理）；
///  2. 顶点 Z 聚类得到高度级 z0<z1<...<zm，相邻两级为一层；
///  3. 每层取中间高度截面：竖直三角形与平面求交得线段，拼成闭合环；
///  4. 环独立耳切三角化，按奇偶包含规则保留材料三角形（孔/槽自然为空）；
///  5. 三角形合并为 ≤12 顶点凸多边形（文档 §3.4），挤出成有限厚度凸棱柱；
///  6. 累计体积与网格精确体积比对（容差 0.2%），不符即失败回退。
/// 分片精确贴合原始网格（内接于圆弧，弦差即网格离散误差），无 HACD 凸包的
/// 外凸胖度问题；结果只依赖三角形集合，与输入顺序无关。
struct MotionSteppedZPartition {
    /// 每片：先下端盖逆时针多边形顶点，再同序上端盖顶点（网格自身坐标系）。
    std::vector<std::vector<MotionVector<>>> cells;
    double volume = 0;      ///< 分片累计体积
    double mesh_volume = 0; ///< 原网格精确体积（有向体积取绝对值）
};

/// 尝试把封闭三角网格分解为分层凸棱柱。
/// inset（mm，≥0）：碰撞棱柱多边形向内收缩的安全内缩量（文档 §7.2"安全内缩"）。
/// 网格离散的凹孔按弦内接会小于设计孔径（差约一个弦弓高），与凸弧的弦内接
/// 多边形叠加可产生虚假干涉（把设计间隙变成 0.2~0.3mm 的楔形穿透）；配合
/// 刚性驱动约束时令接触 LCP 不可行。向内收缩所有凸棱柱（凸特征变小、凹孔
/// 变大，两方向都安全）可恢复间隙。体积校验在收缩前进行（网格保真度），
/// 收缩只作用于碰撞代理。返回 false 表示几何不支持，调用方必须回退。
MotionApi bool BuildSteppedZConvexPartition(const geometry::MotionTriangleMesh& mesh,
                                  MotionSteppedZPartition& out,
                                  std::string* why_not = nullptr,
                                  double inset = 0.0);

}  // end namespace collision
}  // end namespace motion

#endif
