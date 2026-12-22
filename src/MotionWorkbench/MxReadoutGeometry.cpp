#include "MxReadoutGeometry.h"
#include "MotionCore/Engine/NativeActuatorAxis.h"
#include <algorithm>
#include <cmath>

namespace MxMotionUi {
namespace {
using V=MotionOcc::Vector3d;
using Q=MotionOcc::Quaterniond;
V plus(V a,V b){return {a[0]+b[0],a[1]+b[1],a[2]+b[2]};}
V scaled(V v,double scale){return {v[0]*scale,v[1]*scale,v[2]*scale};}
V cross(V a,V b){return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};}
V rotated(V v,Q r) {
    const V q{r[1],r[2],r[3]};
    const auto t=scaled(cross(q,v),2.);
    return plus(v,plus(scaled(t,r[0]),cross(q,t)));
}
V rotateEuler(V p,const V& degrees) {
    // 归档中的 RotationJ 按 Z、X、Y 顺序旋转，角度数组为 X、Y、Z。
    for(int k:{2,0,1}) {
        double half=degrees[k]*.0087266462599716478846;
        Q q{std::cos(half),0.,0.,0.};q[k+1]=std::sin(half);
        p=rotated(p,q);
    }
    return p;
}
double length(V a){return std::hypot(a[0],a[1],a[2]);}
bool finite3(V v){return std::all_of(v.begin(),v.end(),[](double x){return std::isfinite(x);});}
V pointOf(const QJsonValue& source) {
    if(source.isArray()) {
        const auto a=source.toArray();
        return {a[0].toDouble(),a[1].toDouble(),a[2].toDouble()};
    }
    const auto p=source.toObject();
    return {p["x"].toDouble(),p["y"].toDouble(),p["z"].toDouble()};
}
QVector3D displayPoint(V p){return {float(p[0]),float(p[1]),float(p[2])};}
}

void ReadoutGeometry::project(MxRender::MeasurementLabel& label,double mmPerN) const {
    if(!anchored || !finite3(a))return;
    label.anchored=true; label.a=displayPoint(a);
    if(ruler && finite3(b)) {label.b=displayPoint(b);label.span=true;}
    if(force && finite3(globalForceN)) {
        label.forceN=displayPoint(globalForceN);
        const double magnitude=length(globalForceN);
        if(!(magnitude>1.e-12))return;
        label.directionOnly=!(mmPerN>0.);
        const auto end=plus(a,scaled(globalForceN,label.directionOnly?100./magnitude:mmPerN));
        if(finite3(end)) {label.force=true;label.b=displayPoint(end);}
    }
}

ReadoutGeometryIndex::ReadoutGeometryIndex(const MotionOcc::NativeMotionDocument* document,
                                           const std::vector<MotionOcc::ResultChannel>& channels)
    :m_document(document) {
    for(const auto& c:channels)m_channels[c.sourceType][c.sourceId][c.variable]=&c;
}

