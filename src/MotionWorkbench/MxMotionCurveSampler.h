#pragma once

#include <QColor>
#include <QString>
#include <QTextStream>
#include <QVector>
#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

namespace MxMotionUi {

struct PlotSeriesData
{
    QString title;
    QString unit;
    QColor color{24, 144, 255};
    bool dashed = false;
    bool showPeakPin = false;
    QVector<double> x;
    QVector<double> y;
    bool isExternalTest = false;
    bool discrete = false;
    bool xy = false;
    bool ordered = true;
};

namespace CurveSampler {

struct JointUnits { QString position, speed; };

inline JointUnits jointUnits(const QString& coordinate, const QString& rate, const QString& type)
{
    // 历史结果按自身通道单位解释，只有旧结果没有元数据时才查询副类型。
    if (coordinate == "mm" || rate == "mm/s") return {"mm", "mm/s"};
    if (coordinate == "°" || rate == "°/s") return {"°", "°/s"};
    if (coordinate == "deg" || rate == "deg/s") return {"deg", "deg/s"};
    if (coordinate.isEmpty() && rate.isEmpty()) {
        if (type == "Translational") return {"mm", "mm/s"};
        if (type == "Revolute" || type == "Cylindrical" || type == "Screw") return {"°", "°/s"};
    }
    return {QStringLiteral("单位未定"), QStringLiteral("单位未定")};
}

// 仅在数据覆盖范围内求值。同一时刻取事件后值，区间左侧仍插向事件前值。
inline double valueAt(const QVector<double>& x, const QVector<double>& y, double t, bool discrete)
{
    if (x.isEmpty() || x.size() != y.size() || !std::isfinite(t) || t < x.first() || t > x.last())
        return std::numeric_limits<double>::quiet_NaN();
    const int i = int(std::upper_bound(x.cbegin(), x.cend(), t) - x.cbegin()) - 1;
    if (i < 0) return std::numeric_limits<double>::quiet_NaN();
    if (discrete || t == x[i] || i+1 == x.size()) return y[i];
    const double u = (t - x[i]) / (x[i+1] - x[i]);
    return (1.-u)*y[i] + u*y[i+1];
}

inline int nearest(const PlotSeriesData& s, double x, double y, double pixelsX, double pixelsY)
{
    if (s.x.isEmpty() || (!s.xy && s.ordered && (x < s.x.first() || x > s.x.last()))) return -1;
    int best = -1;
    double distance = std::numeric_limits<double>::infinity();
    double vertical = distance;
    for (int i=0; i<std::min(s.x.size(), s.y.size()); ++i) {
        if (!std::isfinite(s.x[i]) || !std::isfinite(s.y[i])) continue;
        const double dx = (s.x[i]-x)*pixelsX, dy = (s.y[i]-y)*pixelsY;
        const double d = dx*dx + (s.xy ? dy*dy : 0.);
        if (d < distance || (best >= 0 && d == distance && s.x[i] == s.x[best] && std::abs(dy) < vertical)) {
            best = i;
            distance = d;
            vertical = std::abs(dy);
        }
    }
    return best;
}

inline QString quoted(QString text, QChar sep)
{
    if (!text.contains(sep) && !text.contains(' ') && !text.contains('"') &&
        !text.contains('\n') && !text.contains('\r')) return text;
    text.replace(QLatin1Char('"'), QStringLiteral("\"\""));
    return QLatin1Char('"') + text + QLatin1Char('"');
}

// 默认使用各组原始横坐标，保持可见曲线列序。只有显式指定时间步长才投影到公共时间轴。
inline QString csvHeader(const PlotSeriesData& series)
{
    const auto unit=series.unit.trimmed();
    auto label=series.title.trimmed();
    if (unit.isEmpty() || label.endsWith("["+unit+"]") || label.endsWith("("+unit+")"))
        return label;
    const auto suffix=QStringLiteral(" · ")+unit;
    if (label.endsWith(suffix)) label.chop(suffix.size());
    return label+QStringLiteral(" [%1]").arg(unit);
}

inline bool writeCsv(QTextStream& out, const QVector<PlotSeriesData>& curves,
                     const QString& axis, QChar sep, double seconds, int skip, QString* error)
{
    if (curves.isEmpty()) return false;
    const int stride = qBound(0, skip, 999999)+1;
    const auto& base = curves.first().x;
    const bool uniform = seconds > 0 && !curves.first().xy && curves.first().ordered &&
        base.size() > 1 && base.last() > base.first();
    int gridSize = 0;
    if (uniform) {
        const double intervals = (base.last()-base.first())/seconds;
        if (!std::isfinite(seconds) || !std::isfinite(intervals) || intervals >= std::numeric_limits<int>::max()-1 ||
            base.first()+seconds <= base.first()) {
            if (error) *error = QStringLiteral("重采样步长过小，请增大步长。");
            return false;
        }
        // 按索引计算时间，避免累加误差及末点重复。
        gridSize = std::max(1, int(std::ceil(intervals-4.*std::numeric_limits<double>::epsilon()*intervals)))+1;
    }

    struct Block {
        int first, end, count;
        bool resample;
        QVector<int> rows;
    };
    QVector<Block> blocks;
    int maxRows = 0;
    for (int i=0; i<curves.size(); ++i) {
        const auto& s = curves[i];
        if (s.x.size() != s.y.size()) {
            if (error) *error = QStringLiteral("曲线 %1 的横纵坐标数量不一致。").arg(s.title);
            return false;
        }
        // 重复时刻可能是跳变前后值，不合并到单值重采样表，也不改变非单调数据顺序。
        // 有缺测的试验保留独立时标；跳行也须带上空行与两侧端点。
        const auto gap=[&](int k) {
            return s.isExternalTest && k>=0 && k<s.x.size() &&
                   (!std::isfinite(s.x[k]) || !std::isfinite(s.y[k]));
        };
        const bool resample = uniform && s.ordered && std::adjacent_find(s.x.cbegin(),s.x.cend()) == s.x.cend() &&
            (!s.isExternalTest || std::all_of(s.y.cbegin(),s.y.cend(),[](double v){return std::isfinite(v); }));
        if (!blocks.isEmpty() && blocks.last().resample == resample &&
            (resample || (s.isExternalTest == curves[i-1].isExternalTest && s.x == curves[i-1].x))) {
            ++blocks.last().end;
            continue;
        }
        const int count = resample ? gridSize : s.x.size();
        Block block{i,i+1,count,resample,{}};
        if (stride > 1 && resample) {
            for (qint64 k=0; k<count-1; k+=stride) block.rows.append(int(k));
            block.rows.append(count-1);
        } else if (stride > 1) {
            for (int k=0; k<count; ++k) {
                const bool event = !s.xy &&
                    ((k && s.x[k-1] == s.x[k]) || (k+1<count && s.x[k] == s.x[k+1]));
                if (k%stride == 0 || k == count-1 || event || gap(k) || gap(k-1) || gap(k+1)) block.rows.append(k);
            }
        }
        maxRows = std::max(maxRows,stride == 1 ? count : block.rows.size());
        blocks.append(std::move(block));
    }
    for (const auto& block : blocks) {
        if (block.first) out << sep;
        const auto& first = curves[block.first];
        const auto header = first.isExternalTest && !first.xy && !block.resample ?
            QStringLiteral("试验时间(s)") : axis;
        out << quoted(header,sep);
        for (int i=block.first; i<block.end; ++i) out << sep << quoted(csvHeader(curves[i]),sep);
    }
    out << '\n';
    auto number = [&](double v) {
        if (std::isfinite(v)) out << QString::number(v,'g',std::numeric_limits<double>::max_digits10);
    };
    for (int row=0; row<maxRows; ++row) {
        for (const auto& block : blocks) {
            if (block.first) out << sep;
            const int k = stride == 1 ? row : row < block.rows.size() ? block.rows[row] : block.count;
            double x = 0.;
            if (k < block.count) {
                x = block.resample ? (k == gridSize-1 ? base.last() : base.first()+k*seconds)
                                   : curves[block.first].x[k];
                number(x);
            }
            for (int i=block.first; i<block.end; ++i) {
                out << sep;
                if (k >= block.count) continue;
                const auto& s = curves[i];
                if (s.isExternalTest && !s.xy && !std::isfinite(x)) out << "NaN";
                else number(block.resample ? valueAt(s.x,s.y,x,s.discrete) : s.y[k]);
            }
        }
        out << '\n';
    }
    return true;
}

} // namespace CurveSampler
} // namespace MxMotionUi
