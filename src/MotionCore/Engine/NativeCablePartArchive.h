#pragma once
#pragma execution_character_set("utf-8")
#include "NativeCablePartSnapshot.h"
#include <QDataStream>
#include <QIODevice>
#include <cmath>
#include <set>

namespace MotionOcc::CablePartArchive {
inline void write(QDataStream& out,const CablePartSet& data) {
    out<<quint32(data.parts.size());
    for (const auto& p:data.parts) {
        out<<qint32(p.bodyId)<<qint32(p.partId);
        for (const auto& name:{p.bodyName,p.name,p.problem}) out<<name.toUtf8();
        out<<quint32(p.nodes.size())<<quint32(p.triangles.size());
        for (double x:p.nodes) out<<x;
        for (int i:p.triangles) out<<qint32(i);
    }
}
inline std::shared_ptr<const CablePartSet> read(QDataStream& in) {
    const auto enough=[&](quint64 n) {
        return in.status()==QDataStream::Ok && in.device() && in.device()->bytesAvailable()>=qint64(n);
    };
    auto data=std::make_shared<CablePartSet>();
    quint32 count=0;
    in>>count;
    if (count==0 || count>100000 || !enough(quint64(count)*28)) return {};
    data->parts.reserve(count);
    std::set<std::pair<int,int>> ids;
    quint64 remaining=96u*1024u*1024u;
    for (quint32 k=0;k<count;++k) {
        qint32 body=-1,part=-1;
        in>>body>>part;
        if (body<0 || part<0 || !ids.emplace(body,part).second) return {};
        CablePartSnapshot p;
        p.bodyId=body;p.partId=part;
        for (auto* label:{&p.bodyName,&p.name,&p.problem}) {
            quint32 n=0;
            in>>n;
            if (n==0xffffffffu) continue;
            if (n>65536 || !enough(n)) return {};
            QByteArray bytes(int(n),char(0));
            if (n && in.readRawData(bytes.data(),int(n))!=int(n)) return {};
            *label=QString::fromUtf8(bytes);
        }
        quint32 vertices=0,indices=0;
        in>>vertices>>indices;
        const auto bytes=8*quint64(vertices)+4*quint64(indices);
        if (vertices%3 || indices%3 || bytes>remaining || !enough(bytes)) return {};
        if (p.problem.isEmpty()?(vertices<9 || indices<3):(vertices || indices)) return {};
        remaining-=bytes;
        p.nodes.resize(vertices);p.triangles.resize(indices);
        for (double& x:p.nodes) {in>>x;if (!std::isfinite(x)) return {};}
        for (int& i:p.triangles) {
            qint32 id=-1;in>>id;
            if (id<0 || quint32(id)>=vertices/3) return {};
            i=id;
        }
        if (in.status()!=QDataStream::Ok) return {};
        data->parts.push_back(std::move(p));
    }
    return data;
}
inline bool bound(const CablePartSet& parts,const NativeMotionDocument& doc) {
    for (const auto& p:parts.parts) if (!doc.bodyPartBindings.value(p.bodyId).contains(p.partId)) return false;
    return true;
}
} // namespace MotionOcc::CablePartArchive
