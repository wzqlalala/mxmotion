#ifndef MOTION_SMART_CONTACT_SHAPE_BUILDER_H
#define MOTION_SMART_CONTACT_SHAPE_BUILDER_H

#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include "motion/core/ApiCE.h"
#include "motion/core/Vector.h"

namespace motion {

class MotionBody;
class MotionMaterialSurface;

namespace collision {

enum class ContactGeometryMode {
    Auto = 0,
    ExactMesh = 1,
    ConvexHull = 2
};

struct SmartContactSubMeshView {
    const std::vector<double>* nodes = nullptr;
    const std::vector<int>* triangles = nullptr;
};

struct SmartContactBuildStats {
    int totalShapes = 0;
    int convexParts = 0;
    int steppedZParts = 0;
    int steppedZCells = 0;
    int hacdParts = 0;
    int hacdHulls = 0;
    int cacheHits = 0;
    std::int64_t elapsedMs = 0;
    std::vector<std::pair<int, double>> nonSteppedRatios;
};

/// 评估单个闭合零件子网格的实心体积凸度比 (meshVol / convexHullVol)，
/// 采用 26 方向极值采样与确定性符号微扰 3D 凸包，亚毫秒完成且免疫共面退化。
MotionApi double EvaluateSubPartSolidFillRatio(const std::vector<double>& nodes,
                                               const std::vector<int>& triangles,
                                               bool& outDegenerateFlat);

/// 为接触刚体按几何模式构建最优碰撞形状：
/// - ConvexHull：多子件分别构建实心凸包；
/// - Auto：固定体保持外部静态精确 BVH（不覆盖）；动态体逐子件按
///   SteppedZ 分层凸棱柱 -> 体积凸度比 >= 0.88 单凸包 -> 哈希缓存均衡 HACDv2 自动路由。
MotionApi bool BuildSmartContactCollisionShapes(std::shared_ptr<MotionBody> body,
                                                std::shared_ptr<MotionMaterialSurface> material,
                                                const std::vector<SmartContactSubMeshView>& subMeshes,
                                                ContactGeometryMode mode,
                                                bool isFixed,
                                                SmartContactBuildStats* outStats = nullptr);

}  // namespace collision
}  // namespace motion

#endif
