#pragma once

#include "NativeMotionDocument.h"
#include <QVector3D>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>
#include <limits>

// 只识别已保存的配合证据。纯几何找孔、装配求解、动态接触各自独立。
namespace MxMateJoints {
using Doc=MotionOcc::NativeMotionDocument;
using V=QVector3D;
enum Kind { Axis, Face, Distance, Parallel, Normal, Angle, Fixed, Point, Placement };
struct Relation {
    int id=0, moving=0, reference=0;
    int kind=Axis;
    QString name, error;
    bool flip=false, axial=false, datum=false, lockRotation=false;
    double offset=0.; // 沿参考方向的有符号距离，已由适配端处理翻向约定。
    V point, direction, target, axis;
    int index=0, dimension=-1;
};
struct Proposal {
    int action=-1, base=-1, source=0, index=0, dimension=-1;
    QString type, reason, label;
    QStringList sources;
    V origin, axis;
    QJsonObject reference;
    bool allowed() const { return !type.isEmpty(); }
    QString title() const {
        if(type=="Revolute")return "旋转副";
        if(type=="Cylindrical")return "圆柱副";
        if(type=="Spherical")return "球副";
        if(type=="Translational")return "移动副";
        return "不转换";
    }
};
using List=QVector<Proposal>;

// 显示名称与持久化标识分离。只有同名件追加字母，旧工程中自动写入的编号不再显示。
inline QString cleanLabel(QString name,const QString& fallback) {
    static const QRegularExpression marker(QStringLiteral(R"(\(?\s*#\s*\d+\s*\)?)"));
    name.replace(marker," ").remove('#');
    name=name.simplified();
    return name.isEmpty()?fallback:name;
}
inline QMap<int,QString> distinctLabels(QMap<int,QString> names) {
    QMap<QString,int> totals,seen;
    for(const auto& name:names)++totals[name];
    for(auto it=names.begin();it!=names.end();++it){
        if(totals.value(it.value())<2)continue;
        QString suffix;
        for(int n=++seen[it.value()];n>0;n=(n-1)/26)
            suffix.prepend(QChar(ushort('A'+(n-1)%26)));
        it.value()+=" "+suffix;
    }
    return names;
}
inline QMap<int,QString> objectLabels(const QJsonArray& rows,const QString& fallback,bool byOrder=false) {
    QMap<int,QString> names;
    for(int i=0;i<rows.size();++i){
        const auto row=rows.at(i).toObject();
        names.insert(byOrder?i+1:row["id"].toInt(),cleanLabel(row["name"].toString(),fallback));
    }
    return distinctLabels(names);
}

inline QString xyz(const V& v) {
    return QString("(%1, %2, %3)").arg(v.x(),0,'g',8).arg(v.y(),0,'g',8).arg(v.z(),0,'g',8);
}
inline bool finiteVector(const V& v) {return std::isfinite(v.lengthSquared());}
inline Proposal classify(const QVector<Relation>& group) {
    // CAD 刚体姿态以 mm 表示。既校核装配的最终残差，也检查端面是否真正限制轴向。
    constexpr double lengthTol=.001;
    constexpr double angleTol=2.e-5; // 单位向量弦长，约 0.001°。
    Proposal p;
    const auto reject=[&](const QString& msg){p.reason=msg;return p;};
    const Relation* axis=nullptr;
    const Relation* point=nullptr;
    const Relation* face=nullptr;
    for(const auto& r:group) {
        if(!r.error.isEmpty())return reject(r.error);
        if(!finiteVector(r.point) || !finiteVector(r.target) || !std::isfinite(r.offset))
            return reject("配合的原点或偏置无效，请重新指定。");
        const V delta=r.point-r.target;
        if(r.kind==Point) {
            if(delta.length()>lengthTol)return reject("两点尚未重合，请重新求解装配。");
            if(point)return reject("多处点重合，无法确定独立球心。");
            point=&r;
            continue;
        }
        const bool plane=r.kind==Face || r.kind==Distance;
        if(!plane && r.kind!=Axis)return reject("含角度、方向或刚性定位，无法唯一确定运动副。");
        if(!finiteVector(r.direction) || !finiteVector(r.axis) ||
           r.direction.lengthSquared()<1.e-12f || r.axis.lengthSquared()<1.e-12f)
            return reject("配合方向无效，请重新选择几何。");
        const auto u=r.axis.normalized();
        const V desired=(plane!=r.flip)?-u:u;
        if((r.direction.normalized()-desired).length()>angleTol)
            return reject("方向与已保存的配合不符，请检查反向设置。");
        const double z=V::dotProduct(delta,u);
        if(plane) {
            if(face)return reject("存在多处端面约束，请检查重复或刚性定位。");
            if(std::abs(z-(r.kind==Distance?r.offset:0.))>lengthTol)
                return reject("端面距离不符，请核对偏置、方向和装配位置。");
            face=&r;
        } else {
            if(axis)return reject("存在多条同轴约束，请核对轴线和重复定位。");
            if(V::crossProduct(delta,u).length()>lengthTol || (r.axial && std::abs(z-r.offset)>lengthTol))
                return reject("两轴未共线或轴向偏置不符，请重新求解装配。");
            axis=&r;
        }
    }
    if(point && (face || axis))return reject("点重合与其他定位组合，请核对实际允许的运动。");
    if(!point && !axis)return reject("单独端面配合不能确定转轴，请补选同轴配合。");
    const Relation& r=point?*point:*axis;
    p.source=r.moving;p.index=r.index;p.dimension=r.dimension;
    p.origin=r.point;
    p.axis=point?V(0,0,1):r.axis.normalized();
    if(point) {
        p.type="Spherical";
        p.reason="两点重合，保留绕球心的三个转动自由度。";
    } else if(r.lockRotation) {
        if(r.axial || face)return reject("旋转和轴向均已限定，不能建立移动副或旋转副。");
        p.type="Translational";
        p.reason="同轴并锁定旋转，保留沿轴滑动。";
    } else if(face) {
        const V n=face->axis.normalized();
        if(V::crossProduct(n,p.axis).length()>angleTol)
            return reject("配合面法向不平行于轴线，不能当作轴向端面定位。");
        // 选取移动件定位端面与公共轴的交点。反向配合不反转参考轴或重复叠加偏置。
        const V end=face->moving==r.moving?face->point:face->target;
        p.origin+=p.axis*V::dotProduct(end-p.origin,p.axis);
        p.type="Revolute";
        p.reason="同轴并由端面定位，仅保留绕轴转动。";
    } else if(r.axial) {
        p.type="Revolute";
        p.reason=QString("同轴并约束轴向偏置 %1 mm，仅保留绕轴转动。").arg(r.offset,0,'g',9);
    } else {
        p.type="Cylindrical";
        p.reason="仅同轴，保留绕轴转动和沿轴滑动。";
    }
    return p;
}

inline List recommendations(const Doc& doc,const QVector<Relation>& records) {
    const auto bodies=objectLabels(doc.collection("bodies"),"运动体");
    const auto parts=objectLabels(doc.root.value("geometryExchange").toObject()["parts"].toArray(),"零件",true);
    QMap<int,int> owner;
    QSet<int> fixedBodies,validBodies,locked;
    for(const auto& item:doc.collection("bodies")) {
        const auto b=item.toObject();
        const int id=b["id"].toInt(-1);
        if(id<0 || !b["enabled"].toBool(true))continue;
        validBodies.insert(id);
        if(b["isFixed"].toBool())fixedBodies.insert(id);
    }
    for(auto it=doc.bodyPartBindings.cbegin();it!=doc.bodyPartBindings.cend();++it) {
        for(int part:it.value()) {
            if(part<=0)continue;
            if(owner.contains(part) && owner[part]!=it.key())owner[part]=-2;
            else owner[part]=it.key();
        }
    }
    using Key=QPair<int,int>;
    const auto key=[](int a,int b)->Key{return {std::min(a,b),std::max(a,b)};};
    QMap<Key,QString> paired;
    for(const auto& value:doc.collection("joints")) {
        const auto j=value.toObject();
        const int a=j["actionBodyId"].toInt(-1),b=j["baseBodyId"].toInt(-1);
        paired[key(a,b)]=QString("已有「%1」，无需重复创建。").arg(cleanLabel(j["name"].toString(),"运动副"));
        if(j.value("enabled").toBool(true) && j["jointType"]=="Fixed" && (a<0 || b<0))
            fixedBodies.insert(std::max(a,b));
    }
    QMap<Key,QVector<Relation>> groups;
    List out;
    for(const auto& r:records) {
        if(r.kind==Placement)continue;
        const int a=owner.value(r.moving,-1),b=owner.value(r.reference,-1);
        if(r.kind==Fixed && a>=0)locked.insert(a);
        QString issue;
        if(r.kind==Fixed)issue="装配固定只确定初始位置。如需机架，请在运动体属性中设为固定。";
        else if(r.datum)issue="独立基准未指定第二个运动体，请手动选择基体。";
        else if(a==-2 || b==-2)issue="同一实例绑定了多个运动体，请检查绑定。";
        else if(!validBodies.contains(a) || !validBodies.contains(b))
            issue="请先为两端零件分别建立并启用运动体，检查零件绑定。";
        else if(a==b)issue="两个零件已属于同一刚体，无需建副。";
        if(!issue.isEmpty()) {
            Proposal p;
            p.label=parts.value(r.moving,bodies.value(a,"移动件"));
            if(r.reference>0)p.label+=" / "+parts.value(r.reference,bodies.value(b,"参考件"));
            p.reason=issue;p.sources<<r.name;
            out.push_back(p);
        } else groups[key(a,b)].push_back(r);
    }
    for(auto it=groups.cbegin();it!=groups.cend();++it) {
        const auto& group=it.value();
        auto p=classify(group);
        const auto pair=it.key();
        p.action=owner.value(p.source,owner.value(group.first().moving));
        p.base=pair.first==p.action?pair.second:pair.first;
        if(fixedBodies.contains(p.action))std::swap(p.action,p.base);
        for(const auto& r:group)p.sources<<r.name;
        p.label=bodies.value(p.action)+" / "+bodies.value(p.base);
        QString issue=paired.value(pair);
        if(issue.isEmpty() && fixedBodies.contains(p.action) && fixedBodies.contains(p.base))
            issue="两个运动体均已固定，不能建立相对运动。";
        if(!issue.isEmpty()){p.type.clear();p.reason=issue;}
        if(p.allowed() && ((locked.contains(p.action)&&!fixedBodies.contains(p.action)) ||
                           (locked.contains(p.base)&&!fixedBodies.contains(p.base))))
            p.reason+=" 装配固定不等于运动体固定，请核对机架。";
        out.push_back(p);
    }
    return out;
}
inline QJsonObject vectorJson(V v) {return {{"x",v.x()},{"y",v.y()},{"z",v.z()}};}
// 整批写入副本，失败不写回。包括已停用运动副在内，正反体序均视作同一对。
inline bool appendSelected(Doc& doc,const List& proposals,const QVector<int>& selected,QString& error) {
    if(selected.isEmpty()){error="请先勾选要创建的运动副。";return false;}
    auto data=doc.root.value("motionData").toObject();
    auto joints=data.value("joints").toArray();
    int id=-1;
    for(const auto& value:joints)id=std::max(id,value.toObject()["id"].toInt());
    for(int i:selected) {
        if(i<0 || i>=proposals.size() || !proposals.at(i).allowed()) {error="配合推荐已失效。";return false;}
        const auto& p=proposals.at(i);
        if(id==std::numeric_limits<int>::max()){error="运动副数量已达上限。";return false;}
        for(const auto& value:joints) {
            const auto j=value.toObject();
            const int a=j["actionBodyId"].toInt(-1),b=j["baseBodyId"].toInt(-1);
            if((p.action==a && p.base==b)||(p.base==a && p.action==b)){
                error="所选运动体之间已有运动副，请重新检查。";return false;
            }
        }
        ++id;
        QJsonObject j{{"id",id},{"name",p.title()+" · "+p.label},
                      {"enabled",true},{"jointType",p.type},{"actionBodyId",p.action},{"baseBodyId",p.base},
                      {"origin",vectorJson(p.origin)},{"axis",vectorJson(p.axis)}};
        if(!p.reference.isEmpty())j["cadReferences"]=QJsonObject{{"origin",p.reference}};
        joints.append(j);
    }
    data["joints"]=joints;doc.root["motionData"]=data;
    error.clear();return true;
}
} // namespace MxMateJoints