ReadoutGeometry ReadoutGeometryIndex::resolve(const std::vector<MotionOcc::BodyState>& poses,int frame,
                                             const MotionOcc::ResultChannel& channel,int component) const {
    ReadoutGeometry g;
    auto get=[&](const MotionOcc::ResultChannel* c,int count)->const double* {
        if(!c || c->components!=count || frame<0 || c->values.size()<(size_t(frame)+1)*count)return nullptr;
        auto p=c->values.data()+size_t(frame)*count;
        return std::all_of(p,p+count,[](double x){return std::isfinite(x);})?p:nullptr;
    };
    QString kind=channel.sourceType,variable=channel.variable;
    int id=channel.sourceId;
    const bool sensor=kind=="sensors";
    const auto sensorRow=m_document && sensor?m_document->entity("sensors",id):QJsonObject{};
    const QString sensorType=sensorRow["sensorType"].toString();
    auto record=[&](const QString& key,int count=3) {
        return get(m_channels.value(kind).value(id).value(key,nullptr),count);
    };
    auto vector=[&](const QString& key,V& p) {
        if(const auto v=record(key)) {p={v[0],v[1],v[2]};return true;}
        return false;
    };
    auto body=[&](int index,V local,V& world,bool direction=false) {
        if(index<0){world=local;return true;}
        for(const auto& b:poses) if(b.bodyId==index) {
            auto v=rotated(local,b.rotation);
            world=direction?v:plus(b.positionMm,v);
            return finite3(world);
        }
        return false;
    };
    auto position=[&](const QJsonValue& source,V& p) {
        const auto point=source.toObject();
        return !point.isEmpty() && body(point.value("bodyId").toInt(-1),pointOf(point["localPos"]),p);
    };
    const auto* scalar=get(&channel,1);
    auto selected=[&](V& out) {
        const double* v=get(&channel,3);
        if(!v || component>2)return false;
        V p{v[0],v[1],v[2]};
        if(component>=0) {p={};p[component]=v[component];}
        if(sensorRow["coordSystem"]=="BodyFixed" && !variable.startsWith("JointReaction"))
            return body(sensorRow.value("referenceBodyId").toInt(-1),p,out,true);
        out=p;
        return true;
    };
    if(sensor) {
        if(variable=="RulerPointA" || variable=="RulerPointB") {
            g.anchored=vector(variable,g.a);return g;
        }
        if(vector("RulerPointA",g.a) && vector("RulerPointB",g.b)) {
            g.anchored=g.ruler=true;return g;
        }
        if(!m_document)return g;
        variable=sensorRow["variable"].toString();
        if(sensorType=="Distance") {
            g.anchored=position(sensorRow["pointA"],g.a);
            if(variable=="DeltaPosition") {
                V delta;
                if(g.anchored && selected(delta)){g.b=plus(g.a,delta);g.ruler=true;}
            } else if(variable=="Distance" || variable.isEmpty())
                g.ruler=g.anchored && position(sensorRow["pointB"],g.b);
            return g;
        }
        if(sensorType.startsWith("Body")) {
            g.anchored=body(sensorRow.value("targetBodyId").toInt(-1),pointOf(sensorRow["referencePoint"]),g.a);return g;
        }
        if(sensorType=="Angle") {
            g.anchored=body(sensorRow.value("bodyAId").toInt(-1),{},g.a);return g;
        }
        if(sensorType=="JointReaction") {kind="joints";id=sensorRow.value("targetJointId").toInt(-1);}
        else if(sensorType=="DriveActuation") {kind="drives";id=sensorRow.value("targetDriveId").toInt(-1);}
        else if(sensorType=="Output") {
            kind=sensorRow["sourceType"].toString();id=sensorRow.value("sourceId").toInt(-1);
            variable=sensorRow.value("variable").toString(variable);
        }
        else return g;
    }
    if(id<0)return g;
    if(kind=="tires") {
        // 接地坐标系随道面和轮轴一起转动。离地时不把空接地点标在世界原点。
        auto xyz=[&](const QString& prefix,V& value) {
            for(int k=0;k<3;++k){
                auto f=record(prefix+QString("XYZ").at(k),1);
                if(!f)return false;
                value[k]=*f;
            }
            return true;
        };
        const auto contact=record("Contact",1);
        if(!contact || *contact<.5 || !xyz("Point",g.a))return g;
        g.anchored=true;
        if(!scalar || channel.unit!="N")return g;
        V axis;
        if(variable=="Fx" || variable=="Fy" || variable=="Fz") {
            if(!xyz(variable=="Fx"?"Forward":variable=="Fy"?"Lateral":"Normal",axis))return g;
            g.globalForceN=scaled(axis,*scalar);g.force=true;
        } else if(variable=="Friction") {
            V x,y;
            const auto fx=record("Fx",1),fy=record("Fy",1);
            if(!fx || !fy || !xyz("Forward",x) || !xyz("Lateral",y))return g;
            g.globalForceN=plus(scaled(x,*fx),scaled(y,*fy));g.force=true;
        } else if(variable=="WorldFx" || variable=="WorldFy" || variable=="WorldFz") {
            g.globalForceN[variable=="WorldFx"?0:variable=="WorldFy"?1:2]=*scalar;g.force=true;
        }
        return g;
    }
    if(kind=="bodies") {g.anchored=body(id,{},g.a);return g;}
    const auto row=m_document?m_document->entity(kind,id):QJsonObject{};
    if(kind=="hydraulicCylinders" || kind=="ehaActuators" || kind=="emaActuators") {
        if(!scalar || row["mountMode"]!="Joint" || !m_document)return g;
        kind="joints";id=row.value("targetJointId").toInt(-1);
        const auto joint=m_document->entity(kind,id);
        if(joint.isEmpty() || !vector("Position",g.a))return g;
        g.anchored=true;
        V axis;
        if(!body(joint.value("baseBodyId").toInt(-1),pointOf(joint["axis"]),axis,true) || length(axis)<1.e-12)return g;
        axis=scaled(axis,1./length(axis));
        if(variable=="AxisDisplacement" || variable=="StrokeChange") {
            const auto dx=*scalar*(variable=="StrokeChange"?MotionOcc::actuatorExtensionSign(row):1.);
            g.b=g.a;g.a=plus(g.b,scaled(axis,-dx));g.ruler=true;
        } else if(variable=="AxisForce") {g.globalForceN=scaled(axis,*scalar);g.force=true;}
        return g;
    }
    if((kind=="drives" || kind=="bodyDrives") && channel.components==3 &&
       !variable.endsWith("Force") && !variable.endsWith("Torque")) {
        g.anchored=vector("Position",g.a);
        return g;
    }
    if(kind=="drives" && row.contains("targetJointId")) {kind="joints";id=row["targetJointId"].toInt(-1);}
    if(kind=="joints" || kind=="couplings") {
        const bool local=variable.startsWith("JointReaction");
        const bool onJ=variable=="ReactionForce" || variable=="ReactionTorque" || variable.endsWith("J");
        g.anchored=vector(onJ?"PositionJ":"Position",g.a);
        if(variable.endsWith("Torque") && sensorRow["useMomentPoint"].toBool())
            g.anchored=position(sensorRow["momentPoint"],g.a);
        if(!g.anchored || !variable.endsWith("Force") || !selected(g.globalForceN))return g;
        if(local) {
            V degrees;
            if(auto q=record("OrientationJ",4))g.globalForceN=rotated(g.globalForceN,{q[0],q[1],q[2],q[3]});
            else if(vector("RotationJ",degrees))g.globalForceN=rotateEuler(g.globalForceN,degrees);
            else return g;
        }
        g.force=true;return g;
    }
    const bool aero=kind=="vectorForces" && (row["loadType"]=="Aerodynamic" || record("AirX",1));
    if(aero && (variable=="Mx" || variable=="My" || variable=="Mz" || variable=="MomentCM")) {
        if(!row.isEmpty()) g.anchored=body(row.value("bodyId").toInt(-1),{},g.a);
        return g;
    }
    const bool pair=kind=="scalarForces" || kind=="scalarTorques";
    const bool jSide=variable.endsWith("J") || ((variable=="Magnitude" || variable=="SignedForce") &&
                     (kind=="threePointForces" || (pair && row["actionOnly"].toBool())));
    const QString side=jSide?"J":"I";
    g.anchored=vector("Point"+side,g.a) || vector("Position",g.a);
    if(!g.anchored || channel.unit!="N")return g;
    if(channel.components==3) {g.force=selected(g.globalForceN);return g;}
    if(!scalar)return g;
    if(aero && (variable=="Lift" || variable=="Drag")) {
        auto x=record("AirX",1),y=record("AirY",1),z=record("AirZ",1),drag=record("Drag",1);
        V total;
        if(!x || !y || !z || !drag || !vector("ForceI",total))return g;
        const V wind{*x,*y,*z};
        const auto speed=length(wind);
        if(speed<1.e-12 && std::abs(*drag)>1.e-12)return g;
        const auto d=speed>1.e-12?scaled(wind,*drag/speed):V{};
        g.globalForceN=variable=="Drag"?d:plus(total,scaled(d,-1.));g.force=true;
    } else if(aero && (variable=="Fx" || variable=="Fy" || variable=="Fz")) {
        g.globalForceN[variable=="Fx"?0:variable=="Fy"?1:2]=*scalar;g.force=true;
    } else if(variable=="SignedForce" || variable=="Magnitude")
        g.force=vector("Force"+side,g.globalForceN);
    return g;
}
}
