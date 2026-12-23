#include "MotionMapping_p.h"

namespace MxMotionExt::Migration {
QString driveDerivative(const Entry& entry)
{
    const auto order=field(entry,"TIME_DERIVATIVE",entry.flags.contains("ACCELERATION")?"ACCELERATION":
        entry.flags.contains("VELOCITY")?"VELOCITY":"DISPLACEMENT").toUpper();
    if (order=="A") return "ACCELERATION";
    if (order=="V") return "VELOCITY";
    if (order=="POSITION" || order=="D") return "DISPLACEMENT";
    return order;
}

// 先按约束树装配位姿，再在最终坐标系叠加各级速度。只对有唯一接地侧的开链作此转换，
// 闭环、浮动系统或含独立柔性节点的初值需要全局初始条件求解，不能逐体生搬。
void Mapper::assembleJointStarts()
{
    struct Edge {
        Entry* row=nullptr;
        QString i,j;
        bool initial=false;
        bool turn=false;
        bool hasPosition=false,hasRate=false;
        double position=0.,rate=0.;
    };
    QMap<QString,Entry*> motions;
    for (auto* row:rows) if (row->type=="MOTION") {
        const auto joint=reference(field(*row,"JOINT_NAME JOINT"));
        if (!joint.isEmpty()) motions[joint]=row;
    }
    QVector<Edge> edges;
    QVector<QVector<int>> links(parts.size());
    QVector<Part*> index(parts.size());
    QSet<int> fixed;
    for (auto& part:parts) {
        index[part.id]=&part;
        if (!part.definition || part.definition->flags.contains("GROUND")) fixed.insert(part.id);
    }
    for (auto* row:rows) {
        auto& e=*row;
        if (e.type!="JOINT" && e.type!="JPRIM") continue;
        const auto i=reference(field(e,"I I_MARKER_NAME")),j=reference(field(e,"J J_MARKER_NAME"));
        if (!markers.contains(i) || !markers.contains(j)) continue;
        const int a=markers.value(i).body,b=markers.value(j).body;
        if (a==b || a<0 || b<0 || a>=links.size() || b>=links.size()) continue;
        links[a].append(edges.size());links[b].append(edges.size());
        edges.append(Edge{&e,i,j});
        auto& edge=edges.back();
        const auto type=e.variant.isEmpty()?e.flags.value(0):e.variant;
        if (e.type!="JOINT" || (type!="REVOLUTE" && type!="TRANSLATIONAL")) continue;
        edge.turn=type=="REVOLUTE";
        const auto pos=edge.turn?"ROTATIONAL_IC":"TRANSLATIONAL_IC";
        const auto speed=edge.turn?"ANGULAR_VELOCITY_IC":"VELOCITY_IC";
        QString location,velocity;
        if (command) {
            location=field(e,pos);velocity=field(e,speed);
            if ((e.fields.contains(pos) && location.isEmpty()) || (e.fields.contains(speed) && velocity.isEmpty())) {
                e.issue("运动副初始值为空，请补全或取消该设置");continue;
            }
        } else if (e.fields.contains("IC")) {
            const auto args=splitList(field(e,"IC"));
            if (args.isEmpty() || args.size()>2 || (args.value(0).isEmpty() && args.value(1).isEmpty())) {
                e.issue("请按初速度、初始位置的顺序给出运动副初值");continue;
            }
            velocity=args.value(0);location=args.value(1);
        }
        // 同一自由度的驱动初值优先于运动副初值。速度驱动需要积分常数，二阶驱动还需要初速度。
        const auto key=reference(e.key);
        auto* motion=motions.value(key,nullptr);
        if (motion) {
            const auto order=driveDerivative(*motion);
            if (!location.isEmpty() || !velocity.isEmpty())
                e.issue("同一自由度有驱动，按驱动的初值装配，运动副初值仅保留作核对",false);
            location.clear();velocity.clear();
            if (order=="VELOCITY" || order=="ACCELERATION") {
                const auto locKey=!command?"ICDISP":edge.turn?"ROTATIONAL_DISPLACEMENT_IC":"DISPLACEMENT_IC";
                const auto velKey=!command?"ICVEL":edge.turn?"ROTATIONAL_VELOCITY_IC":"VELOCITY_IC";
                location=field(*motion,locKey,"0");
                if (order=="ACCELERATION") velocity=field(*motion,velKey,"0");
                if (location.isEmpty() || (order=="ACCELERATION" && velocity.isEmpty())) {
                    motion->issue("驱动的起始位置或起始速度为空，请核对积分初值");
                    continue;
                }
            }
        }
        edge.hasPosition=!location.isEmpty();
        edge.hasRate=!velocity.isEmpty();
        if (!edge.hasPosition && !edge.hasRate) continue;
        const double angle=edge.turn?(command?u.angle:1.):0.;
        if ((edge.hasPosition && !number(location,edge.position,angle)) ||
            (edge.hasRate && !number(velocity,edge.rate,angle))) {
            e.issue("运动副初始位置或初速度无效");continue;
        }
        const double scale=edge.turn?1.:u.length;
        edge.position*=scale;
        edge.rate*=scale/u.time;
        if (!std::isfinite(edge.rate) || !std::isfinite(edge.position) ||
            (edge.turn && std::abs(edge.position)>std::acos(-1.)+1.e-10)) {
            e.issue("请检查运动副初值范围，多圈初始角需单独设置累计转数");continue;
        }
        if (motion) {
            if (edge.hasRate) initialDriveRates[motion]=edge.rate;
            const auto& from=markers[edge.i];const auto& to=markers[edge.j];
            const double present=edge.turn?std::atan2(to.r.col(1).dot(from.r.col(0)),to.r.col(0).dot(from.r.col(0))):
                to.r.col(2).dot(from.p-to.p);
            if (edge.hasPosition && std::abs(edge.position-present)<1.e-12) edge.hasPosition=false;
            if (edge.hasRate && edge.rate==0.) edge.hasRate=false;
            if (!edge.hasPosition && !edge.hasRate) continue;
        }
        edge.initial=true;
    }
    struct Assignment {int edge;int sign;QSet<int> group;};
    QVector<Assignment> active;
    int remaining=4000000;
    for (int k=0;k<edges.size();++k) {
        const auto& edge=edges.at(k);
        if (!edge.initial) continue;
        auto& e=*edge.row;
        const auto& i=markers[edge.i];const auto& j=markers[edge.j];
        if ((i.r.col(2)-j.r.col(2)).norm()>1.e-7) {
            e.issue("带初值的运动副需要两个同向轴，请检查标记方向");continue;
        }
        const auto group=[&](int start) {
            QSet<int> members{start};
            QVector<int> pending{start};
            while (!pending.isEmpty() && remaining>0) {
                const int id=pending.takeLast();
                for (int n:links[id]) {
                    if (--remaining<=0) break;
                    if (n==k) continue;
                    const auto& other=edges.at(n);
                    const int left=markers[other.i].body;
                    const int next=left==id?markers[other.j].body:left;
                    if (!members.contains(next)) {members.insert(next);pending.append(next);}
                }
            }
            return members;
        };
        const auto first=group(i.body),second=group(j.body);
        if (remaining<=0) {e.issue("初始分支过多，请先拆分检查各装配");break;}
        if (first.contains(j.body) || first.intersects(fixed)==second.intersects(fixed)) {
            e.issue("初值位于闭环或浮动机构，无法唯一确定移动侧，请先在源端完成初态装配");continue;
        }
        const int sign=first.intersects(fixed)?-1:1;
        const auto& moving=sign>0?first:second;
        bool flexible=false;
        for (int id:moving) flexible|=modalParts.contains(id);
        if (flexible) {e.issue("带柔性节点的运动副初态需先完成模态装配");continue;}
        active.append({k,sign,moving});
        if (edge.hasPosition) {
            const Vec axis=j.r.col(2),pivot=j.p;
            const double original=edge.turn?std::atan2(j.r.col(1).dot(i.r.col(0)),j.r.col(0).dot(i.r.col(0))):
                                            axis.dot(i.p-j.p);
            const double delta=sign*(edge.position-original);
            Mat q=Mat::Identity();
            Vec shift=Vec::Zero();
            if (edge.turn) q=Eigen::AngleAxisd(delta,axis).toRotationMatrix();
            else shift=axis*delta;
            const Vec offset=pivot-q*pivot+shift;
            auto transform=[&](Frame& frame) {
                frame.p=(q*frame.p+offset).eval();
                frame.r=(q*frame.r).eval();
            };
            for (int id:moving) {
                auto& part=*index[id];
                transform(part);
                part.startShift=(q*part.startShift+offset).eval();
                part.startRotation=(q*part.startRotation).eval();
            }
            for (auto& m:markers) if (moving.contains(m.body)) transform(m);
        }
        QStringList values;
        if (edge.hasPosition) values<<QStringLiteral("%1 %2").arg(edge.turn?edge.position*180./std::acos(-1.):edge.position,0,'g',9)
                                                               .arg(edge.turn?"°":"mm");
        if (edge.hasRate) values<<QStringLiteral("%1 %2").arg(edge.rate,0,'g',9).arg(edge.turn?"rad/s":"mm/s");
        e.notes<<QStringLiteral("相对参考端的初值 %1，仅在起算时施加").arg(values.join("，"));
    }
    if (active.isEmpty()) return;
    for (const auto& mark:markers) {
        auto& item=objects["markers"][mark.id];
        item["localPosition"]=point(mark.p);
        item["localRotation"]=quaternion(mark.r);
    }
    for (const auto& link:active) {
        const auto& edge=edges.at(link.edge);
        if (!edge.hasRate) continue;
        const auto& ref=markers[edge.j];
        const Vec velocity=ref.r.col(2)*(link.sign*edge.rate);
        for (int id:link.group) {
            auto& part=*index[id];
            part.startRate=true;
            if (edge.turn) {
                part.startSpin+=velocity;
                part.startVelocity-=velocity.cross(ref.p);
            } else part.startVelocity+=velocity;
        }
    }
}

} // namespace MxMotionExt::Migration
