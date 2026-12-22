#pragma once

#include "GeometryWorkbench/MxAssemblyScope.h"
#include <QJsonArray>
#include <QQuaternion>
#include <cmath>

// 配合几何均取自零件原型。预览移动实例后再次拾取，也不会把临时位姿写入局部几何。
namespace MxUi::AdvancedMate {
using K=MxGeo::AssemblyMateKind;
using Mate=MxGeo::AssemblyMateConstraint;
using Doc=MxGeo::MxAssemblyDocument;
using Hit=MxGeo::SmartPickHit;
using F=MxGeo::AnalyticFeatureMeta;
using Tag=F::FeatureKind;
using V=QVector3D;

inline QJsonArray xyz(const V& p){return {p.x(),p.y(),p.z()};}
inline V transverse(const V& axis){
    const V seed=std::abs(axis.x())<.95f?V(1,0,0):V(0,1,0);
    return (seed-axis.normalized()*V::dotProduct(axis.normalized(),seed)).normalized();
}
inline F feature(const Doc& doc,const Hit& hit){
    const auto* n=doc.node(hit.instanceNodeId);
    const auto* p=n && n->protoId==hit.protoId?doc.prototype(hit.protoId):nullptr;
    const auto i=hit.subShapeIndex;
    if(p && i) {
        if(hit.topoKind==MxGeo::TopoKind::Face && i<p->faceMeta.size())return p->faceMeta[i];
        if(hit.topoKind==MxGeo::TopoKind::Edge && i<p->edgeMeta.size())return p->edgeMeta[i];
    }
    return {};
}
inline bool point(const Doc& doc,const Hit& hit){
    const auto* proto=doc.prototype(hit.protoId);
    const auto f=feature(doc,hit);
    return (hit.topoKind==MxGeo::TopoKind::Vertex && proto && hit.subShapeIndex &&
            hit.subShapeIndex<proto->topoVertexPoints.size()) || f.kind==Tag::Sphere || f.kind==Tag::CircleEdge;
}
inline bool circular(const F& f){return f.kind==Tag::Cylinder || f.kind==Tag::CircleEdge;}
inline bool axis(const F& f){return f.hasInferredAxis() || f.kind==Tag::LineEdge;}
inline bool direction(const F& f){return axis(f) || f.kind==Tag::Plane;}
inline bool usesReferenceDatum(K k) {
    return k==K::PointOnLine || k==K::PointOnPlane || k==K::LineOnPlane || k==K::DistanceRange ||
           k==K::AngleRange || k==K::FrameAlign || k==K::Tangent;
}
inline bool third(K k){return k==K::Symmetry || k==K::EqualSpacing;}
inline bool secondPart(K k){return k==K::Width || k==K::SlotMate;}
inline bool supported(const Doc& doc,K k,const Hit& hit,bool moving) {
    const auto f=feature(doc,hit);
    const bool plane=f.kind==Tag::Plane;
    switch(k) {
    case K::Width:return plane || (moving && (circular(f) || point(doc,hit) || f.kind==Tag::LineEdge));
    case K::Tangent:return plane || f.kind==Tag::Cylinder || f.kind==Tag::Sphere;
    case K::PointOnPlane:case K::DistanceRange:return moving?point(doc,hit) || plane:plane;
    case K::LineOnPlane:return moving?axis(f):plane;
    case K::PointOnLine:return moving?point(doc,hit):axis(f);
    case K::Symmetry:case K::EqualSpacing:return point(doc,hit) || plane || f.kind==Tag::Cylinder;
    case K::AngleRange:return direction(f);
    case K::SlotMate:return circular(f);
    case K::RigidGroup:case K::FrameAlign:return true;
    default:return false;
    }
}
inline void extra(QJsonObject& params,const QString& prefix,const Hit& h) {
    params[prefix]=int(h.instanceNodeId);
    params[prefix+"Index"]=int(h.subShapeIndex);
    params[prefix+"Topo"]=int(h.topoKind);
}
inline Hit restore(const Doc& doc,const Mate& m,const QString& prefix) {
    Hit h;
    if(prefix=="moving" || prefix=="reference") {
        const bool left=prefix=="moving";
        h.instanceNodeId=left?m.movingNodeId:m.referenceNodeId;
        h.topoKind=MxGeo::TopoKind(left?m.movingTopoKindRaw:m.referenceTopoKindRaw);
        h.subShapeIndex=left?m.movingSubIndex:m.referenceSubIndex;
    } else {
        h.instanceNodeId=m.parameters.value(prefix).toInt();
        h.topoKind=MxGeo::TopoKind(m.parameters.value(prefix+"Topo").toInt());
        h.subShapeIndex=m.parameters.value(prefix+"Index").toInt();
    }
    const auto* n=doc.node(h.instanceNodeId);
    if(!n)return {};
    h.protoId=n->protoId;
    return h;
}

inline bool lock(const Doc& doc,Mate& m,const Mate* previous=nullptr) {
    const auto* a=doc.node(m.movingNodeId);
    const auto* b=doc.node(m.referenceNodeId);
    const auto* d=m.referenceDatumId?doc.datum(m.referenceDatumId):nullptr;
    if(!a || (!b && !d))return false;
    if(previous && previous->parameters.value("lockRotation").toBool() &&
       previous->movingNodeId==m.movingNodeId && previous->referenceNodeId==m.referenceNodeId &&
       previous->referenceDatumId==m.referenceDatumId && previous->movingSubIndex==m.movingSubIndex &&
       previous->referenceSubIndex==m.referenceSubIndex && previous->movingTopoKindRaw==m.movingTopoKindRaw &&
       previous->referenceTopoKindRaw==m.referenceTopoKindRaw) {
        m.parameters=previous->parameters;
        return true;
    }
    const V u=a->worldTransform.mapVector(m.movingLocalAxis).normalized();
    V v=b?b->worldTransform.mapVector(m.referenceLocalAxis).normalized():d->normalOrAxis.normalized();
    const V x=transverse(m.movingLocalAxis);
    const V target=QQuaternion::rotationTo(u,m.flipAlignment?-v:v).rotatedVector(a->worldTransform.mapVector(x));
    m.parameters["lockRotation"]=true;
    m.parameters["movingX"]=xyz(x);
    m.parameters["referenceX"]=xyz(b?b->worldTransform.inverted().mapVector(target):target);
    return true;
}

struct Options {
    QString mode="center";
    double lo=0.,hi=0.,value=0.;
    uint32_t datum=0;
    bool internal=false,flip=false;
};

inline bool build(const Doc& doc,K k,const Hit& a,const Hit& b,const Hit& c,const Hit& e,
                  const Options& opt,Mate& m,QString& error) {
    auto fail=[&](QString text){error=text;return false;};
    const auto* left=doc.node(a.instanceNodeId);
    const auto* right=doc.node(b.instanceNodeId);
    const auto* datum=opt.datum?doc.datum(opt.datum):nullptr;
    const bool useDatum=datum && usesReferenceDatum(k);
    if(!left || left->isSubAssembly || left->protoId!=a.protoId || (!useDatum &&
       (!right || right->isSubAssembly || right->protoId!=b.protoId || left==right)))
        return fail("请选择不同零件上的定位几何。");
    if(!supported(doc,k,a,true) || (!useDatum && !supported(doc,k,b,false)))return fail("所选几何不适用于此配合，请按行提示重新选择。");
    m=doc.makeMateFromPicks(k,a,b,useDatum?opt.datum:0,opt.value,opt.flip);
    auto& p=m.parameters;
    auto f=feature(doc,a),g=feature(doc,b);
    if(useDatum) {
        g.kind=datum->kind==MxGeo::DatumKind::Plane?Tag::Plane:Tag::LineEdge;
        if((k==K::PointOnLine && !axis(g)) || (k!=K::PointOnLine && k!=K::FrameAlign && k!=K::AngleRange && g.kind!=Tag::Plane))
            return fail("请选择与当前配合匹配的基准面或轴。");
        m.referenceLocalPoint=datum->originWorld;m.referenceLocalAxis=datum->normalOrAxis;
    }
    if(k==K::Width) {
        auto mid=[](const F& first,const F& second,V& at,V& normal)->double {
            if(first.kind!=Tag::Plane || second.kind!=Tag::Plane ||
               V::crossProduct(first.axis.normalized(),second.axis.normalized()).length()>1.e-5f)return 0.;
            normal=first.axis.normalized();
            const double width=V::dotProduct(second.origin-first.origin,normal);
            if(width<0)normal=-normal;
            at=first.origin+normal*float(std::abs(width)*.5);
            return std::abs(width);
        };
        if(e.instanceNodeId!=b.instanceNodeId)return fail("请在同一槽件上选择两个内侧平面。");
        const double slot=mid(g,feature(doc,e),m.referenceLocalPoint,m.referenceLocalAxis);
        if(slot<1.e-6)return fail("槽内侧应为两个不重合的平行面。");
        double insert=0;
        if(f.kind==Tag::Plane) {
            if(c.instanceNodeId!=a.instanceNodeId)return fail("请在插入件上选择另一个外侧面。");
            insert=mid(f,feature(doc,c),m.movingLocalPoint,m.movingLocalAxis);
            if(insert<1.e-6)return fail("插入件外侧应为两个不重合的平行面。");
            extra(p,"movingSecond",c);p["widthTarget"]="faces";
        } else if(axis(f)) {
            p["widthTarget"]="axis";insert=circular(f)?2.*f.radius:0.;
        } else p["widthTarget"]="point";
        if(insert>slot+1.e-6)return fail("插入件宽度超过槽宽。");
        extra(p,"referenceSecond",e);
        p["widthMode"]=opt.mode;p["movingWidth"]=insert;p["referenceWidth"]=slot;
    } else if(k==K::Tangent) {
        const bool cylinders=f.kind==Tag::Cylinder && g.kind==Tag::Cylinder;
        if(!cylinders && (f.kind==Tag::Plane)==(g.kind==Tag::Plane))return fail("请选圆柱与平面、球面与平面或两个圆柱面。");
        p["tangentKind"]=cylinders?"cylinderCylinder":f.kind==Tag::Sphere || g.kind==Tag::Sphere?"spherePlane":"cylinderPlane";
        p["internal"]=cylinders && opt.internal;p["reverseRoles"]=f.kind==Tag::Plane;
        p["movingRadius"]=f.radius;p["referenceRadius"]=g.radius;
    } else if(third(k)) {
        if(datum) {
            if(k==K::Symmetry && datum->kind!=MxGeo::DatumKind::Plane)return fail("对称基准应为平面。");
            p["thirdDatum"]=int(opt.datum);
        } else {
            const auto* last=doc.node(c.instanceNodeId);
            if(!last || last->protoId!=c.protoId || !c.isValid())return fail(k==K::Symmetry?"请选择对称面。":"请选择另一端点。");
            if(k==K::Symmetry && feature(doc,c).kind!=Tag::Plane)return fail("对称面应为平面。");
            if(k==K::EqualSpacing && (!supported(doc,k,c,false) || last==left || c==b))return fail("请在端部零件上选择另一个端点。");
            const auto helper=doc.makeMateFromPicks(K::PointCoincidence,c,{},0,0,false);
            extra(p,"third",c);
            p["thirdPoint"]=xyz(helper.movingLocalPoint);p["thirdAxis"]=xyz(helper.movingLocalAxis);
        }
    } else if(k==K::RigidGroup) {
        const auto tr=right->worldTransform.inverted()*left->worldTransform;
        QJsonArray matrix;for(int i=0;i<4;++i)for(int j=0;j<4;++j)matrix.append(tr(i,j));
        p["relativeTransform"]=matrix;
    } else if(k==K::DistanceRange || k==K::AngleRange) {
        p["min"]=opt.lo;p["max"]=opt.hi;
    } else if(k==K::SlotMate) {
        const auto h=feature(doc,e);
        if(e.instanceNodeId!=b.instanceNodeId || !circular(h) || std::abs(g.radius-h.radius)>1.e-5 ||
           std::abs(V::dotProduct(h.axis.normalized(),g.axis.normalized()))<.999999f)
            return fail("请选择同一槽件上等半径、轴线平行的两端圆弧。");
        if(f.radius>g.radius+1.e-5)return fail("销的直径大于槽宽。");
        const V step=h.origin-g.origin;
        if(step.length()<1.e-6f || std::abs(V::dotProduct(step.normalized(),g.axis.normalized()))>1.e-5f)
            return fail("槽两端的圆心应互不重合，且位于同一横截面。");
        extra(p,"referenceSecond",e);p["referenceX"]=xyz(step.normalized());
        m.referenceLocalPoint=(h.origin+g.origin)*.5f;
        p["min"]=-.5*step.length();p["max"]=.5*step.length();
    } else if(k==K::FrameAlign) {
        if(!direction(f)){m.movingLocalPoint={};m.movingLocalAxis={0,0,1};}
        if(!datum && !direction(g)){m.referenceLocalPoint={};m.referenceLocalAxis={0,0,1};}
        p["movingX"]=xyz(transverse(m.movingLocalAxis));
        p["referenceX"]=xyz(datum?datum->xAxis:transverse(m.referenceLocalAxis));
    }
    return true;
}

inline QString gaps(const Doc& doc,const Mate& m) {
    if(m.kind!=K::Width)return {};
    const auto* a=doc.node(m.movingNodeId);
    const auto* b=doc.node(m.referenceNodeId);
    if(!a || !b)return {};
    const double half=.5*(m.parameters.value("referenceWidth").toDouble()-m.parameters.value("movingWidth").toDouble());
    const double delta=V::dotProduct(a->worldTransform.map(m.movingLocalPoint)-b->worldTransform.map(m.referenceLocalPoint),
                                     b->worldTransform.mapVector(m.referenceLocalAxis).normalized());
    return QStringLiteral("\n两侧间隙  %1 / %2 mm").arg(std::max(0.,half+delta),0,'g',6).arg(std::max(0.,half-delta),0,'g',6);
}
}
