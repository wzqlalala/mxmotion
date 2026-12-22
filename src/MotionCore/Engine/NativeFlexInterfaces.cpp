#include "NativeFlexInterfaces.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace MotionOcc {
namespace {
QVector3D vector(QJsonValue item) {
    auto o=item.toObject();
    return {float(o["x"].toDouble()),float(o["y"].toDouble()),float(o["z"].toDouble())};
}
// 判定使用原始双精度坐标，避免远离原点时显示坐标取整导致错误合并。
double separation(const QJsonObject& a,const QJsonObject& b) {
    return std::hypot(a["x"].toDouble()-b["x"].toDouble(),a["y"].toDouble()-b["y"].toDouble(),a["z"].toDouble()-b["z"].toDouble());
}
bool withinTolerance(const QJsonObject& a,const QJsonObject& b,double tolerance) {
    const double distance=separation(a,b);
    if(distance<=tolerance)return true;
    // 例如 64.001 - 64 的浮点结果略大于 0.001。只补偿坐标舍入，不扩大零容差。
    if(tolerance==0. || distance>tolerance*(1.+1.e-6))return false;
    double scale=tolerance;
    for(auto key:{"x","y","z"})
        scale=std::max({scale,std::abs(a[key].toDouble()),std::abs(b[key].toDouble())});
    return distance-tolerance<=2.*std::numeric_limits<double>::epsilon()*scale;
}
}

FlexInterfacePlan planFlexInterfaces(const NativeMotionDocument& doc,const QJsonObject& def) {
    FlexInterfacePlan plan;
    const int body=def.value("targetBodyId").toInt(-1);
    if (body<0) {plan.error="请先选择柔性体所属的运动体。";return plan;}
    QMap<int,int> rows;
    QVector<QJsonObject> positions;
    const double toleranceMm=def["interfaceMergeToleranceMm"].toDouble(.001);
    if((def.contains("interfaceMergeToleranceMm") && !def["interfaceMergeToleranceMm"].isDouble()) || !std::isfinite(toleranceMm) || toleranceMm<0.) {plan.error="共点判定容差应为非负长度。";return plan;}
    const bool independent=def["interfaceMode"]=="Independent";
    const auto manual=def["interfaceJointGroups"].toArray();
    const auto patches=def["attachGroups"].toArray();
    const bool automatic=manual.isEmpty() && patches.isEmpty() && def["attachPoints"].toArray().isEmpty() &&
                          def["attachPointPositions"].toArray().isEmpty();
    QMap<int,QJsonArray> suggested;
    int next=1;
    bool joined=false;
    for(const auto& item:doc.collection("joints")) {
        const auto row=item.toObject();
        if(!row.value("enabled").toBool(true)) continue;
        const int a=row["actionBodyId"].toInt(-1), b=row["baseBodyId"].toInt(-1);
        if(a!=body && b!=body)continue;
        FlexAttachment p;
        p.joint=row["id"].toInt(-1);
        p.otherBody=a==body?b:a;
        p.otherName=p.otherBody<0?QStringLiteral("大地"):doc.entity("bodies",p.otherBody)["name"].toString();
        p.name=row["name"].toString(QString("运动副 #%1").arg(p.joint));
        p.type=row["jointType"].toString();
        p.point=vector(row["origin"]);
        p.axis=vector(row["axis"]).normalized();
        const auto origin=row["origin"].toObject();
        for(int i=0;i<plan.attachments.size();++i) {
            auto& other=plan.attachments[i];
            if(!withinTolerance(positions[i],origin,toleranceMm))continue;
            // 检查组内全部连接，避免 A 近 B、B 近 C 时把相距过远的 A、C 链式合并。
            bool valid=true;
            QString reason;
            const int group=other.suggestedGroup;
            for(int j=0;j<plan.attachments.size();++j) {
                const auto& prior=plan.attachments[j];
                if(prior.suggestedGroup!=group) {
                    // 先读入首尾、最后读入中点时，也要阻止跨组的容差链。
                    if(independent && withinTolerance(positions[j],origin,toleranceMm)) {
                        reason="此点同时接近多个接口，共点范围超出容差或接口存在冲突";
                        valid=false;
                        break;
                    }
                    continue;
                }
                if(!withinTolerance(positions[j],origin,toleranceMm))reason="共点范围超出容差";
                else if(prior.otherBody==p.otherBody)reason="另一端连接同一运动体，请检查重复约束";
                else if(prior.type!=p.type)reason="副类型不同";
                else if(p.type!="Spherical" && (p.axis.isNull() || prior.axis.isNull() ||
                     std::abs(QVector3D::dotProduct(prior.axis,p.axis))<.99999f))reason="轴向不同";
                else if(p.type!="Revolute" && p.type!="Spherical" && p.type!="Cylindrical" && p.type!="Translational")
                    reason="该副型需要独立核对";
                if(!reason.isEmpty()){valid=false;break;}
            }
            if(valid) {
                p.suggestedGroup=group;
                joined=true;
                reason=automatic?"自动共用柔性接口，各运动副单独求解":"共点连接，保留指定的接口设置";
            } else {
                plan.needsReview=true;
                // 自动检查失败时不能预填同一组。手工分组仍按原定义保留。
                if(!independent) p.suggestedGroup=group;
            }
            p.note=other.note=reason;
            plan.diagnostics.append(QString("%1 与 %2 间距 %3 mm，%4").arg(other.name,p.name)
                .arg(separation(positions[i],origin),0,'g',6).arg(reason));
            break;
        }
        if(!p.suggestedGroup)p.suggestedGroup=next++;
        suggested[p.suggestedGroup].append(p.joint);
        rows.insert(p.joint,plan.attachments.size());
        plan.attachments.append(p);
        positions.append(origin);
    }
    if(!independent)return plan;
    plan.ports=manual;
    if(plan.ports.isEmpty()) {
        if(plan.needsReview && automatic) {
            plan.error="同点接口存在冲突。"+plan.diagnostics.join("。")+"。请核对这些连接或指定独立的节点组。";
            return plan;
        }
        if(!joined || !automatic)return plan;
        for(const auto& g:suggested)plan.ports.append(g);
    }
    QSet<int> assigned;
    for (const auto& port:plan.ports) {
        const auto group=port.toArray();
        if (group.isEmpty()) { plan.error="独立接口组不能为空。";return plan; }
        QVector3D center;
        for (const auto& val:group) {
            const int jid=val.toInt(-1);
            if (!rows.contains(jid) || assigned.contains(jid)) {
                plan.error=QString("运动副 #%1 已停用、关联错误或出现在多个接口组，请重新配置。").arg(jid);
                return plan;
            }
            assigned.insert(jid);
            center+=plan.attachments[rows.value(jid)].point;
        }
        center/=float(group.size());
        plan.centers.append(center);
    }
    if (assigned.size()!=rows.size()) {
        plan.error="分组须覆盖目标构件的所有已启用运动副。";
        return plan;
    }
    const auto explicitPatches=def["attachGroups"].toArray();
    if (!explicitPatches.isEmpty() && explicitPatches.size()!=plan.ports.size()) {
        plan.error="网格节点组数与运动副接口组数不一致，请按组补齐节点，或清空后自动选择。";
        return plan;
    }
    if (explicitPatches.isEmpty()) {
        if (plan.ports.size()>1 && (!def["attachPoints"].toArray().isEmpty() || !def["attachPointPositions"].toArray().isEmpty())) {
            plan.error="多个独立接口需要按组指定网格节点。请先清除原来的单组附着点。";
            return plan;
        }
        for (int i=0; i<plan.centers.size(); ++i)
            for (int j=0; j<i; ++j)
                if ((plan.centers.at(i)-plan.centers.at(j)).length()<=toleranceMm) {
                    plan.error=QString("第 %1 和 %2 组的中心重合，请给两组分别指定不重叠的网格节点，或使用同一组。").arg(j+1).arg(i+1);
                    return plan;
                }
    }
    return plan;
}

