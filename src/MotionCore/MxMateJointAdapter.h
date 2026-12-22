#pragma once
#include "MxMateJointRules.h"
#include "MxMotionCadLinks.h"

namespace MxMateJoints {
inline List fromAssembly(const MxGeo::MxAssemblyDocument& assembly,const Doc& doc) {
    QVector<Relation> relations;
    using K=MxGeo::AssemblyMateKind;
    for(const auto& m:assembly.assemblyMates()) {
        if(m.suppressed)continue;
        Relation r;
        r.id=int(m.mateId);
        r.name=m.name;
        r.kind=int(m.kind);
        r.moving=int(m.movingNodeId);r.reference=int(m.referenceNodeId);
        r.datum=m.referenceDatumId!=0;
        r.flip=m.flipAlignment;r.axial=m.axialOffsetEnabled;
        r.offset=m.kind==K::DistanceOffset && r.flip?-m.offsetOrAngle:m.offsetOrAngle;
        r.index=int(m.movingSubIndex);r.dimension=int(m.movingTopoKindRaw);
        const auto* moving=assembly.node(m.movingNodeId);
        const auto* base=assembly.node(m.referenceNodeId);
        r.lockRotation=m.kind==K::Concentric && m.parameters.value("lockRotation").toBool();
        if(m.kind>=K::Width)r.error="这条装配配合不自动转为运动副，请按实际运动要求选择运动副。";
        else if(!moving || !base)r.error="配合引用的实例已失效，请重新选择。";
        else if(!m.satisfied)r.error="配合未满足，请先解决装配冲突。";
        else {
            // 使用真实安装位置，不叠加爆炸图或结果回放位姿。
            r.point=moving->worldTransform.map(m.movingLocalPoint);
            r.direction=moving->worldTransform.mapVector(m.movingLocalAxis);
            r.target=base->worldTransform.map(m.referenceLocalPoint);
            r.axis=base->worldTransform.mapVector(m.referenceLocalAxis);
            if(r.lockRotation) {
                // 校验实际相对转角，避免在锁转后又改动初始姿态时误建移动副。
                const auto transverse=[&](const QString& field,const QMatrix4x4& pose,const V& axis) -> V {
                    const auto a=m.parameters.value(field).toArray();
                    if(a.size()!=3 || !a[0].isDouble() || !a[1].isDouble() || !a[2].isDouble())return {};
                    const auto x=pose.mapVector({float(a[0].toDouble()),float(a[1].toDouble()),float(a[2].toDouble())});
                    const auto n=axis.normalized();
                    return (x-n*V::dotProduct(x,n)).normalized();
                };
                const auto x=transverse("movingX",moving->worldTransform,r.direction);
                const auto y=transverse("referenceX",base->worldTransform,r.axis);
                if(!finiteVector(x) || !finiteVector(y) || x.isNull() || y.isNull() || (x-y).length()>2.e-5f)
                    r.error="锁转方向与装配位置不符，请重新求解装配。";
            }
        }
        relations<<r;
    }
    auto list=recommendations(doc,relations);
    for(auto& p:list) {
        if(!p.allowed() || p.index<=0)continue;
        MxGeo::SmartPickHit hit;
        hit.instanceNodeId=uint32_t(p.source);
        const auto* node=assembly.node(hit.instanceNodeId);
        if(!node)continue;
        hit.protoId=node->protoId;
        hit.subShapeIndex=uint32_t(p.index);
        hit.topoKind=static_cast<MxGeo::TopoKind>(p.dimension);
        using T=MxGeo::TopoKind;
        if(hit.topoKind!=T::Face && hit.topoKind!=T::Edge && hit.topoKind!=T::Vertex)continue;
        p.reference=MxMotionCore::motionCadReference(assembly,doc,hit,p.origin,p.type=="Spherical"?V():p.axis);
        if(p.reference.isEmpty()){p.type.clear();p.reason="几何引用已失效，请重新拾取。";}
    }
    return list;
}
}
