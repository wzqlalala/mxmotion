#include "MxMotionCadLinks.h"

#include <QQuaternion>
#include <QJsonArray>
#include <QSet>
#include <cmath>

namespace MxMotionCore {
namespace {
using Doc=MotionOcc::NativeMotionDocument;
struct Anchor {
    QVector3D source,current;
};

bool position(const QJsonValue& value,QVector3D& point) {
    const auto o=value.toObject();
    if(!o["x"].isDouble() || !o["y"].isDouble() || !o["z"].isDouble())return false;
    point=QVector3D(o["x"].toDouble(),o["y"].toDouble(),o["z"].toDouble());
    return std::isfinite(point.lengthSquared());
}

bool anchor(const QJsonObject& spec,const Doc& doc,Anchor& a) {
    if(!position(spec["source"],a.source))return false;
    a.current=a.source;
    for(const auto& item:spec["joints"].toArray()) {
        const auto ref=item.toObject();
        const int id=ref["id"].toInt(-1);
        const auto joint=doc.entity("joints",id);
        QVector3D start,now;
        if(id<0 || !position(joint["origin"],now) || !position(ref["origin"],start) ||
           !ref["factor"].isDouble())return false;
        a.current+=(now-start)*float(ref["factor"].toDouble());
    }
    return std::isfinite(a.current.lengthSquared());
}

// 套杆两端分别从各自的定位点刚性移动，保持每个零件的几何尺寸。
bool displacement(const QJsonObject& rule,const Doc& doc,QMatrix4x4& transform,QString& error) {
    Anchor a,b;
    if(!anchor(rule["origin"].toObject(),doc,a)){
        error="零件定位引用的铰点或源位置无效。";return false;
    }
    QQuaternion turn;
    if(rule.contains("toward")) {
        if(!anchor(rule["toward"].toObject(),doc,b) ||
           (b.source-a.source).lengthSquared()<1.e-10f || (b.current-a.current).lengthSquared()<1.e-10f) {
            error="连杆两端重合或定位引用已失效，请检查连接点。";return false;
        }
        const auto from=b.source-a.source,to=b.current-a.current;
        if(from!=to) turn=QQuaternion::rotationTo(from,to);
    }
    if(a.source!=a.current || !turn.isIdentity()) {
        transform.translate(a.current);
        transform.rotate(turn);
        transform.translate(-a.source);
    }
    return true;
}
bool matches(const QMatrix4x4& x,const QMatrix4x4& y) {
    for(int i=0;i<3;++i)for(int j=0;j<4;++j)
        if(std::abs(x(i,j)-y(i,j))>(j==3?1.e-4f:1.e-6f))return false;
    return true;
}
}

bool hasJointPlacements(const Doc& doc) {
    return !doc.root["geometryExchange"].toObject()["jointPlacements"].toArray().isEmpty();
}

bool placeJointParts(MxGeo::MxAssemblyDocument& assembly,const Doc* previous,
                     const Doc& next,QString& error,int* changed) {
    error.clear();
    if(changed)*changed=0;
    const auto gx=next.root["geometryExchange"].toObject();
    const auto rules=gx["jointPlacements"].toArray();
    if(rules.isEmpty())return true;
    if(gx["instanceOrder"]!="step") {
        error="可调零件缺少几何实例顺序。";return false;
    }
    // 初次导入按 STEP 顺序定位。后续核对运动体归属与名称，避免替换或重排后错绑。
    QMap<int,int> mapped;
    const auto parts=gx["parts"].toArray();
    if(!previous) {
        int index=0;
        for(const auto& node:assembly.nodes())if(!node.isSubAssembly && node.protoId)
            mapped[++index]=node.nodeId;
        if(index!=parts.size()){error="几何文件的零件数量与工程不符。";return false;}
    } else {
        for(const auto& v:gx["bindings"].toArray()) {
            const auto row=v.toObject();const int body=row["bodyId"].toInt(-1);
            const auto slotsArray=row["partIds"].toArray();
            const auto live=next.bodyPartBindings.value(body);
            for(int i=0;i<slotsArray.size();++i) {
                const int slot=slotsArray[i].toInt();
                if(slot<1 || slot>parts.size())continue;
                const auto src=parts.at(slot-1).toObject();
                const QString label=src["name"].toString();
                auto valid=[&](int id){
                    const auto* node=assembly.node(uint32_t(id));
                    return node && !node->isSubAssembly && node->protoId && node->name==label;
                };
                int unique=-1;
                for(int id:live) if(valid(id)) {
                    if(unique!=-1){unique=-2;break;}
                    unique=id;
                }
                if(unique>=0)mapped[slot]=unique;
                else if(unique==-2 && live.size()==slotsArray.size() && valid(live[i]))mapped[slot]=live[i];
            }
        }
    }
    QMap<uint32_t,QMatrix4x4> target;
    QSet<uint32_t> covered;
    for(const auto& v:rules) {
        const auto rule=v.toObject();
        QMatrix4x4 oldOffset,newOffset;
        if(!displacement(rule,next,newOffset,error) ||
           (previous && !displacement(rule,*previous,oldOffset,error)))return false;
        const auto delta=newOffset*oldOffset.inverted();
        for(const auto& p:rule["partIds"].toArray()) {
            int slot=p.toInt(-1);
            const auto id=uint32_t(mapped.value(slot,0));
            const auto* node=assembly.node(id);
            if(!id || !node || covered.contains(id)) {
                error=QString("可调零件 #%1 的名称、归属或定位规则已改变，请检查装配。").arg(slot);return false;
            }
            covered.insert(id);
            if(!matches(newOffset,oldOffset))target[id]=delta*node->worldTransform;
        }
    }
    if(target.isEmpty())return true;
    const auto original=assembly.capturePositions();
    auto adjusted=original;
    for(auto it=target.cbegin();it!=target.cend();++it) {
        const auto* node=assembly.node(it.key());
        const auto* parent=node->parentNodeId?assembly.node(node->parentNodeId):nullptr;
        bool ok=true;
        const auto inverse=parent?parent->worldTransform.inverted(&ok):QMatrix4x4{};
        if(!ok){error="可调零件的上层装配变换无效。";return false;}
        adjusted.localPoses[it.key()]=inverse*it.value();
    }
    assembly.restorePositions(adjusted);
    if(!original.mates.empty()) {
        if(!assembly.solveAssemblyMates(&error)) {assembly.restorePositions(original);return false;}
        for(auto it=target.cbegin();it!=target.cend();++it) {
            if(!matches(it.value(),assembly.node(it.key())->worldTransform)) {
                error=QString("现有配合限制了 %1 的位置，无法安装至候选铰点。").arg(assembly.node(it.key())->name);
                assembly.restorePositions(original);return false;
            }
        }
    }
    if(changed)*changed=target.size();
    return true;
}
} // namespace MxMotionCore
