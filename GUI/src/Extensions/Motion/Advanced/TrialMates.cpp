#pragma execution_character_set("utf-8")
#include "TrialMates.h"
#include "MxAssemblyKinematics.h"
#include <QQuaternion>
#include <QSet>
#include <algorithm>
#include <cmath>
#include <functional>

namespace MxGeo {
QJsonArray pointArray(const QVector3D& v) {return {v.x(),v.y(),v.z()};}
QVector3D readPoint(const QJsonValue& value,const QVector3D& fallback) {
    const auto a=value.toArray();
    return a.size()==3 ? QVector3D(float(a[0].toDouble()),float(a[1].toDouble()),float(a[2].toDouble())) : fallback;
}
QJsonArray matrixArray(const QMatrix4x4& m) {
    QJsonArray v;
    for(int r=0;r<4;++r) for(int c=0;c<4;++c) v.append(m(r,c));
    return v;
}
QMatrix4x4 readMatrix(const QJsonValue& x) {
    const auto a=x.toArray();
    QMatrix4x4 m;
    if(a.size()==16) for(int r=0;r<4;++r) for(int c=0;c<4;++c) m(r,c)=float(a.at(4*r+c).toDouble());
    return m;
}
QMatrix4x4 sourcePose(const MotionOcc::NativeMotionDocument& doc,int node) {
    return readMatrix(doc.root["geometryExchange"].toObject()["parts"].toArray().at(node-1).toObject()["sourcePose"]);
}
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

// 套管分别按两端锚点定位，仅平移和旋转，保留刚性零件的实际长度。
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

using V=QVector3D;
using Mat=QMatrix4x4;
const V zAxis(0,0,1);
const double pi=3.141592653589793;
struct Mate {
    QString name;
    int node=0,base=0,type=0;
    bool flip=false,axial=false,pointMatch=false;
    double value=0.;
    V pivot,axis,anchor,direction;
    Mat fixed;
    size_t relation=0;
    bool coupled=false;
};
double angle(V a,V b) {
    return std::atan2(double(V::crossProduct(a,b).length()),double(V::dotProduct(a,b)))*180./pi;
}
Mat rotationAt(V origin,const QQuaternion& q) {
    Mat m;
    m.translate(origin);m.rotate(q);m.translate(-origin);
    return m;
}
bool rigid(const Mat& m) {
    for(int r=0;r<4;++r) for(int c=0;c<4;++c) if(!std::isfinite(m(r,c))) return false;
    if(std::abs(m.determinant()-1.f)>2e-4f || !m.isAffine()) return false;
    for(int c=0;c<3;++c) if(std::abs(m.column(c).lengthSquared()-1.f)>2e-4f) return false;
    return true;
}
// 同一运动件可同时有同轴和端面配合。按几何约束逐项投影，最后独立验算所有残差。
double project(const Mate& m,Mat& current,bool apply) {
    if(m.type==Fixed || m.type==Translation) {
        auto target=m.fixed;
        if(m.type==Translation) target.translate(m.direction*float(m.value));
        if(apply) current=target;
        double maxError=0.;
        for(int i=0;i<4;++i) maxError=std::max(maxError,double((target.column(i)-current.column(i)).length()));
        return maxError;
    }
    const V p=current.map(m.pivot);
    // 两个顶点或球心重合只消除相对位移，绝不能自动翻转零件的朝向。
    if(m.pointMatch) {
        const auto shift=m.anchor-p;
        if(apply && !shift.isNull()) {Mat move;move.translate(shift);current=move*current;}
        return shift.length();
    }
    const V u=current.mapVector(m.axis).normalized();
    const V b=m.direction;
    const bool plane=m.type==Coincident || m.type==Gap;
    const bool angular=m.type==Angle || m.type==Normal;
    const double deg=m.type==Normal?90.:(m.flip?180.-m.value:m.value);
    const V desired=(plane!=m.flip)?-b:b;
    const double diff=angular?deg-angle(b,u):angle(u,desired);
    if(apply && std::abs(diff)>1.e-5) {
        auto axis=V::crossProduct(angular?b:u,angular?u:desired);
        if(axis.lengthSquared()<1.e-14f)
            axis=V::crossProduct(u,std::abs(u.z())<.85f?zAxis:V(1,0,0));
        current=rotationAt(p,QQuaternion::fromAxisAndAngle(axis.normalized(),float(diff)))*current;
    }
    const auto d=p-m.anchor;
    const auto along=V::dotProduct(d,b);
    V correction;
    if(m.type==Coaxial) correction=b*(m.axial?float(m.value):along)-d;
    if(plane) correction=b*((m.type==Gap?float(m.value):0.f)-along);
    if(apply && !correction.isNull()) {
        Mat move; move.translate(correction); current=move*current;
    }
    return std::max(std::abs(diff),double(correction.length()));
}
}

