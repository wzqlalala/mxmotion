#pragma once

#include "GeoKernel/TrialMateFeatures.h"
#include "GeoKernel/TrialMateAdvancedFeatures.h"
#include "GeometryWorkbench/MxAdvancedMateInputs.h"
#include "GeometryWorkbench/MxAssemblyScope.h"
#include <QHash>
#include <QSet>
#include <vector>

namespace MxUi::MateRecognition {
using Mate = MxGeo::AssemblyMateConstraint;
using Kind = MxGeo::AssemblyMateKind;
using Document = MxGeo::MxAssemblyDocument;

struct Candidate {
    Mate mate;
    double clearance = 0., overlap = 0.;
    QVector3D center;
};

inline QString title(Kind kind) {
    if(kind == Kind::Concentric) return QStringLiteral("同轴");
    if(kind == Kind::TouchAlign) return QStringLiteral("贴合");
    if(kind >= Kind::Width)return MxGeo::advancedMateLabel(kind);
    return QStringLiteral("距离");
}

// 将已连接的分量作为整体。已有路径时不再自动添加一条边，包括两个固定件经机架相连的情形。
class Connections {
    QHash<uint32_t,uint32_t> parent;
    uint32_t root(uint32_t i) const {
        while(parent.contains(i)) i = parent.value(i);
        return i;
    }
public:
    explicit Connections(const Document& doc) {
        for(const auto& n : doc.nodes()) if(n.cadGrounded) join(n.nodeId, 0);
        for(const auto& m : doc.assemblyMates()) {
            if(m.suppressed) continue;
            join(m.movingNodeId, m.kind == Kind::FixComponent || m.referenceDatumId ? 0 : m.referenceNodeId);
            if(m.thirdNodeId())join(m.movingNodeId,m.thirdNodeId());
        }
    }
    bool allowed(const Mate& m) const {
        if(connected(m.movingNodeId,m.referenceNodeId))return false;
        const auto c=m.thirdNodeId();
        return !c || c==m.referenceNodeId || c==m.movingNodeId || !connected(m.movingNodeId,c);
    }
    bool join(const Mate& m){
        if(!allowed(m))return false;
        join(m.movingNodeId,m.referenceNodeId);
        if(m.thirdNodeId())join(m.movingNodeId,m.thirdNodeId());
        return true;
    }
    bool connected(uint32_t a, uint32_t b) const {return root(a) == root(b);}
    bool join(uint32_t a, uint32_t b) {
        a = root(a);
        b = root(b);
        if(a == b) return false;
        if(a == 0) std::swap(a,b);
        parent.insert(a,b);
        return true;
    }
};

inline std::vector<Candidate> candidates(const Document& doc, double maxGap) {
    MxMateFeatures::Scanner scan;
    MxMateAdvanced::Scanner advanced;
    for(const auto& d:doc.datums())if(d.kind==MxGeo::DatumKind::Plane)
        advanced.appendDatum(d.datumId,d.originWorld,d.normalOrAxis);
    for(const auto& n : doc.nodes()) {
        if(n.isSubAssembly || !n.protoId) continue;
        const auto* proto = doc.prototype(n.protoId);
        if(!proto || !proto->solidMap.Extent()) continue;
        scan.appendShapes(int(n.nodeId), proto->faceMap, n.worldTransform, proto->shape);
        advanced.appendShapes(int(n.nodeId),proto->faceMap,n.worldTransform,proto->shape);
    }
    const Connections existing(doc);
    std::vector<Candidate> found;
    for(auto p : scan.pairs(maxGap)) {
        if(existing.connected(p.first.slot,p.second.slot)) continue;
        // 优先让固定件或已连接机架的分量作参考。距离的正方向取参考面外法线。
        if(existing.connected(p.first.slot,0)) std::swap(p.first,p.second);
        const auto& x = doc.node(p.first.slot)->worldTransform;
        const auto& y = doc.node(p.second.slot)->worldTransform;
        Candidate c;
        auto& m = c.mate;
        m.kind = p.coaxial ? Kind::Concentric : p.value == 0. ? Kind::TouchAlign : Kind::DistanceOffset;
        m.movingNodeId = p.first.slot;
        m.referenceNodeId = p.second.slot;
        m.movingTopoKindRaw = m.referenceTopoKindRaw = uint8_t(MxGeo::TopoKind::Face);
        m.movingSubIndex = p.first.index;
        m.referenceSubIndex = p.second.index;
        m.movingLocalPoint = p.coaxial ? x.inverted().map(p.worldPoint) : p.first.point;
        m.referenceLocalPoint = p.coaxial ? y.inverted().map(p.worldPoint) : p.second.point;
        m.movingLocalAxis = p.first.axis;
        m.referenceLocalAxis = p.second.axis;
        m.flipAlignment = p.coaxial && QVector3D::dotProduct(x.mapVector(p.first.axis), y.mapVector(p.second.axis)) < 0;
        m.offsetOrAngle = p.value;
        c.center = p.worldPoint;
        c.overlap = p.overlap;
        c.clearance = p.clearance;
        found.push_back(c);
    }
    for(const auto& r:advanced.matches()){
        using T=MxMateAdvanced::Kind;
        using Shape=MxMateAdvanced::Shape;
        const bool fixed=existing.connected(r.moving.slot,0);
        if(fixed && r.kind==T::Width)continue;
        const auto& first=fixed?r.reference:r.moving;
        const auto& second=fixed?r.moving:r.reference;
        Candidate c;
        auto& m=c.mate;
        m.movingNodeId=first.slot;m.referenceNodeId=second.slot;
        if(existing.connected(m.movingNodeId,m.referenceNodeId))continue;
        m.movingTopoKindRaw=m.referenceTopoKindRaw=uint8_t(MxGeo::TopoKind::Face);
        m.movingSubIndex=first.index;m.referenceSubIndex=second.index;
        m.movingLocalPoint=first.point;m.referenceLocalPoint=second.point;
        m.movingLocalAxis=first.axis;m.referenceLocalAxis=second.axis;
        m.flipAlignment=r.flip;
        c.center=doc.node(first.slot)->worldTransform.map(first.point);
        auto& p=m.parameters;
        const auto extra=[&](const QString& key,const MxMateAdvanced::Feature& f){
            if(!f.slot){p[key+"Datum"]=f.index;return;}
            p[key]=f.slot;p[key+"Index"]=f.index;p[key+"Topo"]=int(MxGeo::TopoKind::Face);
            p[key+"Point"]=AdvancedMate::xyz(f.point);p[key+"Axis"]=AdvancedMate::xyz(f.axis);
        };
        if(r.kind==T::Width){
            m.kind=Kind::Width;
            if(r.movingSecond.slot)extra("movingSecond",r.movingSecond);
            extra("referenceSecond",r.referenceSecond);
            p["widthMode"]="center";p["widthTarget"]=first.shape==Shape::Plane?"faces":first.shape==Shape::Cylinder?"axis":"point";
            p["movingWidth"]=r.movingWidth;p["referenceWidth"]=r.referenceWidth;
            c.clearance=.5*(r.referenceWidth-r.movingWidth);
        }else if(r.kind==T::Symmetry){
            m.kind=Kind::Symmetry;extra("third",r.third);
        }else{
            m.kind=Kind::Tangent;
            p["tangentKind"]=r.reference.shape==Shape::Cylinder?"cylinderCylinder":r.moving.shape==Shape::Sphere?"spherePlane":"cylinderPlane";
            p["movingRadius"]=first.radius;p["referenceRadius"]=second.radius;
            p["reverseRoles"]=first.shape==Shape::Plane;p["internal"]=r.internal;
        }
        if(existing.allowed(m))found.push_back(c);
    }
    return found;
}

inline bool commit(Document& doc, const std::vector<Mate>& selected, QString& error) {
    if(selected.empty()) { error = QStringLiteral("请勾选需要创建的配合。"); return false; }
    Connections connected(doc);
    for(const auto& m : selected) {
        if(!doc.node(m.movingNodeId) || !doc.node(m.referenceNodeId)) {
            error = QStringLiteral("零件已变化，请重新识别。");
            return false;
        }
        if(!connected.join(m)) {
            error = QStringLiteral("所选配合会重复连接或形成闭环，请取消其中一项。");
            return false;
        }
    }
    const auto before = doc.capturePositions();
    for(const auto& m : selected) {
        if(!doc.addAssemblyMate(m,error)) {
            doc.restorePositions(before);
            return false;
        }
    }
    return true;
}
}

