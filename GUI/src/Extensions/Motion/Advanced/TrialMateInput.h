#pragma once
#include "TrialMateModel.h"
#include <BRepAdaptor_Surface.hxx>
#include <BRepAdaptor_Curve.hxx>
#include <TopoDS.hxx>
#include <QQuaternion>
#include <algorithm>
#include <cmath>

namespace MxMotionExt::Trial::MateInput {
using namespace MxGeo;
using V=QVector3D;
inline bool plane(const MateAnchor& f){return f.kind==FeatureKind::Plane;}
inline bool line(const MateAnchor& f){return f.kind==FeatureKind::Axis || f.kind==FeatureKind::Origin;}
inline QString key(int i,int k){
    if(i==0)return "moving";
    if(i==1)return "reference";
    if(i==3)return "referenceSecond";
    return k==Width?"movingSecond":"third";
}
inline bool needed(int i,int k,const MateAnchor* a){
    if(i==0)return true;
    if(i==1)return k!=Fixed && k!=MxGeo::Translation;
    if(i==2)return k==Symmetry || k==EqualSpacing || (k==Width && plane(a[0]));
    return k==Width || k==SlotMate;
}
inline QString caption(int i,int k){
    if(k==Width)return QStringList{"插入件","槽内面一","另一外面","槽内面二"}.value(i);
    if(k==SlotMate)return QStringList{"销轴","槽端一","","槽端二"}.value(i);
    if(k==Symmetry)return QStringList{"移动点","参考点","对称面"}.value(i);
    if(k==EqualSpacing)return QStringList{"中间点","起点","终点"}.value(i);
    if(k==PointOnLine)return i?"参考线":"移动点";
    if(k==PointOnPlane || k==DistanceRange)return i?"参考面":"移动点";
    if(k==LineOnPlane)return i?"参考面":"移动线";
    return i?"参考件":"移动件";
}
inline QString help(int i,int k){
    if(k==Width)return i==0?"选一侧外平面、圆柱、轴线或定位点。":i==2?"选同一插入件的另一平行外面。":"选同一支座上界定净宽的两个平行内面。";
    if(k==SlotMate)return i?"依次选直槽两端的圆边或半圆柱面。":"选销的圆边或圆柱面。";
    if(k==Symmetry && i==2)return "选对称平面或列表中的平面基准。";
    if(k==Tangent)return "选圆柱与平面、球与平面或两个圆柱。";
    if(k==DistanceRange)return i?"选择平面，沿法向测量有符号距离。":"可选顶点、面心、圆心或零件原点。";
    if(k==RigidGroup)return "按当前相对位置组合，可用连续装配逐件加入。";
    if(k==FrameAlign)return "按所选原点和 Z 轴对齐，各自的 X 轴决定周向。";
    return {};
}
inline double radius(const MxAssemblyDocument& ass,const MateAnchor& f){
    const auto* n=f.slot>0?ass.node(f.slot):nullptr;
    if(!n || f.index<1)return 0.;
    try{
        if(f.dimension==1 && f.index<=n->edgeMap.Extent()){
            BRepAdaptor_Curve c(TopoDS::Edge(n->edgeMap(f.index)));
            if(c.GetType()==GeomAbs_Circle)return c.Circle().Radius();
        }
        if(f.dimension==2 && f.index<=n->faceMap.Extent()){
            BRepAdaptor_Surface s(TopoDS::Face(n->faceMap(f.index)));
            if(s.GetType()==GeomAbs_Cylinder)return s.Cylinder().Radius();
            if(s.GetType()==GeomAbs_Sphere)return s.Sphere().Radius();
        }
    }catch(const Standard_Failure&){}
    return 0.;
}
inline void writeAnchor(QJsonObject& r,const QString& p,const MateAnchor& f){
    r[p]=std::max(0,f.slot);
    if(f.slot<0)r[p+"Datum"]=-f.slot;else r.remove(p+"Datum");
    r[p+"Point"]=pointArray(f.point);
    r[p+"Axis"]=pointArray(f.axis.isNull()?V(0,0,1):f.axis.normalized());
    r[p+"Dimension"]=f.dimension;r[p+"Index"]=f.index;
}
inline bool midplane(const MateAnchor& f,const MateAnchor& g,V& p,V& n,double& w){
    if(!plane(f) || !plane(g) || g.slot!=f.slot || f.slot<=0 ||
       V::crossProduct(f.axis,g.axis).length()>1.e-5f)return false;
    const auto d=V::dotProduct(g.point-f.point,f.axis);
    w=std::abs(d);n=d<0?-f.axis:f.axis;p=f.point+f.axis*(.5f*d);
    return w>1.e-6;
}
inline V transverse(const MotionOcc::NativeMotionDocument& doc,const MateAnchor& f){
    V x(1,0,0),y(0,1,0);
    if(f.slot>0){
        auto t=sourcePose(doc,f.slot);
        x=t.mapVector(x);y=t.mapVector(y);
    }else for(const auto& item:doc.root["assemblyDatums"].toArray()){
        const auto d=item.toObject();
        if(d["id"].toInt()==-f.slot){x=readPoint(d["x"],x);break;}
    }
    const auto z=f.axis.normalized();
    x-=z*V::dotProduct(x,z);
    if(x.lengthSquared()<1.e-8)x=y-z*V::dotProduct(y,z);
    if(x.lengthSquared()<1.e-8)x=V::crossProduct(z,{1,0,0});
    return x.normalized();
}
inline QMatrix4x4 world(const MxAssemblyDocument& ass,const MateAnchor& f){
    return f.slot>0?ass.effectiveWorldMatrix(f.slot):QMatrix4x4();
}
inline bool nearestFlip(const MxAssemblyDocument& ass,int k,const MateAnchor* a){
    auto u=a[0].axis,v=a[1].axis;
    if(k==Width){
        double w;V p;
        if(!midplane(a[0],a[2],p,u,w) || !midplane(a[1],a[3],p,v,w))return false;
    }
    const auto m=world(ass,a[0]),r=world(ass,a[1]);
    if(k==Tangent && (plane(a[0]) || plane(a[1]))){
        const V d=m.map(a[0].point)-r.map(a[1].point);
        return V::dotProduct(plane(a[0])?-d:d,plane(a[0])?m.mapVector(u):r.mapVector(v))<0;
    }
    return V::dotProduct(m.mapVector(u),r.mapVector(v))<0;
}
// 派生中面只用于求解。保留所选原始拓扑，编辑时按同一组几何重新计算。
inline bool prepare(const MxAssemblyDocument& ass,const MotionOcc::NativeMotionDocument& doc,
                    const MateAnchor* a,QJsonObject& r,bool unchanged,QString& error){
    const int k=r["type"].toInt();
    const auto& f=a[0];const auto& g=a[1];
    const auto fail=[&](const QString& t){error=t;return false;};
    for(int i:{2,3})if(needed(i,k,a)){
        if(!a[i].valid())return fail("请补选"+caption(i,k)+"。");
        writeAnchor(r,key(i,k),a[i]);
    }
    if(k==Width){
        V p,n;double width=0.,opening=0.;
        if(!midplane(g,a[3],p,n,opening))return fail("请在同一支座选择两个不重合的平行内面。");
        r["referencePoint"]=pointArray(p);r["referenceAxis"]=pointArray(n);
        if(plane(f)){
            if(!midplane(f,a[2],p,n,width))return fail("请在插入件上选择两个不重合的平行外面。");
            r["movingPoint"]=pointArray(p);r["movingAxis"]=pointArray(n);r["widthTarget"]="faces";
        }else if(f.kind==FeatureKind::Axis){
            width=2.*radius(ass,f);r["widthTarget"]="axis";
        }else r["widthTarget"]="point";
        r["movingWidth"]=width;r["referenceWidth"]=opening;
        if(width>opening+1.e-7)return fail(QString("插入件宽 %1 mm，超过槽宽 %2 mm。").arg(width).arg(opening));
        if(r["widthMode"]=="offset" && std::abs(r["value"].toDouble())>(opening-width)*.5+1.e-7)
            return fail(QString("偏置不能超过 ±%1 mm。").arg((opening-width)*.5));
    }else if(k==Symmetry || k==EqualSpacing){
        if(k==Symmetry && !plane(a[2]))return fail("对称面请选择平面或平面基准。");
        if(k==EqualSpacing && a[2].slot==g.slot && (a[2].point-g.point).length()<1.e-6)
            return fail("起点与终点不能重合。");
    }else if(k==Tangent){
        const auto x=radius(ass,f),y=radius(ass,g);
        const auto cylinder=[](const MateAnchor& t,double radius){return t.kind==FeatureKind::Axis && t.dimension==2 && radius>0.;};
        r["movingRadius"]=x;r["referenceRadius"]=y;r["reverseRoles"]=plane(f);
        if(cylinder(f,x) && cylinder(g,y))r["tangentKind"]="cylinderCylinder";
        else if((plane(f) && g.dimension==2 && y>0.) || (plane(g) && f.dimension==2 && x>0.)){
            r["tangentKind"]=cylinder(f,x) || cylinder(g,y)?"cylinderPlane":"spherePlane";r.remove("internal");
        }else return fail("相切请选择圆柱与平面、球面与平面或两个圆柱面。");
    }else if(k==PointOnLine && !line(g))return fail("请选择直边、圆柱轴或基准轴作为参考线。");
    else if((k==PointOnPlane || k==DistanceRange || k==LineOnPlane) && !plane(g))return fail("请选择参考平面。");
    else if(k==LineOnPlane && !line(f))return fail("移动线请选择直边或轴线。");
    else if(k==RigidGroup){
        if(g.slot<=0)return fail("刚性组合需要两个零件。");
        if(!unchanged || !r.contains("relativeTransform"))
            r["relativeTransform"]=matrixArray(world(ass,g).inverted()*world(ass,f));
    }else if(k==SlotMate){
        const auto& h=a[3];
        const double x=radius(ass,f),y=radius(ass,g),z=radius(ass,h);
        if(!line(f) || !line(g) || !line(h) || x<=0. || y<=0. || z<=0. || g.slot!=h.slot ||
           std::abs(y-z)>1.e-4 || V::crossProduct(g.axis,h.axis).length()>1.e-5)
            return fail("请选择销的圆边或柱面，再选同一直槽两端的等径圆弧或柱面。");
        if(x>y+1.e-5)return fail("销直径超过槽宽。");
        const auto d=h.point-g.point;
        if(d.length()<1.e-5 || std::abs(V::dotProduct(d,g.axis))>1.e-3)
            return fail("请选择同一侧的两个不同槽端。");
        r["referencePoint"]=pointArray((h.point+g.point)*.5f);
        r["referenceX"]=pointArray(d.normalized());r["min"]=-.5*d.length();r["max"]=.5*d.length();
    }else if(k==FrameAlign || (k==Coaxial && r["lockRotation"].toBool())){
        if(!unchanged || !r.contains("movingX") || !r.contains("referenceX")){
            const auto x=transverse(doc,f);
            V y=transverse(doc,g);
            if(k==Coaxial){
                const auto ma=world(ass,f),mb=world(ass,g);
                const auto q=QQuaternion::rotationTo(ma.mapVector(f.axis),mb.mapVector(r["flip"].toBool()?-g.axis:g.axis));
                y=mb.inverted().mapVector(q.rotatedVector(ma.mapVector(x))).normalized();
            }
            r["movingX"]=pointArray(x);r["referenceX"]=pointArray(y);
        }
    }
    return true;
}
}