static bool resolve(const MotionOcc::NativeMotionDocument& doc,int count,Poses& poses,QString& issue,
                    const Poses& driven,bool drag,int selected=0,QString* analysis=nullptr,int firstAdded=0) {
    issue.clear();
    Poses result,placements;
    const auto gx=doc.root["geometryExchange"].toObject();
    const auto rules=gx["jointPlacements"].toArray();
    if(!rules.isEmpty()){
        if(gx["instanceOrder"]!="step" || gx["parts"].toArray().size()!=count){
            issue="可调装配的实例数量或顺序与原几何不符。";return false;
        }
        for(auto item:rules){
            const auto rule=item.toObject();
            Mat target;
            if(!displacement(rule,doc,target,issue))return false;
            if(rule["partIds"].toArray().isEmpty()){issue="可调装配缺少零件。";return false;}
            for(auto value:rule["partIds"].toArray()){
                const int id=value.toInt(-1);
                if(id<1 || id>count || placements.contains(id)){
                    issue="可调装配中的零件已删除或存在重复定位。";return false;
                }
                placements.insert(id,target);
            }
        }
    }
    // 自由装配位姿只记录相对初始 STEP 的刚体变换。配合解算以该位姿为初值，
    // 受限方向由配合决定，保留未约束的转角和位移。
    Poses initial;
    for (const auto& item : doc.root["assemblyPositions"].toArray()) {
        const auto row=item.toObject();
        const int id=row.value("instance").toInt(-1);
        const auto matrix=row.value("transform").toArray();
        if (id<=0 || id>count || initial.contains(id) || placements.contains(id)) {
            issue="装配实例已删除、重复或受铰点位置控制。";return false;
        }
        if (matrix.size()!=16 || !std::all_of(matrix.begin(),matrix.end(),[](const QJsonValue& v){return v.isDouble();}) ||
            !rigid(readMatrix(matrix))) {
            issue="零件的装配位姿无效，需要刚体变换。";return false;
        }
        initial.insert(id,readMatrix(matrix));
    }
    // 外部试拖也可以只给出目标矩阵，不能依赖调用方预先改写工程中的自由位姿。
    for(auto it=driven.cbegin();it!=driven.cend();++it) {
        if(it.key()<=0 || it.key()>count || !rigid(it.value())){
            issue="选定零件或目标位姿无效。";return false;
        }
        initial.insert(it.key(),it.value());
    }
    QMap<int,QVector<QJsonObject>> byNode;
    QMap<int,QJsonObject> datums;
    QSet<int> seen;
    for(const auto& item:doc.root["assemblyDatums"].toArray()) {
        const auto d=item.toObject();
        const int id=d["id"].toInt();
        if(id<=0 || datums.contains(id)) {issue="装配基准无效或重复。";return false;}
        datums[id]=d;
    }
    for(const auto& item:doc.root["assemblyOffsets"].toArray()) {
        auto v=item.toObject();
        const auto id=v["id"].toInt(-1);
        const auto moving=v["moving"].toInt(-1);
        if(v["suppressed"].toBool()) continue;
        if(id<=0 || seen.contains(id)) {issue="装配配合无效或重复。";return false;}
        seen.insert(id);
        if(moving<1 || moving>count) {
            issue=QString("配合「%1」引用的移动零件已删除。").arg(v["name"].toString());
            return false;
        }
        byNode[moving].push_back(v);
    }
    for(auto it=placements.cbegin();it!=placements.cend();++it)
        if(!byNode.contains(it.key()))result.insert(it.key(),it.value());
    for(auto it=initial.cbegin();it!=initial.cend();++it)
        if(!byNode.contains(it.key()))result.insert(it.key(),it.value());
    namespace AK=AssemblyKinematics;
    AssemblyKinematics::Network net;
    std::map<size_t,int> added;
    QMap<int,QVector<Mate>> groups;
    for (auto it=placements.cbegin();it!=placements.cend();++it) {
        net.fixed.insert(it.key()); net.poses[it.key()]=it.value();
    }
    for (auto it=initial.cbegin();it!=initial.cend();++it) net.poses[it.key()]=it.value();
    for (auto it=byNode.cbegin();it!=byNode.cend();++it) {
        const int pid=it.key();
        net.poses.emplace(pid,Mat());
        for(const auto& v:it.value()) {
            Mate m;
            m.node=pid;
            m.name=v["name"].toString(QStringLiteral("装配配合"));
            const auto fail=[&](const QString& why){issue="配合「"+m.name+"」"+why;return false;};
            m.type=v["type"].toInt(Translation);
            m.base=v["reference"].toInt();
            m.flip=v["flip"].toBool();
            m.axial=v["axial"].toBool();
            m.pointMatch=m.type==Coincident && v["pointMatch"].toBool();
            m.value=v["value"].toDouble();
            m.coupled=m.type>=Width || (m.type==Coaxial && v["lockRotation"].toBool());
            if(m.type<Coaxial || m.type>EqualSpacing || m.type==8 || !std::isfinite(m.value) ||
               (m.type==Angle && (m.value<0 || m.value>180))) return fail("的类型或数值无效。角度应在 0° 至 180°。");
            m.fixed=readMatrix(v["fixedPose"]);
            if(!rigid(m.fixed)) return fail("的固定位置无效。");
            const int datum=v["datum"].toInt();
            if(m.type==Translation) {
                m.direction=readPoint(v["referenceAxis"],zAxis).normalized();
                m.value-=v["originalValue"].toDouble();
                if(m.direction.isNull()) return fail("未指定偏置方向。");
            } else if(m.type!=Fixed) {
                const bool step=v["stepCoordinates"].toBool();
                const Mat local=step?Mat():sourcePose(doc,pid);
                if(!rigid(local))return fail("的实例初始位置无效。");
                m.pivot=local.map(readPoint(v["movingPoint"]));
                m.axis=local.mapVector(readPoint(v["movingAxis"],zAxis)).normalized();
                if(datum>0) {
                    m.base=0;
                    if(!datums.contains(datum))return fail("的参考基准已删除。");
                    const auto d=datums[datum];
                    m.anchor=readPoint(d["origin"]);
                    m.direction=readPoint(d["z"],zAxis).normalized();
                } else {
                    if(m.base<=0 || m.base>count || m.base==pid) return fail("的参考实例已删除或与移动实例重复。");
                    const Mat ref=step?Mat():sourcePose(doc,m.base);
                    if(!rigid(ref))return fail("的参考位置无效。");
                    m.anchor=ref.map(readPoint(v["referencePoint"]));
                    m.direction=ref.mapVector(readPoint(v["referenceAxis"],zAxis)).normalized();
                }
                if(!m.coupled && (m.axis.isNull() || m.direction.isNull()))return fail("的轴向不能为零。");
            }
            m.relation=net.relations.size();
            groups[pid].push_back(m);
            if (m.type==Fixed || m.type==Translation) {
                auto target=m.fixed;
                if (m.type==Translation) target.translate(m.direction*float(m.value));
                if (net.fixed.count(pid) && project(m,net.poses.at(pid),false)>=1.e-4)
                    return fail("与已有固定或铰点定位冲突。");
                net.fixed.insert(pid);
                net.poses[pid]=target;
                continue;
            }
            if (m.base) net.poses.emplace(m.base,Mat());
            AK::Relation r;
            r.name=m.name; r.a=pid; r.b=m.base;
            r.p=AK::vec(m.pivot); r.q=AK::vec(m.anchor);
            r.u=AK::vec(m.axis); r.v=AK::vec(m.direction);
            r.opposite=m.flip;
            if (m.coupled) {
                auto row=v;
                const int thirdDatum=v["thirdDatum"].toInt();
                if(m.type==Symmetry || m.type==EqualSpacing) {
                    if(thirdDatum>0) {
                        if(!datums.contains(thirdDatum))return fail("的第三参考基准已删除。");
                        row["third"]=0;
                        row["thirdPoint"]=datums[thirdDatum]["origin"];
                        row["thirdAxis"]=datums[thirdDatum]["z"];
                    } else if(v["third"].toInt()<=0 || v["third"].toInt()>count)
                        return fail("的第三参考零件已删除。");
                }
                r.value=m.value;r.axial=m.axial;
                if(!AK::configureAdvanced(r,row,issue))return false;
                if(r.c)net.poses.emplace(r.c,Mat());
            } else if (m.pointMatch) r.kind=AK::Kind::Point;
            else if (m.type==Coaxial) { r.kind=AK::Kind::Axis; r.axial=m.axial; r.value=m.value; }
            else if (m.type==Coincident || m.type==Gap) {
                r.kind=AK::Kind::Face; r.opposite=!m.flip; r.value=m.type==Gap?m.value:0.;
            } else if (m.type==Parallel) r.kind=AK::Kind::Parallel;
            else {
                r.kind=AK::Kind::Angle;
                r.value=m.type==Normal ? 90. : (m.flip ? 180.-m.value : m.value);
            }
            if(firstAdded>0 && v["id"].toInt()>=firstAdded)added[net.relations.size()]=v["id"].toInt();
            net.relations.push_back(r);
        }
    }
    if (!net.valid(issue)) return false;
    QSet<int> visiting;
    std::function<bool(int)> solve=[&](int pid) {
        if(result.contains(pid) || !groups.contains(pid)) return true;
        if(visiting.contains(pid)) return false; // 交给闭环联立求解
        visiting.insert(pid);
        auto group=groups.value(pid);
        // 对同一移动件上的多点、多面配合，先按装配树解出各参考件，再联立本件。
        // 若存在闭环或参考件必须一同调整，保留完整网络作为后备。
        if(std::any_of(group.cbegin(),group.cend(),[](const Mate& m){return m.coupled;})){
            AK::Island local;
            AK::Poses seeds{{pid,net.poses.at(pid)}};
            AK::Ids roots=net.fixed;
            for(const auto& m:group) {
                if(m.type==Fixed || m.type==Translation)continue;
                const auto& edge=net.relations.at(m.relation);
                local.edges.push_back(&edge);
                for(int ref:{edge.b,edge.c})if(ref && ref!=pid) {
                    if(!solve(ref))return false;
                    roots.insert(ref);
                    seeds.emplace(ref,result.value(ref));
                }
            }
            local.prepare(seeds,roots,{});
            if(!local.converge())return false;
            const Mat x=local.states.at(pid).matrix();
            if(!rigid(x))return false;
            local.states.at(pid)=AK::Frame(x);
            if(local.evaluate(local.states,nullptr,nullptr,nullptr,1.e-4,false,false,true)!=0.)return false;
            result[pid]=x;
            visiting.remove(pid);
            return true;
        }
        for (auto& m:group) {
            if (m.type==Fixed || m.type==Translation || !m.base) continue;
            if (!solve(m.base)) return false;
            const auto ref=result.value(m.base);
            m.anchor=ref.map(m.anchor);
            m.direction=ref.mapVector(m.direction).normalized();
        }
        Mat x=placements.value(pid,initial.value(pid));
        if(placements.contains(pid)) {
            for(const auto& m:group)if(project(m,x,false)>=1.e-4){
                issue=QString("配合「%1」与零件的铰点定位冲突。").arg(m.name);return false;
            }
        }
        for(int iteration=0;iteration<32;++iteration) {
            for(const auto& m:group) project(m,x,true);
            if(!rigid(x)) {issue="零件的配合位置无效。";return false;}
            double error=0.;
            for(const auto& m:group) error=std::max(error,project(m,x,false));
            if(error<1.e-4) {
                result[pid]=x;
                visiting.remove(pid);
                return true;
            }
        }
        QStringList names;
        for(const auto& m:group) names<<m.name;
        issue=QString("零件的配合冲突或未收敛（%1）。请检查偏置、方向及固定条件。").arg(names.join("、"));
        return false;
    };
    // 保留普通树状装配的投影结果。闭环或涉及多个可移动件时以装配初值联立求解。
    bool quick=true;
    for(auto i=byNode.cbegin();i!=byNode.cend();++i) if(!solve(i.key())) {quick=false;break;}
    AK::Ids targets;
    for (auto it=driven.cbegin();it!=driven.cend();++it) {
        targets.insert(it.key());
        if (net.fixed.count(it.key())) {issue="所选零件已固定或由铰点定位。";return false;}
        const auto computed=result.value(it.key());
        for(int c=0;c<4;++c)
            if((computed.column(c)-it.value().column(c)).length()>1.e-4f) quick=false;
    }
    if (!quick) {
        if (!net.solve(targets,drag,issue)) return false;
        result.clear();
        for (const auto& pose:net.poses) result[pose.first]=pose.second;
    }
    if(firstAdded>0){
        for(auto& pose:net.poses)pose.second=result.value(pose.first);
        for(auto& group:net.partition(net.fixed,{})){
            const auto order=[&](const AK::Relation* relation){
                const auto at=added.find(size_t(relation-net.relations.data()));
                return at==added.end()?0:at->second;
            };
            if(std::none_of(group.edges.begin(),group.edges.end(),order))continue;
            if(!group.supported()){issue="关联零件过多，请在子装配中分组检查。";return false;}
            // 用同一组位姿、长度尺度和列索引按提交顺序增量正交化。轴与端面允许共享角度约束。
            std::stable_sort(group.edges.begin(),group.edges.end(),[&](auto a,auto b){return order(a)<order(b);});
            AK::Dense jac;
            group.evaluate(group.states,nullptr,&jac,nullptr,1.e-7,true);
            if(!jac.allFinite()){issue="配合几何无效，无法检查自由度。";return false;}
            std::vector<AK::Column> basis;
            int start=0;
            for(const auto* edge:group.edges){
                const int n=AK::residual(*edge,group.states.at(edge->a),group.states.at(edge->b),group.scale).n;
                const auto before=basis.size();
                for(int i=0;i<n;++i){
                    AK::Column row=jac.row(start++).transpose();
                    for(int pass=0;pass<2;++pass)
                        for(const auto& q:basis)row-=q.dot(row)*q;
                    if(row.norm()>2.e-6)basis.emplace_back(row.normalized());
                }
                if(order(edge) && basis.size()==before){
                    issue="「"+edge->name+"」与现有定位重复，请取消勾选。";
                    return false;
                }
            }
        }
    }
    if (analysis) {
        for (auto& pose:net.poses) pose.second=result.value(pose.first);
        *analysis=net.freedom(selected);
    }
    poses=result;
    return true;
}

bool solveMates(const MotionOcc::NativeMotionDocument& doc,int count,Poses& poses,QString& issue) {
    return resolve(doc,count,poses,issue,{},false);
}
bool checkMateIndependence(const MotionOcc::NativeMotionDocument& doc,int count,int firstId,QString& issue){
    Poses poses;
    return resolve(doc,count,poses,issue,{},false,0,nullptr,firstId);
}
bool solveDrivenMates(const MotionOcc::NativeMotionDocument& doc,int count,const Poses& driven,
                      bool constrainedDrag,Poses& poses,QString& issue) {
    return resolve(doc,count,poses,issue,driven,constrainedDrag);
}
QString assemblyFreedom(const MotionOcc::NativeMotionDocument& doc,int count,int node) {
    if (node<1 || node>count) return QStringLiteral("请先选择零件。");
    Poses solved;
    QString info,issue;
    return resolve(doc,count,solved,issue,{},false,node,&info)?info:issue;
}
}
