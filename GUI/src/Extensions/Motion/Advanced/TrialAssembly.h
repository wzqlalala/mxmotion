#pragma once

#include "NativeMotionDocument.h"
#include <TopTools_IndexedMapOfShape.hxx>
#include <TopoDS_Shape.hxx>
#include <QMatrix4x4>
#include <map>

namespace MxGeo {
enum class TopoKind {Vertex,Edge,Face};
struct SmartPickHit {
    uint32_t instanceNodeId=0,protoId=0,subShapeIndex=0;
    TopoKind topoKind=TopoKind::Face;
    bool isValid() const { return instanceNodeId && subShapeIndex; }
};

// 使用交换文件内的实体序号，保留同名实例。几何身份还包含文件摘要以防止误用已替换的拓扑。
class MxAssemblyDocument {
public:
    struct Instance {
        uint32_t protoId=0;
        QString name;
        TopoDS_Shape shape;
        TopTools_IndexedMapOfShape faceMap,edgeMap;
        QVector<QVector3D> topoVertexPoints;
        QMatrix4x4 worldTransform;
        QString featureSource;
    };
    // 轨迹和包络按实际来源校核实体，其他几何操作及回读默认校核整套装配。
    bool load(const QString& path,const MotionOcc::NativeMotionDocument& doc,QString& error,bool checkAssembly=true);
    const Instance* node(uint32_t id) const {
        auto it=instances.find(id);
        return it==instances.end()?nullptr:&it->second;
    }
    const Instance* prototype(uint32_t id) const {return node(id);}
    QMatrix4x4 effectiveWorldMatrix(uint32_t id) const {return node(id)?node(id)->worldTransform:QMatrix4x4();}
    QString featureSignature(uint32_t nodeId,uint32_t index,bool edge) const {
        const auto* item=node(nodeId);
        const auto& source=item && !item->featureSource.isEmpty()?item->featureSource:digest;
        return "step:"+source+":"+QString::number(nodeId)+(edge?":E":":F")+QString::number(index);
    }
    QString sourceHash() const {return digest;}
    std::map<uint32_t,Instance> instances;
private:
    QString digest;
};
}
