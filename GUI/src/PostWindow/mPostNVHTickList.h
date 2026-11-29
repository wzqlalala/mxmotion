#pragma once
//解决中文乱码
#pragma execution_character_set("utf-8")

// =============================================================================
// NVH 贡献量产出链·X 轴列表标注法抽稀件
//
// 2026-11-26 用户裁定（回归图核对③）：模态壳 2D 线图 X 轴只在约 11 个均匀频率点
// 标数字、画竖线。背景：列表标注法（2026-11-17 第六批③/C2，tickGenMode 2 +
// kTickValues）把全部解算频率点下发为主刻度，ALLFREQ 类密频点文件（约 1000 点）
// 每点一条竖向主网格线、间距约 1px——竖线并成整片灰底，底部刻度数字并成黑带。
//
// 抽稀口径：均匀=按频率值在首末成员间等分（需求大图 2D 图 1.00/100.90/200.80/
// …/1000.00 等差），每个等分点取频率表里最近的成员（刻度仍落在解算频率点上，
// 与列表标注法语义一致；平手取靠前者），首末成员必留。成员数不超过上限时原样
// 返回——少点图（每点一标）行为不变。面板壳 2D 走自动稀疏档，不取此件
// （2026-11-23 对照商软第二批 #5）。
//
// 纯函数、无控件依赖，供产出链与无头测试共用。
// =============================================================================

#include <QVector>

#include <algorithm>
#include <cmath>

namespace PostWindow {

//2D 线图 X 轴刻度数上限（需求大图 1.00/100.90/…/1000.00 共 11 标）
constexpr int kNvh2DFreqTickMax = 11;

//清洗（去非有限值、升序、近重复去重——容差同引擎 mCurveListTickDiv）后抽稀到
//不超过 maxCount 个成员；maxCount<2 视为不抽稀（只清洗）
inline QVector<double> thinFrequencyTicks(const QVector<double>& values, int maxCount)
{
    //近重复判定（相对容差，浮点频率列表防噪）
    auto nearDup = [](double a, double b) -> bool
    {
        return qAbs(a - b) <= 1e-9 * qMax(1.0, qAbs(b));
    };
    QVector<double> sorted = values;
    sorted.erase(std::remove_if(sorted.begin(), sorted.end(),
        [](double v) { return !qIsFinite(v); }), sorted.end());
    std::sort(sorted.begin(), sorted.end());
    QVector<double> unique;
    unique.reserve(sorted.size());
    for (double v : sorted) {
        if (unique.isEmpty() || !nearDup(v, unique.last())) {
            unique << v;
        }
    }
    if (maxCount < 2 || unique.size() <= maxCount) {
        return unique;
    }
    const double* table = unique.constData();
    const int n = unique.size();
    const double lo = table[0];
    const double hi = table[n - 1];
    QVector<double> picked;
    picked.reserve(maxCount);
    picked << lo;
    for (int i = 1; i + 1 < maxCount; ++i) {
        const double target = lo + (hi - lo) * static_cast<double>(i)
            / static_cast<double>(maxCount - 1);
        const double* upper = std::lower_bound(table, table + n, target);
        int idx = static_cast<int>(upper - table);
        if (idx >= n) {
            idx = n - 1;
        } else if (idx > 0 && target - table[idx - 1] <= table[idx] - target) {
            --idx;   //平手取靠前者（例 1 Hz 步长表：500.5 取 500 不取 501）
        }
        if (!nearDup(table[idx], picked.last())) {
            picked << table[idx];
        }
    }
    if (!nearDup(hi, picked.last())) {
        picked << hi;
    }
    return picked;
}

} // namespace PostWindow
