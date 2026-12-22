#pragma once
#pragma execution_character_set("utf-8")

#include "RigidMotion.h"
#include <QSaveFile>
#include <QSet>
#include <cmath>
#include <limits>

namespace MotionOcc {
// 一行对应实际接受的求解帧。无值处留空，避免把没有结果的时刻解释成零或延续末值。
inline bool exportChannelHistoryCsv(const QString& path,const RigidResult& r,
                                    std::size_t& missing,QString& error)
{
    missing=0;
    const auto reject=[&](const QString& text){error=text;return false;};
    if (r.frames.empty() || r.channels.empty()) return reject("此方案没有可导出的求解通道。");
    double time=-std::numeric_limits<double>::infinity();
    for (const auto& frame:r.frames) {
        if (!std::isfinite(frame.seconds) || frame.seconds<0 || frame.seconds<=time)
            return reject("结果帧的时刻必须递增且非负。");
        time=frame.seconds;
    }
    QByteArray header="time_s";
    QSet<QString> keys;
    for (const auto& ch:r.channels) {
        if (ch.components<=0 || ch.components>std::numeric_limits<int>::max()/64 ||
            std::size_t(ch.components)>std::numeric_limits<std::size_t>::max()/r.frames.size() ||
            ch.values.size()>r.frames.size()*std::size_t(ch.components))
            return reject(QStringLiteral("通道 %1 的分量数或长度与时间轴不一致。").arg(ch.variable));
        for (int j=0;j<ch.components;++j) {
            const auto label=ch.sourceType==QLatin1String("cableSegments")?QString("_E%1").arg(j+1):
                ch.sourceType==QLatin1String("cableNodes")?QString("_N%1").arg(j+1):
                ch.components==3?QStringLiteral("_")+QString("XYZ").mid(j,1):
                ch.components==1?QString():QString("_%1").arg(j+1);
            QString key=ch.sourceType+"_"+QString::number(ch.sourceId)+"_"+ch.variable+label+"("+ch.unit+")";
            if (keys.contains(key)) return reject(QStringLiteral("存在同名通道 %1，请检查结果。").arg(key));
            keys.insert(key);
            if (key.contains(',') || key.contains('"') || key.contains('\r') || key.contains('\n'))
                key="\""+key.replace('"',QStringLiteral("\"\""))+"\"";
            header.append(',').append(key.toUtf8());
        }
    }
    header.append('\n');
    QSaveFile file(path);
    if (!file.open(QIODevice::WriteOnly) || file.write(header)!=header.size())
        return reject(QStringLiteral("无法写入文件。%1").arg(file.errorString()));
    std::size_t blanks=0;
    QByteArray line;
    const auto append=[&](double x) {line.append(QByteArray::number(x,'g',17));};
    for (std::size_t i=0;i<r.frames.size();++i) {
        line.resize(0);
        append(r.frames[i].seconds);
        for (const auto& ch:r.channels) {
            for (int j=0;j<ch.components;++j) {
                const auto k=i*std::size_t(ch.components)+j;
                line.append(',');
                if (k>=ch.values.size() || !std::isfinite(ch.values[k])) {++blanks;continue;}
                append(ch.values[k]);
            }
        }
        line.append('\n');
        if (file.write(line)!=line.size())
            return reject(QStringLiteral("未能写入第 %1 帧。%2").arg(i+1).arg(file.errorString()));
    }
    if (!file.commit()) return reject(QStringLiteral("无法保存文件。%1").arg(file.errorString()));
    missing=blanks;
    error.clear();
    return true;
}
} // namespace MotionOcc
