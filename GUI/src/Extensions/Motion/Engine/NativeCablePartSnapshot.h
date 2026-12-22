#pragma once
#pragma execution_character_set("utf-8")

#include "NativeMotionGeometry.h"
#include <QSet>
#include <QMap>
#include <QJsonArray>
#include <algorithm>
#include <memory>
#include <vector>

namespace MotionOcc {
// 单独保留本次装配中的零件三角面，不复用动力学接触用的减面网格，
// 也不在回放时从可能已改变的几何模型重新采样。
struct CablePartSnapshot {
    int bodyId=-1,partId=-1;
    QString bodyName,name,problem;
    std::vector<double> nodes;
    std::vector<int> triangles;
};
struct CablePartSet {
    std::vector<CablePartSnapshot> parts;
};
template<class Mesh,class Name>
void captureCableParts(NativeMotionGeometry& geometry,const NativeMotionDocument& doc,
                       const std::map<int,Vector3d>& centers,Mesh mesh,Name name) {
    const auto cables=doc.collection("flexibleCables");
    if (std::none_of(cables.constBegin(),cables.constEnd(),
                     [](const QJsonValue& x){return x.toObject().value("enabled").toBool(true);})) return;
    // 各宿主分配的叶件编号不同。只认唯一且完全相同的交换实例名，
    // 不用运行时序号反查源文件；同名实例、用户改名均保留当前文档的名称。
    QMap<QString,QString> translated;
    const auto exchange=doc.root.value("geometryExchange").toObject();
    if (exchange.value("instanceOrder")=="step") {
        for (const auto& entry:exchange.value("parts").toArray()) {
            const auto item=entry.toObject();
            const auto instance=item.value("occurrence").toString().trimmed();
            if (instance.isEmpty()) continue;
            const auto display=item.value("name").toString().trimmed();
            translated.insert(instance,translated.contains(instance) || display.isEmpty()?instance:display);
        }
    }
    QSet<int> flexible;
    for (const auto* table:{"autoFlexBodies","importedMnfBodies"})
        for (const auto& v:doc.collection(table)) {
            const auto body=v.toObject();
            if (body.value("enabled").toBool(true)) flexible.insert(body.value("bodyId").toInt(-1));
        }
    auto data=std::make_shared<CablePartSet>();
    size_t remaining=96u*1024u*1024u;
    int skipped=0;
    for (const auto& entry:centers) {
        const int body=entry.first;
        if (body<0 || flexible.contains(body)) continue;
        const auto label=doc.entity("bodies",body).value("name").toString();
        for (const int part:doc.bodyPartBindings.value(body)) {
            CablePartSnapshot p;
            p.bodyId=body;p.partId=part;p.bodyName=label;
            if (p.bodyName.isEmpty()) p.bodyName=QString("运动体 %1").arg(body);
            const auto current=name(part).trimmed();
            p.name=translated.value(current,current);
            if (p.name.isEmpty()) p.name=QString("零件 %1").arg(part);
            if (remaining<120u) {
                p.problem="本次求解保留的零件表面已达容量上限。请减少参与装配的零件后重算。";
            } else {
                try {
                    auto source=mesh(part,entry.second);
                    const auto count=source.nodes.size()*sizeof(double)+source.triangles.size()*sizeof(int);
                    if (source.nodes.size()<9 || source.nodes.size()%3 || source.triangles.size()<3 || source.triangles.size()%3) {
                        p.problem="未取得该零件的三角面。";
                    } else if (count>remaining) {
                        p.problem="该零件的表面网格超过本次检查的剩余容量。";
                    } else {
                        p.nodes=std::move(source.nodes);
                        p.triangles=std::move(source.triangles);
                        remaining-=count;
                    }
                } catch (const std::exception&) {
                    p.problem="无法提取该零件的表面，请检查装配几何。";
                }
            }
            if (!p.problem.isEmpty()) ++skipped;
            data->parts.push_back(std::move(p));
        }
    }
    if (skipped) geometry.diagnostics.append(QString("有 %1 个零件未取得检查用表面。").arg(skipped));
    if (!data->parts.empty()) geometry.cableParts=std::move(data);
}
} // namespace MotionOcc
