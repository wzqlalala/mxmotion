#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <vector>

namespace motion {
namespace fea {

struct CableContactReading {
    std::array<double, 3> resultantN{};
    double normalN = 0.;
    double tangentialN = 0.;
    double depthMm = 0.;
    double totalDepthMm = 0.;
    double lossW = 0.;
    int count = 0;
};

// 同一输出时刻的分段极值。区间按首端到尾端编号，极值不一定来自同一截面。
// 轴力有符号，拉为正。弯矩及扭矩取模。应力和扭矩仅在对应标志为真时有定义。
struct CableSegmentOutput {
    double startMm = 0.;
    double endMm = 0.;
    double bendStationMm = 0.;
    std::array<double,3> bendPointMm{};
    double curvaturePerMm = 0.;
    double minAxialN = 0.;
    double maxAxialN = 0.;
    double bendingNmm = 0.;
    double torsionNmm = 0.;
    double stressMPa = 0.;
    // 共旋梁逐端的弹性轴向应变及材料轴曲率。端序 I、J，不能对移动极值做循环计数。
    // 仅有物理截面的共旋梁填写，ANCF 与直接输入刚度的线缆不可据此计算外缘应变。
    std::array<double,2> axialStrain{}, bendYPerMm{}, bendZPerMm{};
};

inline double cableBendPercent(double curvaturePerMm, double minRadiusMm) {
    return 100.*curvaturePerMm*minRadiusMm;
}

// 升序提交已接受的帧，可以直接复核已存档的数据，无需持有原求解系统。
// 峰值相等时保留最早时刻和最靠近首端的单元。计数按帧，避免一个弯曲点跨单元被重复统计。
struct CableBendHistory {
    double limitMm = 0.;
    double peakPerMm = 0.;
    double peakTimeS = 0.;
    double lastTimeS = 0.;
    double firstOverTimeS = 0.;
    std::size_t peakSegment = 0;
    std::size_t peakFrame = 0;
    std::size_t firstOverFrame = 0;
    std::size_t frames = 0;
    std::size_t overFrames = 0;
    std::size_t segments = 0;

    explicit CableBendHistory(double limit) : limitMm(limit) {
        if (!std::isfinite(limit) || limit<0.) throw std::invalid_argument("弯曲半径下限无效。");
    }
    bool hasLimit() const { return limitMm>0.; }
    bool exceeds(double curvaturePerMm) const {
        return hasLimit() && curvaturePerMm*limitMm > 1.+1.e-9;
    }
    void append(double timeS, const double* valuesPerMm, std::size_t count) {
        if (!valuesPerMm || !count || !std::isfinite(timeS) ||
            (frames && (timeS<=lastTimeS || count!=segments)))
            throw std::invalid_argument("单元数或线缆输出时刻不一致。");
        std::size_t pos=0;
        for (std::size_t i=0;i<count;++i) {
            const double k=valuesPerMm[i];
            if (!std::isfinite(k) || k<0.) throw std::invalid_argument("单元曲率无效。");
            if (k>valuesPerMm[pos]) pos=i;
        }
        if (!frames || valuesPerMm[pos]>peakPerMm) {
            peakPerMm=valuesPerMm[pos];
            peakFrame=frames;
            peakSegment=pos;
            peakTimeS=timeS;
        }
        if (exceeds(valuesPerMm[pos])) {
            if (!overFrames) {
                firstOverFrame=frames;
                firstOverTimeS=timeS;
            }
            ++overFrames;
        }
        segments=count;
        lastTimeS=timeS;
        ++frames;
    }
};

struct CableLineOutput {
    CableContactReading contact;
    double timeS = 0.0;
    double maxTensionN = 0.0;
    double minTensionN = 0.0;
    double maxBendingMomentNmm = 0.0;
    double maxTorsionalMomentNmm = 0.0;
    double maxEquivalentStressMPa = 0.0;
    double lengthMm = 0.0;
    double maxCurvaturePerMm = 0.0;
    double criticalAbscissaMm = 0.0;
    std::array<double, 3> criticalPointMm{};
    std::vector<std::array<double, 3>> waypointForcesN;
    std::vector<std::array<double, 3>> waypointTorquesNmm;
    double endTensionIN = 0.0;
    double endTensionJN = 0.0;
    // 按有效夹具的绑定顺序保存安装点。自由端没有受载点。
    std::vector<std::array<double,3>> mountPointsMm;
    std::array<double, 3> clampForceIN{0.0, 0.0, 0.0};
    std::array<double, 3> clampTorqueINmm{0.0, 0.0, 0.0};
    std::array<double, 3> clampForceJN{0.0, 0.0, 0.0};
    std::array<double, 3> clampTorqueJNmm{0.0, 0.0, 0.0};
    bool hasStress = false;
    bool hasTorsion = false;
    // 世界系节点按材料次序排列。净距检查、轨迹导出均可脱离显示网格。
    std::vector<std::array<double,3>> nodePositionsMm;
    std::vector<CableSegmentOutput> segments;
};

} // namespace fea
} // namespace motion
