#pragma once
#pragma execution_character_set("utf-8")

#include "NativeMotionDocument.h"
#include "NativeCableReview.h"
#include <QSaveFile>
#include <QStringList>
#include <algorithm>
#include <cmath>
#include <map>

namespace MotionOcc {

inline bool hasCableBendData(const RigidResult* result)
{
    return result && !result->frames.empty() &&
        std::any_of(result->channels.begin(),result->channels.end(),[](const auto& c) {
            return c.sourceType==QLatin1String("flexibleCables") && c.variable==QLatin1String("PeakCurvature");
        });
}

// 坐标、判定限值都取自同一次求解。未设限值时不推断结果，直线帧不填有限半径。
inline bool exportCableBends(const QString& path, const RigidResult& result, const NativeMotionDocument& doc,
                             int first, int last, QString& error)
{
    auto fail = [&](const QString& message) { error=message; return false; };
    if (first<0 || last<first || last>=static_cast<int>(result.frames.size()))
        return fail(QStringLiteral("请选择有效的时间区间。"));
    BendIndex columns;
    if (!indexBendData(result,columns,error)) return false;
    std::map<int,QString> names;
    for (const auto& entry:columns) {
        auto& name=names[entry.first];
        name=doc.entity("flexibleCables",entry.first).value("name").toString();
        if (name.isEmpty()) name=QStringLiteral("线缆 %1").arg(entry.first);
        name.replace('"', QStringLiteral("\"\""));
        const auto firstChar=name.trimmed().left(1);
        if (!firstChar.isEmpty() && QStringLiteral("=+-@").contains(firstChar)) name.prepend('\'');
        name='"'+name+'"';
    }
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return fail(file.errorString());
    auto write=[&](const QByteArray& line) { return file.write(line)==line.size(); };
    if (!write(QByteArray::fromHex("efbbbf")) ||
        !write(QStringLiteral("帧,时间 (s),线缆编号,线缆,中心线长 (mm),最大曲率 (1/mm),最小半径 (mm),允许最小半径 (mm),弯曲比 (%),检查,首端起弧长 (mm),X (mm),Y (mm),Z (mm)\r\n").toUtf8()))
        return fail(file.errorString());
    auto num=[](double v){return QString::number(v,'g',17);};
    for (int i=first;i<=last;++i) {
        for (const auto& entry:columns) {
            const auto& c=entry.second;
            BendSample sample;
            if (!c.read(entry.first,i,result.frames[i].seconds,sample))
                return fail(QStringLiteral("线缆 %1 第 %2 帧的弯曲数据无效。").arg(entry.first).arg(i+1));
            const bool curved=sample.curved();
            const auto status=!curved ? QStringLiteral("直线") : !c.limit ? QStringLiteral("未设限值") :
                sample.overLimit() ? QStringLiteral("超限") : QStringLiteral("满足");
            const QStringList row={QString::number(i+1),num(sample.time),QString::number(entry.first),names.at(entry.first),
                num(sample.length),num(sample.curvature),curved?num(1./sample.curvature):QString(),c.limit?num(sample.limit):QString(),
                c.limit?num(100.*sample.limit*sample.curvature):QString(),status,curved?num(sample.station):QString(),
                curved?num(sample.point[0]):QString(),curved?num(sample.point[1]):QString(),curved?num(sample.point[2]):QString()};
            if (!write(row.join(',').toUtf8()+"\r\n")) return fail(file.errorString());
        }
    }
    if (!file.commit()) return fail(file.errorString());
    error.clear();
    return true;
}

} // namespace MotionOcc
