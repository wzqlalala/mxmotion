#pragma once
#include <QJsonObject>
#include <memory>
#include <QJsonArray>
#include <limits>
#include <cmath>

namespace MotionOcc {
struct NativeMotionDocument;
// 曲线表的数值保留源单位，调用处显式换算输入与输出。
inline QString validateSignalTable(const QJsonObject& t)
{
    const auto validSeries=[](const QJsonArray& a,bool increasing)
    {
        double last=-std::numeric_limits<double>::infinity();
        for (const auto& entry:a) {
            if (!entry.isDouble() || !std::isfinite(entry.toDouble()) || (increasing && entry.toDouble()<=last)) return false;
            last=entry.toDouble();
        }
        return true;
    };
    const auto x=t["x"].toArray(),z=t["levels"].toArray(),rows=t["values"].toArray();
    if (x.size()<4 || !validSeries(x,true)) return "曲线横坐标至少需要四个严格递增的有限数值";
    if (rows.isEmpty() || (rows.size()==1?!z.isEmpty():rows.size()!=z.size()) ||
        !t["levels"].isArray() || !validSeries(z,true)) return "多层曲线的层值须严格递增并与数据对应";
    if (qint64(rows.size())*x.size()>2000000) return "曲线数据超过两百万点，请分表导入";
    for (const auto& row:rows)
        if (row.toArray().size()!=x.size() || !validSeries(row.toArray(),false))
            return "每组纵坐标必须与横坐标等长，不能留空";
    if (!t["linearEnds"].isBool()) return "请选择端部外推方式";
    return {};
}
QString validateTableFunction(const NativeMotionDocument& doc,const QJsonObject& function);
class NativeSignalTable {
public:
    NativeSignalTable(const NativeMotionDocument& doc,const QJsonObject& specification);
    double value(double time,double x=0,double v=0) const;
private:
    struct Impl;
    std::shared_ptr<const Impl> data;
};
} // namespace MotionOcc
