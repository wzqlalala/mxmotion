#include "NativeDriveRestraints.h"
#include <QQueue>
#include <QSet>
#include <QStringList>

namespace MotionOcc {
namespace {
bool enabled(const QJsonObject& row) {return !row.isEmpty() && row.value("enabled").toBool(true);}
QString display(const QJsonObject& row) {
    return QString("「%1」#%2").arg(row.value("name").toString()).arg(row.value("id").toInt());
}
}

bool prepareActiveConstraints(NativeMotionDocument& document,QString& error) {
    auto data=document.root.value("motionData").toObject();
    QMap<QString,QMap<int,QString>> disabled;
    for(const auto& key:QStringList{"joints","couplings","drives"}) {
        QJsonArray kept;
        for(const auto& value:data.value(key).toArray()) {
            const auto row=value.toObject();
            if(enabled(row)) kept.append(row);
            else disabled[key].insert(row.value("id").toInt(),display(row));
        }
        if(disabled.contains(key)) data[key]=kept;
    }
    if(disabled.isEmpty()) return true;
    QStringList errors;
    for(auto group=data.constBegin();group!=data.constEnd();++group) {
        if(!group.value().isArray()) continue;
        const auto key=group.key();
        for(const auto& value:group.value().toArray()) {
            const auto row=value.toObject();
            if(!enabled(row)) continue;
            auto check=[&](QString type,QString field) {
                auto d=disabled.constFind(type);
                if(d==disabled.constEnd()) return;
                const auto target=d->value(row.value(field).toInt(-1));
                if(!target.isEmpty()) errors<<display(row)+" 仍引用已停用的 "+target+"。请启用目标、修改引用或停用引用者。";
            };
            if(key=="drives" || key=="electricMotors" || key=="hydraulicMotors" ||
               ((key=="hydraulicCylinders" || key=="emaActuators" || key=="ehaActuators") && row.value("mountMode")=="Joint"))
                check("joints","targetJointId");
            else if(key=="couplings") {
                check("joints","firstJointId");check("joints","secondJointId");
            } else if(key=="springs" && row.value("springType")!="BodyPoint") check("joints","jointId");
            else if(key=="controllers") check("drives","targetDriveId");
            else if(key=="sensors") {
                const auto type=row.value("sensorType").toString();
                if(type=="JointReaction") check("joints","targetJointId");
                if(type=="DriveActuation") check("drives","targetDriveId");
                if(type=="Output") check(row.value("sourceType").toString(),"sourceId");
            }
        }
    }
    if(!errors.isEmpty()) {error=errors.join("\n");return false;}
    document.root["motionData"]=data;
    return true;
}

DriveRestraint driveRestraint(const NativeMotionDocument& doc,int driveId) {
    const auto drive=doc.entity("drives",driveId);
    const auto target=doc.entity("joints",drive.value("targetJointId").toInt(-1));
    if(!enabled(drive) || !enabled(target) || drive.value("controlMode")=="Force" || drive.value("controlMode")=="Torque")
        return {};
    const bool rotate=drive.value("motionType")=="Rotation";
    const int i=target.value("actionBodyId").toInt(-1),j=target.value("baseBodyId").toInt(-1);
    if(i==j) return {};
    QSet<int> flexible;
    for(const auto& type:QStringList{"autoFlexBodies","importedMnfBodies"})
        for(const auto& item:doc.collection(type)) {
            const auto row=item.toObject();
            if(enabled(row)) flexible.insert(row.value("targetBodyId").toInt());
        }
    // 不把同一柔体的不同端口当成刚性连接。地面和已固定的多个刚体可形成跨体路径。
    struct Edge { int to,jointId;QString caption; };
    QMap<int,QVector<Edge>> graph;
    auto connect=[&](int a,int b,int id,const QString& name) {
        if(a==b || flexible.contains(a) || flexible.contains(b)) return;
        graph[a].append(Edge{b,id,name});
        graph[b].append(Edge{a,id,name});
    };
    for(const auto& item:doc.collection("bodies")) {
        const auto row=item.toObject();
        if(row.value("isFixed").toBool()) connect(row.value("id").toInt(),-1,-1,"固定体"+display(row));
    }
    for(const auto& item:doc.collection("joints")) {
        const auto row=item.toObject();
        if(!enabled(row) || row.value("id")==target.value("id")) continue;
        const auto kind=row.value("jointType").toString();
        // 固定副约束整个相对位姿，移动副及定向约束只证明不能相对转动。
        if(kind!="Fixed" && !(rotate && (kind=="Translational" || kind=="Direction"))) continue;
        connect(row.value("actionBodyId").toInt(-1),row.value("baseBodyId").toInt(-1),
                row.value("id").toInt(),display(row));
    }
    QQueue<int> todo;todo.enqueue(i);
    QSet<int> visited{i};
    QMap<int,Edge> parent;
    while(!todo.isEmpty()) {
        const int id=todo.dequeue();
        if(id==j) break;
        const auto adj=graph.constFind(id);
        if(adj==graph.constEnd()) continue;
        for(const auto& edge:*adj) if(!visited.contains(edge.to)) {
            visited.insert(edge.to);todo.enqueue(edge.to);
            parent.insert(edge.to,Edge{id,edge.jointId,edge.caption});
        }
    }
    if(!visited.contains(j)) return {};
    DriveRestraint result;
    QStringList links;
    for(int id=j;id!=i;) {
        const auto e=parent.value(id);
        links.prepend(e.caption);
        if(e.jointId>=0) result.jointId=e.jointId;
        id=e.to;
    }
    result.description="驱动"+display(drive)+" 所在的"+display(target)+" 两端仍由 "+links.join("、")+
        (rotate?" 限制相对转动。":" 限制相对位移。");
    return result;
}
}
