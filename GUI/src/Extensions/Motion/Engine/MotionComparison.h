#pragma once
#include "MotionPostSignalAnalyzer.h"
#include <QRegularExpression>
#include <algorithm>
#include <cmath>
#include <limits>

namespace MxMotionExt::MotionComparison {

#if QT_VERSION >= QT_VERSION_CHECK(5, 14, 0)
constexpr auto skipEmpty = Qt::SkipEmptyParts;
constexpr auto keepEmpty = Qt::KeepEmptyParts;
#else
constexpr auto skipEmpty = QString::SkipEmptyParts;
constexpr auto keepEmpty = QString::KeepEmptyParts;
#endif

// 第一条记录确定分隔符。保留空单元格的列号，尤其是行首的制表符。
inline bool splitRow(const QString& row, QChar& separator, QStringList& fields)
{
    if (separator.isNull()) {
        bool quoted = false;
        for (const auto c : row) {
            if (c == '"') quoted = !quoted;
            else if (!quoted && (c == ',' || c == ';' || c == '\t')) {
                separator = c;
                break;
            }
        }
        if (separator.isNull()) separator = QLatin1Char(' ');
    }
    if (separator == ' ') {
        fields = row.simplified().split(' ',skipEmpty);
        return true;
    }
    if (!row.contains('"')) {
        fields = row.split(separator,keepEmpty);
        return true;
    }
    bool quoted = false;
    QString field;
    for (int i=0; i<row.size(); ++i) {
        const auto c = row[i];
        if (c == '"') {
            if (quoted && i+1 < row.size() && row[i+1] == c) {
                field += c;
                ++i;
            } else quoted = !quoted;
        } else if (!quoted && c == separator) {
            fields << field;
            field.clear();
        } else field += c;
    }
    fields << field;
    return !quoted;
}

inline bool timeLabel(const QString& text)
{
    // 普通双列文件仍以第一列为时间；多组时钟只识别明确的时间标题。
    static const QRegularExpression re(
        QStringLiteral(R"(^(?:t|time|test time|时间|试验时间|实测时间)(?:\s*(?:\[[^\]]+\]|\([^)]+\))|(?:\s*[_/ ]\s*)(?:s|ms|us|μs|ns))?$)"),
        QRegularExpression::CaseInsensitiveOption);
    return re.match(text.trimmed()).hasMatch();
}

inline bool missing(const QString& cell)
{
    return cell.isEmpty() || cell.compare("NaN",Qt::CaseInsensitive)==0 ||
           cell.compare("NA",Qt::CaseInsensitive)==0 || cell.compare("N/A",Qt::CaseInsensitive)==0;
}

inline double interpolate(double t0,double a,double t1,double b,double t)
{
    if (t == t0 || a == b) return a;
    if (t == t1) return b;
    const double span = t1-t0;
    const double u = std::isfinite(span) ? (t-t0)/span : (.5*t-.5*t0)/(.5*t1-.5*t0);
    return std::signbit(a) == std::signbit(b) ? a+(b-a)*u : (1.-u)*a+u*b;
}

// 按实测行等权计算均方根误差、平均绝对误差和相关系数。
// 分段线性差的极值只需检查两边的折点。仿真独有的折点不增加试验样本数。
inline void evaluate(const QVector<double>& time,const QVector<double>& sim,
                     const QVector<bool>& gapBefore,TestDataComparisonResult& r,QString* error)
{
    const auto& t = r.expT;
    const auto& y = r.expY;
    // 例如 350 ms 换算结果与 0.35 s 相差一个浮点间距。只在覆盖边界容许该舍入，
    // 按端点本身比较，保留原始时刻，也不将任意短时段当作零。
    const double inf = std::numeric_limits<double>::infinity();
    const double left = std::nextafter(time.first(),-inf), right = std::nextafter(time.last(),inf);
    const int begin = int(std::lower_bound(t.cbegin(),t.cend(),left)-t.cbegin());
    const int end = int(std::upper_bound(t.cbegin(),t.cend(),right)-t.cbegin());
    const auto instant = [&](int i) { return std::clamp(t[i],time.first(),time.last()); };
    if (end-begin < 2 || instant(begin) == instant(end-1)) {
        if (error) *error = QStringLiteral("重叠区间内至少需要两个不同的试验时刻。");
        return;
    }
    r.overlapStartSec = instant(begin);
    r.overlapEndSec = instant(end-1);
    r.overlapSamples = end-begin;
    r.maxAbsErrorTime = r.overlapStartSec;
    const auto peak = [&](double at,double sv,double ev) {
        const double delta = std::abs(sv-ev);
        if (delta > r.maxAbsError) {
            r.maxAbsError = delta;
            r.maxAbsErrorTime = at;
        }
        r.simPeakAbs = std::max(r.simPeakAbs,std::abs(sv));
        r.expPeakAbs = std::max(r.expPeakAbs,std::abs(ev));
    };

    QVector<double> aligned;
    aligned.reserve(end-begin);
    double measuredErrorScale = 0., simScale = 0.;
    int j = int(std::lower_bound(time.cbegin(),time.cend(),r.overlapStartSec)-time.cbegin());
    for (int i=begin; i<end; ++i) {
        const double at = instant(i);
        // 同刻事件按文件顺序逐条比较。前一段止于第一个值，后一段从末值开始。
        while (j < time.size() && time[j] < at) {
            if (i > begin && !gapBefore[i] && time[j] > instant(i-1))
                peak(time[j],sim[j],interpolate(instant(i-1),y[i-1],at,y[i],time[j]));
            ++j;
        }
        const double sv = time[j] == at ? sim[j] :
            interpolate(time[j-1],sim[j-1],time[j],sim[j],at);
        aligned.append(sv);
        peak(at,sv,y[i]);
        simScale = std::max(simScale,std::abs(sv));
        measuredErrorScale = std::max(measuredErrorScale,std::abs(sv-y[i]));
    }
    if (!std::isfinite(r.maxAbsError)) {
        if (error) *error = QStringLiteral("偏差超出数值范围，请检查数据单位。");
        return;
    }
    // 分别归一化，避免先平方造成溢出或把微量信号判为常量。
    const auto scaled = [](double v,double origin,double scale) {
        if (scale == 0.) return 0.;
        const double d = v-origin;
        return std::isfinite(d) ? d/scale : v/scale-origin/scale;
    };
    double squared = 0., absolute = 0., sx = 0., sy = 0., xx = 0., yy = 0., xy = 0.;
    for (int k=0; k<aligned.size(); ++k) {
        const double v = aligned[k], w = y[begin+k];
        const double d = measuredErrorScale == 0. ? 0. : std::abs(v-w)/measuredErrorScale;
        squared += d*d;
        absolute += d;
        const double x0 = scaled(v,aligned.first(),simScale);
        const double y0 = scaled(w,y[begin],r.expPeakAbs);
        const double dx = x0-sx, dy = y0-sy;
        sx += dx/(k+1);
        sy += dy/(k+1);
        xx += dx*(x0-sx);
        yy += dy*(y0-sy);
        xy += dx*(y0-sy);
    }
    r.rmse = measuredErrorScale*std::sqrt(squared/r.overlapSamples);
    r.mae = measuredErrorScale*(absolute/r.overlapSamples);
    const double scale = std::max(r.simPeakAbs,r.expPeakAbs);
    r.peakRelErrorPct = scale > 0. ? std::abs(r.simPeakAbs-r.expPeakAbs)/scale*100. : 0.;
    r.correlationR = xx > 0. && yy > 0. ? std::clamp(xy/(std::sqrt(xx)*std::sqrt(yy)),-1.,1.) :
        std::numeric_limits<double>::quiet_NaN();
    r.valid = true;
}

} // namespace MxMotionExt::MotionComparison
