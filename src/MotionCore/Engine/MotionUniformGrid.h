#pragma once
#include <QString>
#include <QVector>
#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

// 只对已知常规输出时程选帧。step、origin 必须来自求解记录，不从首个补采点推断。
// 不是任意采样率转换器，不填缺帧，不对离散动作做滤波。
namespace MotionUniformGrid {
struct Request {
    double step=0.;           // 求解使用的常规输出间隔，秒
    double origin=0.;         // 原始时间网格的锚点，原生求解器为零
    double begin=std::numeric_limits<double>::quiet_NaN(); // 闭区间，省略时使用输入端点
    double end=std::numeric_limits<double>::quiet_NaN();
    double maxHz=0.;          // 最高关注频率，零表示未知，不能据此认定带宽足够
};

struct Result {
    QVector<double> t,y;       // 网格时标和原始读数
    QVector<int> index;        // 原始行号，下标从零开始
    int omitted=0;            // 选区内未用于频谱的非网格行，含末短帧
    double sampleRateHz=0.,nyquistHz=0.;
    double rawMin=0.,rawMax=0.,gridMin=0.,gridMax=0.;
    bool lostRange=false;
    QString note;
};

// 失败时清空结果。t、y 传完整的原始采样列，避免界面预先删去空测值或隐藏缺少的首末帧。
// gapBefore[i] 表示 i-1 和 i 之间还有无时刻缺测。缺口跨选区边界时也保守拒绝。
inline bool select(const QVector<double>& t,const QVector<double>& y,const Request& req,
                   Result& output,QString* error=nullptr,const QVector<bool>& gapBefore={})
{
    if (error) error->clear();
    auto fail=[&](const QString& message) {
        output=Result{};
        if (error) *error=message;
        return false;
    };
    if (t.size()!=y.size() || (!gapBefore.isEmpty() && gapBefore.size()!=t.size()))
        return fail("时间、读数和缺测标记的行数不一致。");
    if (t.size()<8) return fail("频谱至少需要 8 个常规输出帧。");
    if (!(req.step>0.) || !std::isfinite(req.step) || !std::isfinite(req.origin))
        return fail("须提供求解时的常规输出间隔和原始时间起点。");
    const double lo=std::isnan(req.begin)?t.front():req.begin;
    const double hi=std::isnan(req.end)?t.back():req.end;
    if (!std::isfinite(lo) || !std::isfinite(hi) || !(hi>lo))
        return fail("分析时段无效或端点缺少时刻。");

    Result r;
    r.sampleRateHz=1./req.step;
    r.nyquistHz=.5*r.sampleRateHz;
    if (!std::isfinite(r.sampleRateHz) || !(r.nyquistHz>0.) ||
        !std::isfinite(req.maxHz) || req.maxHz<0.)
        return fail("常规采样率或目标频率无效。");
    const double eps=std::numeric_limits<double>::epsilon();
    if (req.maxHz>0. && req.maxHz>=r.nyquistHz*(1.-8.*eps))
        return fail(QStringLiteral("常规采样率不足，关注频率必须低于 %1 Hz。请缩短输出间隔后重新求解。")
                    .arg(r.nyquistHz,0,'g',10));

    // 只容许时标表示误差。端点比较按各自量级，不能拿绝对时间容差吞掉短事件。
    const auto rounding=[&](double a,double b) {
        return 8.*eps*std::max(std::abs(a),std::abs(b));
    };
    const double scale=std::max({std::abs(req.origin),std::abs(lo),std::abs(hi)});
    const double tol=std::max(1.e-10*req.step,8.*eps*scale);
    if (!(tol<1.e-3*req.step)) return fail("时标精度不足，请用相对时间和对应的网格起点。");
    auto stamp=[&](double k) {return std::fma(k,req.step,req.origin);};
    // 从原锚点定位闭区间内的首尾网格，避免累加误差和窗口起点引起的相位漂移。
    const double firstApprox=(lo-req.origin)/req.step;
    const double lastApprox=(hi-req.origin)/req.step;
    if (!std::isfinite(firstApprox) || !std::isfinite(lastApprox) ||
        std::max(std::abs(firstApprox),std::abs(lastApprox))>=0x1p50)
        return fail("网格序号超出可靠精度。");
    double first=std::round(firstApprox),last=std::round(lastApprox);
    // 自动区间继承网格匹配的舍入容差。显式截取仍严格遵守用户边界。
    const double leftTolerance=std::isnan(req.begin)?tol:rounding(stamp(first),lo);
    const double rightTolerance=std::isnan(req.end)?tol:rounding(stamp(last),hi);
    if (stamp(first)<lo-leftTolerance) first+=1.;
    if (stamp(last)>hi+rightTolerance) last-=1.;
    const double expected=last-first+1.;
    if (expected<8.) return fail("选区内不足 8 个常规输出帧，请延长分析时段。");
    if (expected>t.size()) return fail("常规输出帧缺失或选区超出记录范围，不能补点。");

    int count=0;
    double previous=0.;
    for (int i=0;i<t.size();++i) {
        const double ti=t[i];
        if (!std::isfinite(ti)) return fail("记录中有无时刻的缺测，无法确定所属区间。");
        if (i && ti<t[i-1]) return fail("时程未按时间升序排列。");
        if (!gapBefore.isEmpty() && gapBefore[i] && ti>lo && (!i || t[i-1]<hi))
            return fail("分析时段有明确缺口，请选择连续有效的时段。");
        if (ti<lo-rounding(ti,lo) || ti>hi+rounding(ti,hi)) continue;
        if (!std::isfinite(y[i])) return fail("分析时段含缺测值，请选择连续有效的时段。");
        if (count && ti==previous)
            return fail("同一时刻有多条记录，请分开选择事件前后的区间。");
        previous=ti;
        if (!count) r.rawMin=r.rawMax=y[i];
        r.rawMin=std::min(r.rawMin,y[i]);
        r.rawMax=std::max(r.rawMax,y[i]);
        ++count;

        const double k=std::round((ti-req.origin)/req.step);
        if (k<first || k>last) continue;
        const double grid=stamp(k);
        if (std::abs(ti-grid)>tol) continue;
        const double wanted=first+r.t.size();
        if (k<wanted) return fail("多个时刻落在同一输出帧容差内，无法唯一选取。");
        if (k>wanted)
            return fail(QStringLiteral("缺少 %1 s 的常规输出帧，不插值补点。").arg(stamp(wanted),0,'g',14));
        if (!r.t.isEmpty() && !(grid>r.t.back())) return fail("相邻常规时刻无法区分。");
        if (r.t.isEmpty()) r.gridMin=r.gridMax=y[i];
        r.gridMin=std::min(r.gridMin,y[i]);
        r.gridMax=std::max(r.gridMax,y[i]);
        r.t.append(grid);
        r.y.append(y[i]);
        r.index.append(i);
    }
    if (r.t.size()!=expected)
        return fail(QStringLiteral("缺少 %1 s 的常规输出帧，不能外推。").arg(stamp(first+r.t.size()),0,'g',14));
    r.omitted=count-r.t.size();
    // 只检查完整的网格区间，防止短末帧掩盖等距高采样率输入。
    const int a=r.index.front(),b=r.index.back();
    if (b-a+1>r.index.size()) {
        const double initialGap=t[a+1]-t[a];
        bool regularFaster=initialGap<req.step-tol;
        for(int i=a+2;i<=b && regularFaster;++i)
            regularFaster=std::abs((t[i]-t[i-1])-initialGap)<=tol*2.;
        if (regularFaster)
            return fail("原记录是更高采样率的等间隔序列。降采前须先设计抗混叠低通。");
    }
    r.lostRange=r.rawMin<r.gridMin || r.rawMax>r.gridMax;
    r.note=QStringLiteral("常规帧 %1 点，%2 Hz，未采用 %3 个非网格点。")
            .arg(r.t.size()).arg(r.sampleRateHz,0,'g',10).arg(r.omitted);
    if (r.lostRange) r.note+=QStringLiteral("选帧后极值范围缩小，请核对原始时程。");
    if (req.maxHz==0.) r.note+=QStringLiteral("未指定关注带宽。");
    r.note+=QStringLiteral("未做抗混叠滤波，高频与短事件可能遗漏或折叠。");
    output=std::move(r);
    return true;
}
} // namespace MotionUniformGrid
