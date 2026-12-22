#include "MxMotionCadLinks.h"
#include "MxMeasurementSurface.h"
#include "Engine/NativeMeasurementReplay.h"
#include <QDataStream>
#include <QCryptographicHash>
#include <algorithm>

namespace MxMotionCore {
namespace {
QJsonObject jsonPoint(QVector3D v) { return {{"x",v.x()},{"y",v.y()},{"z",v.z()}}; }
QVector3D asPoint(QJsonValue value) {
    auto p=value.toObject();
    return {float(p["x"].toDouble()),float(p["y"].toDouble()),float(p["z"].toDouble())};
}
int owner(const MotionOcc::NativeMotionDocument& model, int pid) {
    int found=-1;
    for (auto it=model.bodyPartBindings.cbegin();it!=model.bodyPartBindings.cend();++it) {
        if (!it.value().contains(pid)) continue;
        if (found>=0) return -2;
        found=it.key();
    }
    return found;
}
QJsonObject feature(const MxGeo::MxAssemblyDocument& assembly,const MxGeo::SmartPickHit& hit) {
    if (hit.topoKind==MxGeo::TopoKind::Vertex) {
        const auto* n=assembly.node(hit.instanceNodeId);
        const auto* p=n?assembly.prototype(n->protoId):nullptr;
        if (!p || !hit.subShapeIndex || hit.subShapeIndex>=p->topoVertexPoints.size()) return {};
        return {{"nodeId",int(hit.instanceNodeId)},{"vertexId",int(hit.subShapeIndex)},
                {"position",jsonPoint(p->topoVertexPoints[hit.subShapeIndex])}};
    }
    return measurementFeatureReference(assembly,hit,hit.topoKind==MxGeo::TopoKind::Edge);
}
QString problem(const MxGeo::MxAssemblyDocument& assembly,const MotionOcc::NativeMotionDocument& doc,
                const QJsonObject& ref,bool checkShape) {
    const int pid=ref["nodeId"].toInt(-1);
    if (pid<=0 || !assembly.node(pid)) return "实例已删除";
    if (ref.contains("owner") && ref["owner"].toInt()!=owner(doc,pid)) return "运动体关联已改变";
    if (!checkShape) return {};
    MxGeo::SmartPickHit hit;
    hit.instanceNodeId=uint32_t(pid);
    hit.protoId=assembly.node(pid)->protoId;
    if (ref.contains("vertexId")) {
        hit.topoKind=MxGeo::TopoKind::Vertex;
        hit.subShapeIndex=ref["vertexId"].toInt();
        const auto current=feature(assembly,hit);
        if (current.isEmpty() || current["position"]!=ref["position"]) return "顶点已删除或改变";
    } else {
        const bool edge=ref.contains("edgeId");
        hit.topoKind=edge?MxGeo::TopoKind::Edge:MxGeo::TopoKind::Face;
        hit.subShapeIndex=ref[edge?"edgeId":"faceId"].toInt();
        const auto current=feature(assembly,hit);
        if (current.isEmpty() || current["signature"]!=ref["signature"])
            return edge?"边已删除或改变":"面已删除或改变";
    }
    return {};
}
void follow(QJsonObject& row, const QString& field, const QJsonObject& ref,
            const MxGeo::MxAssemblyDocument& assembly,const MotionOcc::NativeMotionDocument& model, bool sensor, const QMap<int,QVector3D>* centers) {
    if (!ref.contains("local")) return;
    const auto matrix=assembly.effectiveWorldMatrix(ref["nodeId"].toInt());
    auto world=matrix.map(asPoint(ref["local"]));
    if (sensor) {
        auto point=row.value(field).toObject();
        const int body=field=="referencePoint"?row["targetBodyId"].toInt(-1):point["bodyId"].toInt(-1);
        if (body>=0) {
            const auto center=asPoint(model.entity("bodies",body)["centerOfMass"]);
            world-=centers?centers->value(body,center):center;
        }
        if (field!="referencePoint") {
            point["localPos"]=jsonPoint(world);
            row[field]=point;
        } else row[field]=jsonPoint(world);
    } else {
        row[field]=jsonPoint(world);
        if (field=="localI" && row.contains("actionPoint")) row["actionPoint"]=row[field];
        if (field=="localOrigin" && row.contains("originPoint")) row["originPoint"]=row[field];
        if (field=="localTarget" && row.contains("targetPoint")) row["targetPoint"]=row[field];
        if (field=="actionPoint" && row.contains("origin")) row["origin"]=row[field];
    }
    if (ref.contains("localAxis"))
        row[sensor?"planeNormal":"axis"]=jsonPoint(matrix.mapVector(asPoint(ref["localAxis"])).normalized());
}
QString title(const QString& group) {
    if (group=="sensors") return "测量";
    if (group=="joints") return "运动副";
    if (group=="bodyDrives") return "驱动";
    if (group=="markers") return "标记点";
    return "载荷";
}
}

QJsonObject motionCadReference(const MxGeo::MxAssemblyDocument& assembly,
                               const MotionOcc::NativeMotionDocument& model,
                               const MxGeo::SmartPickHit& hit, QVector3D worldPoint, QVector3D worldAxis) {
    auto ref=feature(assembly,hit);
    if (ref.isEmpty()) return {};
    bool valid=false;
    const auto inverse=assembly.effectiveWorldMatrix(hit.instanceNodeId).inverted(&valid);
    if (!valid) return {};
    ref["owner"]=owner(model,int(hit.instanceNodeId));
    ref["local"]=jsonPoint(inverse.map(worldPoint));
    if (worldAxis.lengthSquared()>1.e-10f) ref["localAxis"]=jsonPoint(inverse.mapVector(worldAxis).normalized());
    return ref;
}

QStringList refreshMotionCadLinks(const MxGeo::MxAssemblyDocument& assembly,
                                  MotionOcc::NativeMotionDocument& doc,bool checkShape,const QMap<int,QVector3D>* centers) {
    auto data=doc.root["motionData"].toObject();
    QStringList issues;
    bool edited=false;
    for (const auto& group : data.keys()) {
        if (!data.value(group).isArray()) continue;
        auto values=data.value(group).toArray();
        bool dirty=false;
        for (int i=0;i<values.size();++i) {
            auto row=values.at(i).toObject();
            const auto links=row.value("cadReferences").toObject();
            const bool sensor=group=="sensors";
            const bool active=row.value("enabled").toBool(true);
            if(group=="vectorForces" && row.contains("pressureFace")) {
                QString error;
                if(!applyPlanarPressure(assembly,doc,row,error)) {
                    if(active) issues<<QString("平面压力「%1」 #%2 · %3").arg(row["name"].toString()).arg(row["id"].toInt()).arg(error);
                } else if(row!=values.at(i).toObject()) {values[i]=row;dirty=true;}
                continue;
            }
            if (links.isEmpty() && !sensor) continue;
            auto valid=[&](const QJsonObject& ref) {
                const auto why=problem(assembly,doc,ref,checkShape);
                if (why.isEmpty()) return true;
                if (active) {
                    const auto name=row.value("name").toString();
                    issues << QString("%1「%2」 #%3 引用的实例 #%4 %5，请重新拾取或改用独立坐标。")
                        .arg(title(group),name).arg(row["id"].toInt()).arg(ref["nodeId"].toInt()).arg(why);
                }
                return false;
            };
            if (sensor && row.value("sensorType")=="Distance") {
                const auto quantity=row.value("variable").toString();
                if (quantity.startsWith("Edge") || quantity=="FaceFaceDistance" || quantity=="SurfaceDistance" || quantity=="PointEdgeDistance") {
                    for (const auto& key : {"surfaceRef","featureRefA"}) {
                        const auto ref=row.value(key).toObject();
                        if (!ref.isEmpty()) valid(ref);
                    }
                }
            }
            for (auto link=links.constBegin();link!=links.constEnd();++link) {
                if (link.value().isArray()) {
                    for (const auto& item : link.value().toArray()) valid(item.toObject());
                    continue;
                }
                const auto ref=link.value().toObject();
                static const QSet<QString> pointKeys={"origin","actionPoint","localI","localJ","localOrigin","localTarget",
                                                      "pointA","pointB","referencePoint","momentPoint","localPosition","centerOfMass"};
                if (valid(ref) && pointKeys.contains(link.key()) && row.contains(link.key()))
                    follow(row,link.key(),ref,assembly,doc,sensor,centers);
            }
            if (row!=values.at(i).toObject()) { values[i]=row; dirty=true; }
        }
        if (dirty) { data[group]=values; edited=true; }
    }
    if (edited) doc.root["motionData"]=data;
    issues.removeDuplicates();
    return issues;
}

QString motionAssemblySignature(const MxGeo::MxAssemblyDocument& assembly,
                                const MotionOcc::NativeMotionDocument& model,int scenario) {
    QSet<int> nodes;
    for (const auto& ids : model.bodyPartBindings) for (int id : ids) nodes.insert(id);
    const auto inputs=MotionOcc::inputMeasurements(model,scenario);
    for (const auto& item : model.collection("sensors")) {
        const auto sensor=item.toObject();
        if (!inputs.contains(sensor["id"].toInt())) continue;
        for (const auto& key : {"surfaceRef","featureRefA"}) {
            const auto id=sensor[key].toObject()["nodeId"].toInt(-1);
            if (id>0) nodes.insert(id);
        }
    }
    if (nodes.isEmpty()) return {};
    auto ids=nodes.values();
    std::sort(ids.begin(),ids.end());
    QByteArray bytes;
    QDataStream out(&bytes,QIODevice::WriteOnly);
    out.setVersion(QDataStream::Qt_5_15);
    for (int id : ids) {
        out << qint32(id);
        const auto* node=assembly.node(uint32_t(id));
        const auto* proto=node?assembly.prototype(node->protoId):nullptr;
        if (!proto) { out << quint32(0); continue; }
        out << quint32(node->protoId) << node->worldTransform << node->densityKgPerMm3
            << node->material.youngModulusMPa << node->material.poissonRatio << node->material.materialDamping;
        const auto& props=proto->unitDensityMass;
        out << props.volumeMm3 << props.centroidMm;
        for (const double value : props.inertiaAtCentroid) out << value;
        out << quint32(proto->topoVertexPoints.size()) << quint32(proto->edgeMap.Extent()) << quint32(proto->faceMap.Extent());
        for (const auto& p : proto->topoVertexPoints) out << p;
    }
    return QString::fromLatin1(QCryptographicHash::hash(bytes,QCryptographicHash::Sha256).toHex());
}
} // namespace MxMotionCore
