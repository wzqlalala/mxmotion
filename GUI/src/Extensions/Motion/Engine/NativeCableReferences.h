#pragma once
#pragma execution_character_set("utf-8")
#include "NativeMotionDocument.h"

namespace MotionOcc {

// 删除前指出具体连接位置，避免把失效引用当成地面或让新对象复用旧编号。
inline QStringList cableUsers(const NativeMotionDocument& doc,const QString& source,int id) {
    QStringList result;
    if (id<0) return result;
    if (source=="flexibleCables") {
        for (const auto& v:doc.collection("flexibleCables")) {
            const auto row=v.toObject();
            if (row.value("id").toInt(-1)==id) continue;
            const QString label=row.value("name").toString(QString("线缆 #%1").arg(row.value("id").toInt()));
            if (row.value("harnessBranch").toObject().value("mainId").toInt(-1)==id)
                result<<label+"（支线连接）";
            for (const auto& contact:row.value("cableContacts").toArray())
                if (contact.toObject().value("otherId").toInt(-1)==id) result<<label+"（线间接触）";
        }
        return result;
    }
    if (source!="bodies" && source!="markers") return result;
    const bool marker=source=="markers";
    for (const QString group:{"tensionCables","flexibleCables","pulleyCables"}) {
        const bool rope=group=="tensionCables", flex=group=="flexibleCables";
        if (marker && !rope) continue;
        for (const auto& v:doc.collection(group)) {
            const auto row=v.toObject();
            const bool onMarkers=rope && (row.contains("markerIId") || row.contains("markerJId"));
            QStringList positions;
            for (const QString end:{"I","J"}) {
                if (flex && row.value("endCondition"+end)=="Free") continue;
                const int ref=row.value((onMarkers?"marker":"body")+end+"Id").toInt(-1);
                const bool directly=onMarkers==marker && ref==id;
                const bool viaMarker=!marker && onMarkers && ref>=0 && doc.entity("markers",ref).value("bodyId").toInt(-1)==id;
                if (directly || viaMarker)
                    positions.append((end=="I"?QStringLiteral("首端"):QStringLiteral("末端"))+(onMarkers?"标记点":""));
            }
            if (!rope) {
                const auto anchors=row.value(flex?"waypoints":"pulleys").toArray();
                for (int i=0;i<anchors.size();++i) {
                    const auto anchor=anchors.at(i).toObject();
                    if (anchor.value("bodyId").toInt(-1)!=id) continue;
                    if (!flex) positions<<QStringLiteral("滑轮 %1").arg(i+1);
                    else {
                        if (anchor.value("clampMode").toString("Free")=="Free") continue;
                        const bool active=row.value("routeMode")=="Waypoints";
                        positions<<(active?QStringLiteral("路径点 %1"):QStringLiteral("路径点 %1（已保留的连接）")).arg(i+1);
                    }
                }
                if (flex) {
                    const auto guides=row.value("harnessGuides").toArray();
                    for (int i=0;i<guides.size();++i)
                        if (guides.at(i).toObject().value("bodyId").toInt(-1)==id)
                            positions<<QStringLiteral("导向夹具 %1").arg(i+1);
                }
                if (flex && row.value("contactBodyIds").toArray().contains(id))
                    positions<<(row.value("contactEnabled").toBool()?QStringLiteral("接触体"):QStringLiteral("已保留的接触体"));
            }
            if (!positions.isEmpty()) {
                const QString category=rope?"只拉绳索":flex?"柔性线缆":"滑轮拉索";
                const auto label=row.value("name").toString(category+" #"+QString::number(row.value("id").toInt(-1)));
                result<<QStringLiteral("%1  ·  %2").arg(label,positions.join("、"));
            }
        }
    }
    return result;
}

// 旧工程的自由端、无约束点和已改用标记点的绳索，可能残留不参与连接的运动体编号。
// 仅在删除原运动体时清除该编号，不改变已安装的端点、路径形状和接触对象。
inline void clearUnusedCableBindings(NativeMotionDocument& doc,int id) {
    if (id<0) return;
    auto data=doc.root.value("motionData").toObject();
    bool changed=false;
    for (const QString group:{"flexibleCables","tensionCables"}) {
        const bool flex=group=="flexibleCables";
        auto rows=data.value(group).toArray();
        bool touched=false;
        for (int n=0;n<rows.size();++n) {
            auto row=rows.at(n).toObject();
            const bool markers=row.contains("markerIId") || row.contains("markerJId");
            bool edited=false;
            for (const QString e:{"I","J"}) {
                const auto key="body"+e+"Id";
                if ((flex?row.value("endCondition"+e)=="Free":markers) && row.value(key).toInt(-1)==id) {
                    row[key]=-1;
                    edited=true;
                }
            }
            if (flex) {
                auto points=row.value("waypoints").toArray();
                bool updated=false;
                for (int i=0;i<points.size();++i) {
                    auto wp=points.at(i).toObject();
                    if (wp.value("bodyId").toInt(-1)==id && wp.value("clampMode").toString("Free")=="Free") {
                        wp["bodyId"]=-1;
                        points.replace(i,wp);
                        updated=true;
                    }
                }
                if (updated) {row["waypoints"]=points;edited=true;}
            }
            if (edited) {rows.replace(n,row);touched=true;}
        }
        if (touched) {data[group]=rows;changed=true;}
    }
    if (changed) doc.root["motionData"]=data;
}
} // namespace MotionOcc
