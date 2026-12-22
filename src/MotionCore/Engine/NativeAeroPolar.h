#pragma once
#include "NativePhysicalInput.h"
#include <QFile>
#include <QJsonArray>
#include <QRegularExpression>
#include <QStringList>
#include <QtMath>
#include <array>
#include <cmath>

namespace MotionOcc {

// 表头决定来源列与裸数单位。无表头时沿用攻角（度）、升力系数、阻力系数的顺序。
// 仅在整张表通过校验后替换原数据，表内统一存储角度制。
inline bool readAeroPolar(const QString& path,QJsonArray& table,QString& error) {
    error.clear();
    QFile file(path);
    if(!file.open(QIODevice::ReadOnly)) { error=file.errorString();return false; }
    const auto bytes=file.read(4*1024*1024+1);
    if(file.error()!=QFile::NoError) { error=file.errorString();return false; }
    if(bytes.size()>4*1024*1024) { error="系数表超过 4 MiB，请先裁剪。";return false; }
    const auto lines=QString::fromUtf8(bytes).split('\n');
    const QRegularExpression separator("[,;\\t]");
    const QRegularExpression label(
        QStringLiteral(R"(^(攻角|迎角|alpha|α|升力系数|阻力系数|cl|cd)\s*(?:\[([^\]]+)\]|\(([^)]+)\)|_([^\s]+))?$)"));
    std::array<int,3> column{{0,1,2}};
    bool first=true;
    QString angleUnit="deg";
    QJsonArray rows;
    for(int i=0;i<lines.size();++i) {
        const auto line=lines.at(i).trimmed();
        if(line.isEmpty() || line.startsWith('#'))continue;
        const auto parts=line.split(separator);
        if(parts.size()!=3) { error=QString("第 %1 行应有三列。").arg(i+1);return false; }
        if(first) {
            first=false;
            std::array<int,3> mapped{{-1,-1,-1}};
            int labels=0;
            for(int j=0;j<3;++j) {
                const auto match=label.match(parts[j].trimmed().toLower());
                if(!match.hasMatch())continue;
                const auto name=match.captured(1);
                const int key=(name=="cl" || name=="升力系数")?1:(name=="cd" || name=="阻力系数")?2:0;
                if(mapped[key]>=0) { error=QString("第 %1 行的列名 %2 重复。").arg(i+1).arg(parts[j]);return false; }
                mapped[key]=j;
                ++labels;
                const auto unit=(match.captured(2)+match.captured(3)+match.captured(4)).trimmed();
                if(key==0) {
                    if(unit=="rad" || unit=="弧度")angleUnit="rad";
                    else if(!unit.isEmpty() && unit!="deg" && unit!="°" && unit!="度") {
                        error=QString("第 %1 列攻角单位应为 deg、° 或 rad。").arg(j+1);return false;
                    }
                } else if(!unit.isEmpty() && unit!="1" && unit!="无量纲") {
                    error=QString("第 %1 列气动系数应为无量纲。").arg(j+1);return false;
                }
            }
            if(labels) {
                if(labels!=3) {error="表头须各含一列攻角、升力系数 CL 和阻力系数 CD。";return false;}
                column=mapped;
                continue;
            }
        }
        std::array<double,3> v{};
        for(int k=0;k<3;++k) {
            const int j=column[k];
            const auto value=parts[j].trimmed();
            QString why;
            if(value.isEmpty() || !parsePhysicalValue(value,k==0?angleUnit:QStringLiteral("1"),v[k],why)
               || !std::isfinite(v[k])) {
                error=QString("第 %1 行第 %2 列数值或单位无效。").arg(i+1).arg(j+1)+why;return false;
            }
        }
        if(angleUnit=="rad")v[0]=qRadiansToDegrees(v[0]);
        if(std::abs(v[0])>90. || (!rows.isEmpty() && v[0]<=rows.last().toArray().at(0).toDouble())) {
            error=QString("第 %1 行攻角须在 −90° 至 90° 内严格递增。").arg(i+1);return false;
        }
        if(v[2]<0.) {error=QString("第 %1 行阻力系数 CD 不能为负。").arg(i+1);return false;}
        if(rows.size()>=32768) {error="气动系数表最多支持 32768 行。";return false;}
        rows.append(QJsonArray{v[0],v[1],v[2]});
    }
    if(rows.size()<2) {error="系数表至少需要两行数据。";return false;}
    table=rows;
    return true;
}

} // namespace MotionOcc
