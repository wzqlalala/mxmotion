#pragma once
#pragma execution_character_set("utf-8")
#include "RigidMotion.h"
#include <QSaveFile>
#include <QStringList>
#include <QSet>
#include <cmath>

namespace MotionOcc {
namespace Harness {
inline bool cableConnectionChannel(const QString& key) {
    return key.startsWith("Branch") || key.startsWith("Guide") || key.startsWith("Pair");
}

// 一条线的全部连接按保存帧输出。向量使用世界坐标，力矩基准点及两侧编号随通道写入。
// 表头只含固定通道名和单位，避免将用户输入的对象名当成电子表格表达式。
inline bool exportCsv(const QString& file,const RigidResult& r,int id,QString& error) {
    error.clear();
    if (file.isEmpty() || id<0 || r.frames.empty()) {
        error="请先选择已有线束结果的线缆和输出文件。";return false;
    }
    std::vector<const ResultChannel*> columns;
    QSet<QString> keys;
    QStringList headers{QStringLiteral("time[s]")};
    for (const auto& c:r.channels) {
        if (c.sourceType!="flexibleCables" || c.sourceId!=id || !cableConnectionChannel(c.variable)) continue;
        const auto safe=[](const QString& s) {
            for (const auto ch:s) if (!ch.isLetterOrNumber() && ch!='_' && ch!='/' && ch!=QChar(0xb7))
                return false;
            return !s.isEmpty();
        };
        if ((c.components!=1 && c.components!=3) || c.values.size()!=r.frames.size()*c.components ||
            !safe(c.variable) || !safe(c.unit) || keys.contains(c.variable)) {
            error=QString("连接通道 %1 不完整或重复，请重新求解。").arg(c.variable);return false;
        }
        keys.insert(c.variable);columns.push_back(&c);
        for (int dir=0;dir<c.components;++dir) {
            const auto axis=c.components==3?"."+QString("XYZ").mid(dir,1):QString();
            headers.append(c.variable+axis+"["+c.unit+"]");
        }
    }
    if (columns.empty()) {
        error="该线没有分支、导向或接触时程。请在建立连接的一侧选择线缆。";return false;
    }
    QSaveFile out(file);
    if (!out.open(QIODevice::WriteOnly)) {error=out.errorString();return false;}
    auto write=[&](const QByteArray& bytes){
        if (out.write(bytes)==bytes.size()) return true;
        error=out.errorString();return false;
    };
    if (!write(QByteArray("\xEF\xBB\xBF")+headers.join(',').toUtf8()+"\r\n")) return false;
    QByteArray row;
    for (std::size_t i=0;i<r.frames.size();++i) {
        const double t=r.frames[i].seconds;
        if (!std::isfinite(t) || (i && !(t>r.frames[i-1].seconds))) {
            error=QString("第 %1 帧时间无效。").arg(i+1);return false;
        }
        row=QByteArray::number(t,'g',17);
        for (const auto* c:columns) for (int k=0;k<c->components;++k) {
            const double v=c->values[i*c->components+k];
            if (!std::isfinite(v)) {
                error=QString("第 %1 帧的 %2 不是有限数值。").arg(i+1).arg(c->variable);return false;
            }
            row.append(',').append(QByteArray::number(v,'g',17));
        }
        if (!write(row.append("\r\n"))) return false;
    }
    if (!out.commit()) {error=out.errorString();return false;}
    return true;
}
} // namespace Harness
} // namespace MotionOcc
