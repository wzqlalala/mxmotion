#pragma once
#pragma execution_character_set("utf-8")

#include "NativeMotionCables.h"
#include "motion/fea/CableLine.h"
#include <cmath>

namespace MotionOcc {
// 在接受子步前检验实际线缆自由度。刚体两端仍可满足约束，内部节点却已失稳。
// 只拦截数量级异常，长度以整根线缆的参考长度归一，兼容非均匀划分。
// 该数值保护不用于判定材料拉伸极限或线束合格性。
inline bool checkFlexibleCableState(const NativeCableRuntimeSet& cables, QString& problem) {
    for (const auto& cable : cables.flexibleCables) {
        const auto check=cable.line->CheckState();
        if (check.invalidNode>=0) {
            problem=QStringLiteral("柔性线缆 %1 第 %2 个节点的位置或速度无效。").arg(cable.id).arg(check.invalidNode+1);
            return false;
        }
        if (check.excessiveStretch) {
            problem = QStringLiteral("柔性线缆 %1 当前折线长 %2 mm 超过参考长 %3 mm 的 10 倍，求解可能失稳。请检查单位、夹持、接触和积分步长。")
                .arg(cable.id).arg(check.chordSumMm,0,'g',8).arg(cable.line->RestLengthMm(),0,'g',8);
            return false;
        }
    }
    return true;
}
} // namespace MotionOcc
