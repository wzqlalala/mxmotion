#pragma once

#include <QStringList>
#include <QVector>
#include <algorithm>
#include <cmath>
#include <limits>

namespace MotionCurveTicks {

// 只格式化各轴自己的刻度，逐级增加精度，保留有物理意义的非零端点。
inline QStringList labels(double first, double last, int intervals)
{
    QStringList text;
    if (intervals < 1 || intervals > 256) return text;
    for (int digits = 5; digits <= std::numeric_limits<double>::max_digits10; ++digits) {
        text.clear();
        bool distinct = true;
        double previous = first;
        QString previousLabel;
        for (int i = 0; i <= intervals; ++i) {
            const double fraction = double(i) / intervals;
            double value = i == 0 ? first : i == intervals ? last :
                (std::signbit(first) == std::signbit(last) ? first + (last-first)*fraction :
                                                           first*(1.-fraction) + last*fraction);
            if (i && i < intervals && std::abs(value) < std::abs(first)*1.e-14 + std::abs(last)*1.e-14)
                value = 0.;
            // 极窄区间的中间刻度若不可表示，留给相邻端点标注。
            const bool redundant = i && i < intervals && (value == previous || value == last);
            const auto label = redundant ? QString() : QString::number(value == 0. ? 0. : value, 'g', digits);
            if (!label.isEmpty()) {
                if (label == previousLabel && first != last) distinct = false;
                previousLabel = label;
            }
            text.append(label);
            previous = value;
        }
        if (distinct) break;
    }
    return text;
}

struct Tick {
    double value = 0.;
    double position = 0.; // 在当前可见范围中的位置，0 在下限，1 在上限。
    QString label;
    double left = 0., width = 0.; // 横轴文字相对绘图区的像素范围。
};
using Ticks = QVector<Tick>;

inline double fraction(double v, double lo, double hi)
{
    if (lo == hi) return .5;
    const double span = hi-lo;
    return std::isfinite(span) ? (v-lo)/span : (.5*v-.5*lo)/(.5*hi-.5*lo);
}

// 仅对常量展开范围，不把真实的微秒区间或微小位移当作常量。
inline void expandConstant(double& lo, double& hi)
{
    if (hi != lo || !std::isfinite(lo)) return;
    const double pad = lo == 0. ? 1. : std::max(std::abs(lo)*.1, std::numeric_limits<double>::denorm_min());
    if (std::isfinite(lo-pad)) lo -= pad;
    if (std::isfinite(hi+pad)) hi += pad;
}

inline Ticks endpoints(double lo, double hi)
{
    if (!std::isfinite(lo) || !std::isfinite(hi) || hi < lo) return {};
    const auto ends = labels(lo,hi,1);
    if (lo == hi) return {{lo,.5,ends.first()}};
    return {{lo,0.,ends.first()},{hi,1.,ends.last()}};
}

// 优先 1、2、2.5、5 乘以十的整数次幂。按有限整数索引定位，避免大偏置下浮点累加停滞。
inline Ticks grid(double lo, double hi, int intervals)
{
    const double span = hi-lo;
    if (!(span > 0.) || !std::isfinite(span) || intervals < 2) return endpoints(lo,hi);
    intervals = std::min(32,intervals);
    const double raw = span/intervals;
    if (!(raw > 0.)) return endpoints(lo,hi);
    const double order = std::pow(10.,std::floor(std::log10(raw)));
    if (!(order > 0.)) return endpoints(lo,hi);
    const double norm = raw/order;
    const double step = order*(norm < 1.5 ? 1. : norm < 2.25 ? 2. : norm < 3.75 ? 2.5 : norm < 7.5 ? 5. : 10.);
    if (!std::isfinite(step) || !(step > 0.) || std::abs(lo/step) >= 0x1p51)
        return endpoints(lo,hi);

    const double first = std::floor(lo/step);
    const double left = std::nextafter(lo,-std::numeric_limits<double>::infinity());
    const double right = std::nextafter(hi,std::numeric_limits<double>::infinity());
    Ticks ticks;
    for (int i=0; i<=2*intervals+3; ++i) {
        double v = (first+i)*step;
        if (!std::isfinite(v) || v > right) break;
        if (v < left) continue;
        v = std::clamp(v,lo,hi);
        if (!ticks.isEmpty() && v <= ticks.last().value) continue;
        ticks.append(Tick{v,fraction(v,lo,hi),{}});
    }
    if (ticks.size() < 2) return endpoints(lo,hi);
    // 同一轴使用统一有效位数，既要区分相邻刻度，也要避免 0.25 的间距被标成 0.3。
    for (int digits=5; digits<=std::numeric_limits<double>::max_digits10; ++digits) {
        bool accurate = true;
        QString previous;
        for (auto& tick : ticks) {
            tick.label = QString::number(tick.value == 0. ? 0. : tick.value,'g',digits);
            if (tick.label == previous || std::abs(tick.label.toDouble()-tick.value) > .001*step)
                accurate = false;
            previous = tick.label;
        }
        if (accurate) break;
    }
    return ticks;
}

inline QString stateLabel(double code)
{
    static const QStringList labels{QStringLiteral("等待"),QStringLiteral("执行"),QStringLiteral("完成"),
                                    QStringLiteral("超时"),QStringLiteral("受阻")};
    if (!std::isfinite(code)) return QStringLiteral("—");
    if (code<0 || code>=labels.size() || std::trunc(code)!=code) return QString::number(code);
    return QString::number(int(code)) + QStringLiteral(" · ") + labels.at(int(code));
}

inline void stateBounds(double& lo,double& hi)
{
    const double margin=lo==hi?.5:.15;
    lo-=margin;
    hi+=margin;
}

inline Ticks stateAxis(double lo,double hi,double height,double lineHeight)
{
    Ticks ticks;
    if (!std::isfinite(lo) || !std::isfinite(hi) || hi<=lo) return ticks;
    for (int i=0;i<=4;++i) {
        if (i<lo || i>hi) continue;
        const auto y=fraction(i,lo,hi);
        if (!ticks.isEmpty() && (y-ticks.last().position)*height<lineHeight) continue;
        ticks.append({double(i),y,stateLabel(i)});
    }
    return ticks;
}

inline Ticks vertical(double lo,double hi,double height,double rowHeight)
{
    const int count = std::clamp(int(height/std::max(1.,rowHeight)),1,8);
    for (int n=count; n>=2; --n) {
        const auto ticks = grid(lo,hi,n);
        bool fit = true;
        for (int i=1; i<ticks.size(); ++i)
            if (height*(ticks[i].position-ticks[i-1].position) < rowHeight*.75) fit = false;
        if (fit) return ticks;
    }
    return endpoints(lo,hi);
}

template<class Metrics>
inline Ticks horizontal(double lo,double hi,double width,double leftSpace,double rightSpace,
                        const Metrics& metrics)
{
    const double gap = std::max(4.,metrics.height()*.6);
    const int count = std::clamp(int(width/(metrics.height()*4.5+1.)),1,10);
    for (int n=count; n>=1; --n) {
        auto ticks = grid(lo,hi,n);
        double end = -leftSpace;
        bool fit = true;
        for (auto& tick : ticks) {
            tick.width = metrics.horizontalAdvance(tick.label)+4.;
            tick.left = std::max(-leftSpace,std::min(width+rightSpace-tick.width,width*tick.position-tick.width*.5));
            if (tick.left < end || tick.left+tick.width > width+rightSpace) fit = false;
            end = tick.left+tick.width+gap;
        }
        if (fit) return ticks;
        if (n == 1 && !ticks.isEmpty()) {
            // 宽度不足时保留能完整显示的起始刻度，禁止两端数字重叠或截断。
            if (ticks.first().width <= width+leftSpace+rightSpace) return {ticks.first()};
        }
    }
    return {};
}

} // namespace MotionCurveTicks