QString validateInterfaceNodes(const QJsonArray& patches,const std::vector<double>& nodes) {
    QSet<int> used;
    for (int p=0; p<patches.size(); ++p) {
        const auto group=patches.at(p).toArray();
        if (group.size()<3) return QString("第 %1 组至少需要三个不共线的节点。").arg(p+1);
        int origin=0;
        QVector3D axis;
        bool span=false;
        for (int i=0; i<group.size(); ++i) {
            const int id=group[i].toInt(-1);
            if (id<0 || size_t(id)>=nodes.size()/3)
                return QString("第 %1 组的局部节点序号 %2 超出当前网格。").arg(p+1).arg(id+1);
            if (used.contains(id)) return QString("局部节点 %1 被重复使用，独立端口的节点不可重叠。").arg(id+1);
            used.insert(id);
            if (!i) origin=3*id;
            else {
                // 先用双精度消去装配偏移，避免远场小接口被误判为共线。
                const QVector3D v(float(nodes[3*id]-nodes[origin]),float(nodes[3*id+1]-nodes[origin+1]),
                                  float(nodes[3*id+2]-nodes[origin+2]));
                if (axis.lengthSquared()<1.e-18f) axis=v;
                else if (QVector3D::crossProduct(axis,v).lengthSquared()>1.e-12f*axis.lengthSquared()*v.lengthSquared()) span=true;
            }
        }
        if (!span) return QString("第 %1 组的节点共线，无法传递完整的力矩。").arg(p+1);
    }
    return {};
}
} // namespace MotionOcc
