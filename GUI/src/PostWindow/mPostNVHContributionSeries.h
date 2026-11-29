#pragma once

//贡献量序列共享数学（design D6）
//（全文见各函数处注释）

#include <algorithm>
#include <cmath>
#include <complex>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "pch/PchModel.h"

namespace PostWindow {

//TL;DR：模态（键=int 模态号）与面板（键=QString 面板名）同源的序列载体与数学；
//模态侧经 ResponseSeries 别名与静态函数委托（int 实例化），面板侧直接消费。
//勿在两侧复制实现。

//一次（工况,结果类型,响应点,分量）的频率范围序列载体。字段名 frequencies/total/modes
//保持与模态侧既有 ResponseSeries 一致（模态调用点零改动）；modes=贡献行键集，
//面板侧键为面板名（QString）、模态侧键为模态号（int），逐点值与 frequencies 对齐
//（pch 缺行补 0 由装配侧负责，本模板只管数学）
template <typename K>
struct ContributionSeries
{
    std::vector<double> frequencies;
    std::vector<std::complex<double>> total;
    std::map<K, std::vector<std::complex<double>>> modes;
};

//最近邻频率点（候选空序列返回 frequency 原值；平手取先=std::min_element 语义，
//特征化用例 modalNearestFrequency 锁定）
inline double nearestFrequency(const std::vector<double>& candidates, double frequency)
{
    if (candidates.empty()) {
        return frequency;
    }
    return *std::min_element(candidates.begin(), candidates.end(),
        [frequency](double a, double b) {
            return std::abs(a - frequency) < std::abs(b - frequency);
        });
}

//块 $ITEM 类型名提取：去 "(REAL/IMAG)" 尾注并收尾空白；无 ITEM 标签回退 schemaName
inline std::string itemTypeNameOf(const PchReader::PchResultBlock& block)
{
    for (const auto& label : block.labels) {
        if (label.name == "ITEM" && label.hasValue) {
            std::string value = label.value;
            const auto suffix = value.rfind("(REAL/IMAG)");
            if (suffix != std::string::npos) {
                value.erase(suffix);
            }
            while (!value.empty() && (std::isspace(static_cast<unsigned char>(value.back())) != 0)) {
                value.pop_back();
            }
            if (!value.empty()) {
                return value;
            }
        }
    }
    return block.schemaName;
}

//总响应合成（语义对齐模态侧既有同名内部函数）：块头 $TOTAL RESPONSE 幅值+相位→
//复数；行缺失按贡献行求和合成
template <typename K>
std::complex<double> totalResponseOf(const PchReader::PchResultBlock& block,
                                     const std::map<K, std::complex<double>>& contributions)
{
    if (block.totalResponseMagnitude && block.totalResponsePhaseDegrees) {
        const double mag = *block.totalResponseMagnitude;
        const double phaseRad = *block.totalResponsePhaseDegrees * 0.017453292519943295; //kDegToRad
        return { mag * std::cos(phaseRad), mag * std::sin(phaseRad) };
    }
    std::complex<double> sum {};
    for (const auto& [key, value] : contributions) {
        sum += value;
    }
    return sum;
}

//部分和序列（结果研究）：ratiosPercent=键→% To Exclude（0~100）
//exclude=true：partial = total − Σ ratio·value（从总响应剔除选定）；未列键不剔除
//exclude=false：partial = Σ ratio·value（仅叠加选定）；未列键不叠加
template <typename K>
std::vector<std::complex<double>> partialSumSeries(const ContributionSeries<K>& series,
                                                   const std::map<K, double>& ratiosPercent,
                                                   bool exclude)
{
    std::vector<std::complex<double>> out(series.frequencies.size(), std::complex<double> {});
    std::vector<const std::vector<std::complex<double>>*> picked;
    std::vector<double> ratios;
    for (const auto& [key, ratio] : ratiosPercent) {
        const auto it = series.modes.find(key);
        if (it != series.modes.end()) {
            picked.push_back(&it->second);
            ratios.push_back(ratio / 100.0);
        }
    }
    for (std::size_t i = 0; i < out.size(); ++i) {
        std::complex<double> sum {};
        for (std::size_t k = 0; k < picked.size(); ++k) {
            sum += ratios[k] * (*picked[k])[i];
        }
        out[i] = exclude ? series.total[i] - sum : sum;
    }
    return out;
}

//差值 = total − partialSum（与 partialSum 序列等长；空序列返回空）
template <typename K>
std::vector<std::complex<double>> differenceSeries(const ContributionSeries<K>& series,
                                                   const std::vector<std::complex<double>>& partialSum)
{
    std::vector<std::complex<double>> out;
    out.reserve(series.frequencies.size());
    for (std::size_t i = 0; i < series.frequencies.size(); ++i) {
        out.push_back(series.total[i] - partialSum[i]);
    }
    return out;
}

//带符号投影（design D6 数学共享：总响应方向的标量投影 (total·mode)/|total|；
//模态侧 ModalContributionModel 同式静态为本模板语义锚，两侧勿复制实现）。
//总响应 0 防除零回退 0（柱状 %Plot 数据级换算同口径防除零）
inline double contributionProjectedValue(const std::complex<double>& total,
                                         const std::complex<double>& mode)
{
    const double denom = std::abs(total);
    if (denom <= 0.0) {
        return 0.0;
    }
    return (total.real() * mode.real() + total.imag() * mode.imag()) / denom;
}

//单频点贡献排名（键类型泛化：面板=QString 面板名/模态=int 模态号）：
//score=projected ? |带符号投影| : |复数值|；降序 stable_sort，平手键升序
//（入参 map 迭代序天然键升序，平手稳定即键序——模态 rankAtPoint 语义锚）
template <typename K>
std::vector<std::pair<K, double>> contributionRankAtPoint(
    const std::complex<double>& total,
    const std::map<K, std::complex<double>>& contributions, bool projected)
{
    std::vector<std::pair<K, double>> ranked;
    ranked.reserve(contributions.size());
    for (const auto& [key, value] : contributions) {
        const double score = projected
            ? std::abs(contributionProjectedValue(total, value))
            : std::abs(value);
        ranked.emplace_back(key, score);
    }
    std::stable_sort(ranked.begin(), ranked.end(),
        [](const std::pair<K, double>& a, const std::pair<K, double>& b) {
            return a.second > b.second;
        });
    return ranked;
}

//全频段 RSS 排名（2D线图曲线族排序口径）：每键 RSS=sqrt(Σx²)，
//x=projected ? 带符号投影(total[i],values[i]) : |values[i]|（投影带符号
//平方后与幅值同数量纲——模态 rssRanking 语义锚）；降序 stable_sort 平手键升序
template <typename K>
std::vector<std::pair<K, double>> contributionRssRanking(
    const ContributionSeries<K>& series, bool projected)
{
    std::vector<std::pair<K, double>> ranked;
    ranked.reserve(series.modes.size());
    for (const auto& [key, values] : series.modes) {
        double sumSquares = 0.0;
        const std::size_t n = std::min(values.size(), series.total.size());
        for (std::size_t i = 0; i < n; ++i) {
            const double x = projected
                ? contributionProjectedValue(series.total[i], values[i])
                : std::abs(values[i]);
            sumSquares += x * x;
        }
        ranked.emplace_back(key, std::sqrt(sumSquares));
    }
    std::stable_sort(ranked.begin(), ranked.end(),
        [](const std::pair<K, double>& a, const std::pair<K, double>& b) {
            return a.second > b.second;
        });
    return ranked;
}

} // namespace PostWindow
