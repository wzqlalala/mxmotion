#pragma once

#include "motion/fea/CableOutput.h"
#include "motion/fea/CableSection.h"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace motion {
namespace fea {

// 只用于显示和截面包络。两个单元端和各自外缘取最大绝对值，不能用来对固定纤维计数。
inline double cableMaxAbsNormalStrain(const CableSection& s, const CableSegmentOutput& line) {
    const bool rect = s.kind == CableSectionKind::Rectangular;
    if (rect ? !(s.widthYMm > 0. && s.thicknessZMm > 0.)
             : s.kind != CableSectionKind::Circular || !(s.outerRadiusMm > 0.))
        throw std::invalid_argument("纵向正应变包络需要实际的圆形或矩形截面。");
    double value = 0.;
    for (int end = 0; end < 2; ++end) {
        const double ky = line.bendYPerMm[end], kz = line.bendZPerMm[end];
        const double bend = rect ? .5*(s.thicknessZMm*std::abs(ky)+s.widthYMm*std::abs(kz))
                                 : s.outerRadiusMm*std::hypot(ky,kz);
        const double peak = std::abs(line.axialStrain[end]) + bend;
        if (!std::isfinite(peak))
            throw std::invalid_argument("截面正应变无效。");
        value = std::max(peak,value);
    }
    return value;
}

// 全部应变均为无量纲工程应变。横坐标为应变幅（半范围），寿命单位为整循环。
struct CableLifePoint {
    double amplitudeStrain = 0.;
    double cyclesToFailure = 0.;
};

// 实测曲线须对应同一线缆、应变定义、环境和失效判据，在指定均值区间内直接适用。
// 均值区间是适用性检查，不代表软件已修正平均应力或拟合材料参数。
struct CableStrainLifeCurve {
    std::string source, conditions;
    double minMeanStrain = 0., maxMeanStrain = 0.;
    std::vector<CableLifePoint> points;
};

struct CableCycleOptions {
    bool repeatBlock = false;                 // 调用方确认所选窗口是完整、可重复的载荷块
    double closureToleranceStrain = 1.e-6;    // 各固定纤维首尾应变差的绝对上限
    std::size_t repetitions = 1;
    CableStrainLifeCurve curve;
    // 三项均为 -1 时在全线筛查。指定材料点须同时填写三个从 0 开始的下标。
    int segment = -1, end = -1, fiber = -1;
    double rangeFloorStrain = 0.;  // 仅供分层统计，不改变原始谱、曲线覆盖或损伤
};

// 下标均从 0 起。闭合块中 endFrame < startFrame 表示跨过了块边界。
struct CableRainflowCycle {
    std::size_t startFrame = 0, endFrame = 0;
    double amplitudeStrain = 0., meanStrain = 0., count = 0., damage = 0.;
    double rangeStrain() const { return 2.*amplitudeStrain; }
};

struct CableFiberResult {
    std::size_t segment = 0, end = 0, fiber = 0, minFrame = 0, maxFrame = 0;
    double yMm = 0., zMm = 0.;
    double minStrain = 0., maxStrain = 0., minStressMPa = 0., maxStressMPa = 0.;
    double peakAmplitudeStrain = 0., cycleCount = 0., damage = 0.;
    double cycleCountAtOrAboveFloor = 0.;  // 范围不小于 rangeFloorStrain 的整、半循环总数
};

struct CableCycleStudyResult {
    bool closed = false, hasDamage = false, hasLife = false;
    std::string issue;
    double closureErrorStrain = 0.;
    double damagePerBlock = 0.;  // hasDamage 时有效，开放历史为该段损伤
    double damageAtRepetitions = 0., blocksToFailure = 0.;  // 仅 hasLife 时有效
    std::vector<CableFiberResult> criticalBySegment; // 指定材料点时为空，仅返回该点的 critical
    CableFiberResult critical;
    std::vector<double> strainHistory, stressHistoryMPa;  // critical 的逐帧有符号结果
    std::vector<CableRainflowCycle> cycles;
};

namespace CableCycleDetail {
// 零范围与雨流计数使用相同的舍入界限。非零首尾差不能作为人为的回程。
// 若整个记录的极值都落在两端点之间，拼接首尾会凭空形成一个整周期。
constexpr double zeroRangeStrain = 2.e-12;
template<class Sample>
inline bool hasReturnExcursion(std::size_t count,double first,double last,Sample at) {
    if (std::abs(last-first)<=zeroRangeStrain) return true;
    const double lo=std::min(first,last),hi=std::max(first,last);
    for (std::size_t i=1;i+1<count;++i) {
        const double x=at(i);
        if (x-hi>zeroRangeStrain || lo-x>zeroRangeStrain) return true;
    }
    return false;
}
} // namespace CableCycleDetail

// ASTM E1049 三点雨流。开放信号保留残余半循环。明确重复时，末样本与首样本视为
// 同一相位，从最高峰开始绕行一周，仅计整循环。返回的帧号仍指向原始时程。
inline std::vector<CableRainflowCycle> countCableCycles(const std::vector<double>& strains,
                                                       bool closed = false,
                                                       double closureToleranceStrain = 0.) {
    if (strains.size() < (closed ? 3u : 2u) ||
        !std::isfinite(closureToleranceStrain) || closureToleranceStrain < 0.)
        throw std::invalid_argument("应变采样点不足或首尾闭合容差无效。");
    for (double s : strains)
        if (!std::isfinite(s)) throw std::invalid_argument("应变时程含非有限值。");
    if (closed && std::abs(strains.back()-strains.front()) > closureToleranceStrain)
        throw std::invalid_argument("重复块首尾应变不闭合。");

    if (closed && !CableCycleDetail::hasReturnExcursion(strains.size(),strains.front(),strains.back(),
            [&](std::size_t i){return strains[i];}))
        throw std::invalid_argument("首尾差虽在容差内，但未检测到有效回程。");

    const std::size_t n = strains.size() - (closed ? 1 : 0);
    std::size_t i = closed ? std::max_element(strains.begin(), strains.end()-1)-strains.begin() : 0;
    std::vector<std::size_t> turns;
    for (std::size_t step=0; step<strains.size(); ++step, i=(i+1==n ? 0 : i+1)) {
        const std::size_t k = turns.size();
        if (k && strains[i] == strains[turns.back()]) continue; // 平台取最早帧
        if (k >= 2 && (strains[i] > strains[turns.back()]) ==
                      (strains[turns.back()] > strains[turns[k-2]]))
            turns.back() = i;
        else
            turns.push_back(i);
    }

    std::vector<CableRainflowCycle> cycles;
    const auto record = [&](std::size_t a, std::size_t b, double count) {
        const double range = std::abs(strains[a]-strains[b]);
        if (!std::isfinite(range)) throw std::invalid_argument("应变范围溢出。");
        // 仅去除舍入量级的零幅，不能以曲线最低幅值作为噪声门槛。
        if (range > CableCycleDetail::zeroRangeStrain)
            cycles.push_back({a,b,.5*range,.5*strains[a]+.5*strains[b],count,0.});
    };
    // 用 turns 的已读部分作为栈。每个转折点只入栈、出栈一次。
    std::size_t top = 0;
    for (std::size_t current : turns) {
        turns[top++] = current;
        while (top >= 3) {
            const std::size_t a = turns[top-3], b = turns[top-2];
            if (std::abs(strains[current]-strains[b]) < std::abs(strains[b]-strains[a])) break;
            if (!closed && top == 3) {
                record(a,b,.5);
                turns[0] = b;
                turns[1] = current;
                top = 2;
            } else {
                record(a,b,1.);
                top -= 2;
                turns[top-1] = current;
            }
        }
    }
    if (!closed)
        for (std::size_t j=1; j<top; ++j) record(turns[j-1],turns[j],.5);
    return cycles;
}

namespace CableCycleDetail {

inline std::string curveIssue(const CableStrainLifeCurve& c) {
    if (c.points.empty()) return "未提供应变幅寿命曲线，仅报告响应和循环。";
    if (c.source.find_first_not_of(" \t\r\n")==std::string::npos ||
        c.conditions.find_first_not_of(" \t\r\n")==std::string::npos)
        return "曲线缺少来源或适用工况。";
    if (!std::isfinite(c.minMeanStrain) || !std::isfinite(c.maxMeanStrain) ||
        c.minMeanStrain > c.maxMeanStrain)
        return "曲线的平均应变适用区间无效。";
    if (c.points.size()<2) return "应变幅寿命曲线至少需要两个点。";
    double lastAmp = 0., lastLife = std::numeric_limits<double>::infinity();
    for (const auto& p : c.points) {
        if (!std::isfinite(p.amplitudeStrain) || p.amplitudeStrain <= lastAmp ||
            !(p.cyclesToFailure > 0. && p.cyclesToFailure < lastLife))
            return "应变幅须为递增的有限正数，破坏循环数须为递减的有限正数。";
        lastAmp = p.amplitudeStrain;
        lastLife = p.cyclesToFailure;
    }
    return {};
}

// 先检查平均应变与幅值，再逐循环双对数内插。只允许浮点舍入差，不外推、不分箱。
inline const char* damage(const CableStrainLifeCurve& c, CableRainflowCycle& cycle) {
    const double a = cycle.amplitudeStrain, m = cycle.meanStrain;
    const double tol = 16.*std::numeric_limits<double>::epsilon();
    const double mt = tol*std::max(a,std::abs(m));
    if (m < c.minMeanStrain-mt || m > c.maxMeanStrain+mt)
        return "平均应变超出曲线适用区间";
    if (a < c.points.front().amplitudeStrain-tol*a || a > c.points.back().amplitudeStrain+tol*a)
        return "应变幅超出曲线适用区间";
    const auto it = std::lower_bound(c.points.begin(),c.points.end(),a,
        [](const CableLifePoint& p,double x) { return p.amplitudeStrain < x; });
    double life = c.points.back().cyclesToFailure;
    if (it != c.points.end()) {
        life = it->cyclesToFailure;
        if (it != c.points.begin() && a < it->amplitudeStrain) {
            const auto& low = *(it-1);
            const double t = std::log(a/low.amplitudeStrain)/std::log(it->amplitudeStrain/low.amplitudeStrain);
            life = std::exp((1.-t)*std::log(low.cyclesToFailure)+t*std::log(it->cyclesToFailure));
        }
    }
    cycle.damage = cycle.count/life;
    if (!(cycle.damage > 0.) || !std::isfinite(cycle.damage)) return "损伤计算溢出";
    return nullptr;
}

inline std::vector<CableFiberResult> sectionFibers(const CableSection& p) {
    const auto valid = [](double value) { return std::isfinite(value) && value>0.; };
    const bool rect = p.kind == CableSectionKind::Rectangular;
    if ((!rect && p.kind != CableSectionKind::Circular) || !valid(p.youngModulusMPa) ||
        (rect ? !valid(p.widthYMm) || !valid(p.thicknessZMm) : !valid(p.outerRadiusMm)))
        throw std::invalid_argument("需提供有效的圆形或矩形物理截面及弹性模量。");
    std::vector<CableFiberResult> fibers(rect ? 4 : 32);
    for (std::size_t i=0; i<fibers.size(); ++i) {
        auto& f = fibers[i];
        f.fiber = i;
        if (rect) {
            f.yMm = (i==0 || i==3 ? .5 : -.5)*p.widthYMm;
            f.zMm = (i<2 ? .5 : -.5)*p.thicknessZMm;
        } else {
            const double angle = 2.*CableSectionDetail::kPi*i/fibers.size();
            f.yMm = (i==8 || i==24) ? 0. : p.outerRadiusMm*std::cos(angle);
            f.zMm = (i==0 || i==16) ? 0. : p.outerRadiusMm*std::sin(angle);
        }
    }
    return fibers;
}

inline double strain(const CableSegmentOutput& s, const CableFiberResult& f) {
    return s.axialStrain[f.end] + s.bendYPerMm[f.end]*f.zMm - s.bendZPerMm[f.end]*f.yMm;
}

} // namespace CableCycleDetail

// frames[采样帧][固定单元] 仅接收具有截面材料方向的共旋梁，调用方须核实求解类型
// 和归档通道。轴向应变及两向弯曲应变沿单元线性变化，检查两端，夹具两侧独立。
// 矩形检查四角，圆形从 +Y 向 +Z 离散 32 处。只估算纵向弹性响应，不含扭转、
// 层间滑移和局部应力集中。离散测点的最大损伤不保证等于连续体的最大损伤。
inline CableCycleStudyResult studyCableCycles(const std::vector<double>& timesS,
                                              const std::vector<std::vector<CableSegmentOutput>>& frames,
                                              const CableSection& section,
                                              const CableCycleOptions& options = {}) {
    using namespace CableCycleDetail;
    if (timesS.size()<2 || timesS.size()!=frames.size() || frames.front().empty())
        throw std::invalid_argument("线缆时程至少需要两个时刻且每帧均须包含单元数据。");
    const std::size_t segments = frames.front().size();
    for (std::size_t i=0; i<timesS.size(); ++i)
        if (!std::isfinite(timesS[i]) || (i && timesS[i]<=timesS[i-1]) || frames[i].size()!=segments)
            throw std::invalid_argument("线缆输出时刻须严格递增且单元数须保持一致。");
    if (!options.repetitions || !std::isfinite(options.closureToleranceStrain) ||
        options.closureToleranceStrain < 0.)
        throw std::invalid_argument("重复块数须为正整数，闭合容差须为非负有限数。");
    if (!std::isfinite(options.rangeFloorStrain) || options.rangeFloorStrain < 0.)
        throw std::invalid_argument("应变范围统计下限须为非负有限数。");

    CableCycleStudyResult result;
    auto fibers = sectionFibers(section);
    const bool selected = options.segment!=-1 || options.end!=-1 || options.fiber!=-1;
    if (selected) {
        if (options.segment<0 || std::size_t(options.segment)>=segments || options.end<0 || options.end>1 ||
            options.fiber<0 || std::size_t(options.fiber)>=fibers.size())
            throw std::invalid_argument("请同时指定有效的单元、端面和截面纤维。");
        const auto point = fibers[options.fiber];
        fibers.assign(1,point);
    }
    const std::size_t firstSegment = selected ? std::size_t(options.segment) : 0;
    const std::size_t count = selected ? 1 : segments;
    bool hasReturn=true;
    const int firstEnd = selected ? options.end : 0, pastEnd = selected ? options.end+1 : 2;
    for (std::size_t s=firstSegment; s<firstSegment+count; ++s) {
        for (int end=firstEnd; end<pastEnd; ++end) {
            for (auto f : fibers) {
                f.end = end;
                const double a=strain(frames.front()[s],f),b=strain(frames.back()[s],f);
                const double delta=a-b;
                if (options.repeatBlock && hasReturn)
                    hasReturn=hasReturnExcursion(frames.size(),a,b,[&](std::size_t i){
                        return strain(frames[i][s],f);
                    });
                if (!std::isfinite(delta)) throw std::invalid_argument("首尾截面应变无效。");
                result.closureErrorStrain = std::max(result.closureErrorStrain,std::abs(delta));
            }
        }
    }
    result.closed = options.repeatBlock && frames.size()>=3 &&
                    result.closureErrorStrain<=options.closureToleranceStrain;
    if (options.repeatBlock && !result.closed)
        result.issue = "首尾应变未闭合或不足三帧，按开放时程计数，不能推算重复块寿命。";

    if (result.closed && !hasReturn) {
        result.closed=false;
        result.issue="部分材料点未检测到有效回程，按开放时程计数。请选择完整的往复时段。";
    }

    std::string issue = curveIssue(options.curve);
    std::vector<CableFiberResult> byAmplitude(count), byDamage(count);
    std::vector<double> history(frames.size());
    const auto readHistory = [&](const CableFiberResult& f) {
        for (std::size_t t=0; t<frames.size(); ++t)
            history[t] = strain(frames[t][f.segment],f);
    };
    for (std::size_t s=firstSegment; s<firstSegment+count; ++s) {
        const std::size_t index = s-firstSegment;
        for (int end=firstEnd; end<pastEnd; ++end) {
            for (auto f : fibers) {
                f.segment = s;
                f.end = end;
                readHistory(f);
                auto cycles = countCableCycles(history,result.closed,options.closureToleranceStrain);
                f.minFrame = std::min_element(history.begin(),history.end())-history.begin();
                f.maxFrame = std::max_element(history.begin(),history.end())-history.begin();
                f.minStrain = history[f.minFrame];
                f.maxStrain = history[f.maxFrame];
                f.minStressMPa = section.youngModulusMPa*f.minStrain;
                f.maxStressMPa = section.youngModulusMPa*f.maxStrain;
                if (!std::isfinite(f.minStressMPa) || !std::isfinite(f.maxStressMPa))
                    throw std::invalid_argument("线缆纤维正应力溢出。");
                for (auto& c : cycles) {
                    f.peakAmplitudeStrain = std::max(f.peakAmplitudeStrain,c.amplitudeStrain);
                    f.cycleCount += c.count;
                    if (c.rangeStrain()>=options.rangeFloorStrain) f.cycleCountAtOrAboveFloor += c.count;
                    if (!issue.empty()) continue;
                    if (const char* error = damage(options.curve,c)) {
                        std::ostringstream msg;
                        msg << "单元 " << s+1 << (end ? " 终端" : " 始端") << "纤维 " << f.fiber+1
                            << " 的" << error << "（幅值 " << c.amplitudeStrain
                            << "，均值 " << c.meanStrain << "），不报告损伤。";
                        issue = msg.str();
                    } else {
                        f.damage += c.damage;
                        if (!std::isfinite(f.damage)) issue = "累计损伤溢出。";
                    }
                }
                const bool first = end==firstEnd && f.fiber==fibers.front().fiber;
                if (first || f.peakAmplitudeStrain > byAmplitude[index].peakAmplitudeStrain)
                    byAmplitude[index] = f;
                if (first || f.damage > byDamage[index].damage) byDamage[index] = f;
            }
        }
    }
    // 分析范围内一处超界就放弃损伤排序，避免漏掉真正的危险位置或报告部分损伤。
    result.issue += issue;
    result.hasDamage = issue.empty();
    result.criticalBySegment.swap(result.hasDamage ? byDamage : byAmplitude);
    if (!result.hasDamage)
        for (auto& f : result.criticalBySegment) f.damage = 0.;
    result.critical = *std::max_element(result.criticalBySegment.begin(),result.criticalBySegment.end(),
        [&](const CableFiberResult& a, const CableFiberResult& b) {
            return result.hasDamage ? a.damage<b.damage : a.peakAmplitudeStrain<b.peakAmplitudeStrain;
        });
    if (selected) result.criticalBySegment.clear();
    readHistory(result.critical);
    result.strainHistory.swap(history);
    result.stressHistoryMPa.reserve(frames.size());
    for (double x : result.strainHistory) result.stressHistoryMPa.push_back(section.youngModulusMPa*x);
    result.cycles = countCableCycles(result.strainHistory,result.closed,options.closureToleranceStrain);
    if (result.hasDamage) {
        for (auto& c : result.cycles) damage(options.curve,c);
        result.damagePerBlock = result.critical.damage;
        if (result.closed && result.damagePerBlock>0.) {
            const double life = 1./result.damagePerBlock;
            const double total = result.damagePerBlock*options.repetitions;
            if (std::isfinite(life) && std::isfinite(total)) {
                result.hasLife = true;
                result.blocksToFailure = life;
                result.damageAtRepetitions = total;
            } else result.issue += "重复块估算溢出。";
        } else if (result.damagePerBlock==0.) result.issue += "未识别到有效应变循环。";
    }
    return result;
}

} // namespace fea
} // namespace motion
