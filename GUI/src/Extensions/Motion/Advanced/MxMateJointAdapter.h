#pragma once
#include "MxMateJointRules.h"
#include "MxMotionCadLinks.h"
#include "TrialMates.h"

namespace MxMateJoints {
// 调用方已将工作台零件绑定映射为源 STEP 实例序号，原工程仍使用工作台编号。
inline List fromAssembly(const MxGeo::MxAssemblyDocument& assembly,const Doc& doc) {
    QVector<Relation> relations;
    const auto labels=objectLabels(doc.root.value("assemblyOffsets").toArray(),"装配配合");
    for(const auto item:doc.root.value("assemblyOffsets").toArray()) {
        const auto m=item.toObject();
        if(m["suppressed"].toBool())continue;
        Relation r;
        r.id=m["id"].toInt();r.name=labels.value(r.id);
        r.kind=m["type"].toInt(MxGeo::Translation);
        if(r.kind==MxGeo::Translation)continue;
        if(r.kind==MxGeo::Coincident && m["pointMatch"].toBool())r.kind=Point;
        r.moving=m["moving"].toInt();r.reference=m["reference"].toInt();
        r.datum=m["datum"].toInt()>0;
        r.flip=m["flip"].toBool();r.axial=m["axial"].toBool();
        r.offset=m["value"].toDouble();
        r.index=m["movingIndex"].toInt();r.dimension=m["movingDimension"].toInt(-1);
        const auto* moving=assembly.node(r.moving);
        const auto* base=assembly.node(r.reference);
        r.lockRotation=r.kind==Axis && m["lockRotation"].toBool();
        if(r.kind>=MxGeo::Width)
            r.error="该配合包含额外约束，请按机构需要手动建立运动副。";
        else if(!moving || !base)r.error="配合引用的实例已失效，请重新选择。";
        else {
            const bool step=m["stepCoordinates"].toBool();
            const auto u=moving->worldTransform*(step?QMatrix4x4():MxGeo::sourcePose(doc,r.moving));
            const auto v=base->worldTransform*(step?QMatrix4x4():MxGeo::sourcePose(doc,r.reference));
            r.point=u.map(MxGeo::readPoint(m["movingPoint"]));
            r.direction=u.mapVector(MxGeo::readPoint(m["movingAxis"]));
            r.target=v.map(MxGeo::readPoint(m["referencePoint"]));
            r.axis=v.mapVector(MxGeo::readPoint(m["referenceAxis"]));
            if(r.lockRotation){
                // 只比较垂直于轴线的分量，兼容两根轴的反向表示。
                const auto radial=[](V x,V z){z.normalize();return (x-z*V::dotProduct(x,z)).normalized();};
                const auto ax=radial(u.mapVector(MxGeo::readPoint(m["movingX"])),r.direction);
                const auto bx=radial(v.mapVector(MxGeo::readPoint(m["referenceX"])),r.axis);
                if(!finiteVector(ax) || !finiteVector(bx) || ax.isNull() || bx.isNull() || (ax-bx).length()>2.e-5f)
                    r.error="周向位置与锁定旋转不符，请重新检查装配。";
            }
            if(m["movingPoint"].toArray().size()!=3 || m["referencePoint"].toArray().size()!=3)
                r.error="缺少配合点，请重新拾取。";
        }
        relations<<r;
    }
    auto list=recommendations(doc,relations);
    for(auto& p:list) {
        if(!p.allowed() || p.index<=0 || p.dimension<0 || p.dimension>2)continue;
        MxGeo::SmartPickHit hit;
        hit.instanceNodeId=uint32_t(p.source);
        hit.protoId=uint32_t(p.source);
        hit.subShapeIndex=uint32_t(p.index);
        hit.topoKind=static_cast<MxGeo::TopoKind>(p.dimension);
        p.reference=MxMotionCore::motionCadReference(assembly,doc,hit,p.origin,p.type=="Spherical"?V():p.axis);
        if(p.reference.isEmpty()){p.type.clear();p.reason="几何引用已失效，请重新拾取。";}
    }
    return list;
}
}
