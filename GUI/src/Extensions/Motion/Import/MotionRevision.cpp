#include "MotionMapping_p.h"
#include "Engine/NativeMnfAssets.h"
#include <QJsonDocument>
#include <algorithm>
#include <limits>

namespace MxMotionExt::Migration {
using Document=MotionOcc::NativeMotionDocument;
using ValueMap=QMap<QString,double>;
namespace {
using Choice=QMap<QString,bool>;

bool matches(const QJsonValue& a,const QJsonValue& b)
{
    if (a.type()!=b.type()) return false;
    if (a.isDouble())
        return std::abs(a.toDouble()-b.toDouble())<=1.e-12*std::max({1.,std::abs(a.toDouble()),std::abs(b.toDouble())});
    if (a.isArray()) {
        auto left=a.toArray(),right=b.toArray();
        if (left.size()!=right.size()) return false;
        for (int i=0;i<left.size();++i) if (!matches(left.at(i),right.at(i))) return false;
        return true;
    }
    if (a.isObject()) {
        auto left=a.toObject(),right=b.toObject();
        if (left.keys()!=right.keys()) return false;
        for (auto it=left.constBegin();it!=left.constEnd();++it) if (!matches(it.value(),right.value(it.key()))) return false;
        return true;
    }
    return a==b;
}

QString propertyName(const QString& attr)
{
    static const QMap<QString,QString> fields{
        {"mass","质量 (kg)"},{"name","名称"},{"centerOfMass","质心 (mm)"},{"inertia","惯量 (kg·mm²)"},
        {"origin","位置 (mm)"},{"axis","轴向"},{"position","位置 (mm)"},{"rotation","姿态"},
        {"positionMm","位置 (mm)"},{"forceFunction","力函数"},{"expression","函数"},{"enabled","启用状态"},
        {"isFixed","固定状态"},{"stepSize","时间步长 (s)"},{"endTime","结束时间 (s)"},{"gravity","重力"},
        {"stiffness","刚度"},{"damping","阻尼"},{"freeLength","自由长度"},{"preload","预载"},
        {"curveRequests","结果曲线"},{"initialVelocity","初速度"},{"motionType","驱动方向"},
        {"controlMode","驱动方式"},{"analysisType","求解类型"},{"stiffnessMatrix","刚度矩阵"},
        {"dampingMatrix","阻尼矩阵"},{"reference","参考状态"},{"length","长度 (mm)"},{"scalar","幅值"},{"magnitude","大小"},
        {"markerIId","作用点"},{"markerJId","参考点"},{"axisMarkerId","方向坐标系"},
        {"baseBodyId","参考体"},{"actionBodyId","作用体"},{"bodyId","所属运动体"},
        {"bodyIId","作用体"},{"bodyJId","参考体"},{"localI","作用点位置"},{"localJ","参考点位置"},
        {"localPosition","局部位置"},{"localRotation","局部姿态"},{"jointType","运动副类型"},
        {"jointId","关联运动副"},{"targetJointId","目标运动副"},{"firstJointId","第一运动副"},
        {"secondJointId","第二运动副"},{"directionMode","方向方式"},{"components","分量"},
        {"tableFunction","插值函数"},{"axialState","反馈状态"},{"maxInternalStep","最大积分步长 (s)"},
        {"values","表值"},{"levels","层值"},{"x","自变量"},{"linearEnds","端部外推方式"},
        {"freeValue","自由值"},{"installValue","安装值"},{"actionOnly","单端施力"},
        {"initialAngularVelocity","初始角速度"},{"outputChanges","输出间隔"},{"jointBindings","模态节点关联"},
        {"preloadForce","预载力"},{"preloadTorque","预载力矩"},{"targetId","关联对象"},{"terms","传动系数"}};
    return fields.value(attr,attr);
}

bool decide(Revision& result,const Choice& choices,const QString& path,const QString& title,
            const QJsonValue& before,const QJsonValue& local,const QJsonValue& incoming)
{
    if (matches(incoming,before) || matches(local,incoming)) return false;
    if (!matches(local,before)) {
        if (!choices.contains(path)) {
            result.conflicts << title;
            result.conflictDetails.append(QJsonObject{{"path",path},{"title",title},{"before",before},
                                                       {"local",local},{"incoming",incoming}});
            return false;
        }
        if (!choices.value(path)) return false;
    }
    result.changes << title;
    return true;
}

QMap<int,int> byId(const QJsonArray& entries)
{
    QMap<int,int> map;
    for (int i=0;i<entries.size();++i) {
        const int id=entries[i].toObject().value("id").toInt(-1);
        if (id<0 || map.contains(id)) return {};
        map[id]=i;
    }
    return map;
}

// 源记录的顺序不是身份。一个请求可拆成多个系统输出，一个绳系可同时展开为轮体、关节和绳索。
// 各族用定义记录作为主键，发往同一目标的参数、属性、端口等附属记录不改变其身份。
using IdentityMap=QMap<QString,QMap<int,QString>>;
QString keyOf(const QString& group,int id) {return group+"/"+QString::number(id);}
QString idSpace(const QString& group)
{
    static const QSet<QString> shared{"vectorForces","scalarForces","scalarTorques","threePointForces","threePointTorques"};
    return shared.contains(group)?QStringLiteral("forces"):group;
}
QString familyName(const QString& group)
{
    static const QMap<QString,QString> names{
        {"bodies","运动体"},{"markers","标记点"},{"joints","运动副"},{"drives","驱动"},
        {"distanceConstraints","距离约束"},{"springs","弹簧"},{"contacts","接触"},{"couplings","耦合副"},{"coordinateCouplings","行程关联"},
        {"scalarForces","单向力"},{"scalarTorques","单向力矩"},{"vectorForces","矢量力"},
        {"matrixFields","矩阵力元"},{"markerLoads","标记载荷"},{"tensionCables","只拉绳索"},
        {"pulleyCables","滑轮绳系"},{"plantOutputs","系统输出"},{"splineTables","插值表"},
        {"importedMnfBodies","模态柔性体"},{"scenarios","求解方案"}};
    return names.value(group,QStringLiteral("模型对象"));
}
QString sourceIdentities(const QJsonObject& meta,IdentityMap& out)
{
    const auto base=meta["baseline"].toObject();
    QMap<QString,QStringList> direct,extra;
    QMap<int,int> slotsByOutput;
    for (const auto& request:meta["sourceRequests"].toArray()) {
        for (const auto& v:request.toObject()["columns"].toArray()) {
            const auto col=v.toObject();
            if (col["sourceType"]=="plantOutputs") slotsByOutput[col["sourceId"].toInt(-1)]=col["slot"].toInt(-1);
        }
    }
    static const QSet<QString> secondary{"MASS","MARKER","FLOATING","INSTANCE_VALUE","POUTPUT","DIFF","ARRAY","VARIABLE","CAB_ANCHOR","CAB_PROFILE"};
    for (const auto& item:meta["bindings"].toArray()) {
        const auto data=item.toObject();
        const auto kind=data["kind"].toString(),name=normalized(data["source"].toString());
        if (name.isEmpty()) continue;
        for (const auto& ref:data["targets"].toArray()) {
            const auto key=ref.toString(),group=key.section('/',0,0);
            if (!base.contains(group) || group=="scenarios") continue;
            const bool main=group=="pulleyCables"?kind=="CAB_ROUTE":
                (kind=="MARKER" && group=="markers") || (kind=="VARIABLE" && group=="plantOutputs") ||
                (group=="importedMnfBodies"?kind=="FLEX_BODY":!secondary.contains(kind));
            (main?direct:extra)[key]<<kind+"/"+name;
        }
    }
    for (const auto& group:base.keys()) {
        const auto rows=base[group].toArray();
        QSet<QString> used;
        auto& keys=out[group];
        if (!base[group].isArray()) return QStringLiteral("导入记录不是可识别的对象集合，请单独导入核对");
        for (const auto& row:rows) {
            const auto value=row.toObject();
            const int id=value["id"].toInt(-1);
            const auto key=keyOf(group,id);
            auto labels=direct.value(key,extra.value(key));
            labels.removeDuplicates();
            std::sort(labels.begin(),labels.end());
            QString identity;
            if (group=="scenarios" && rows.size()==1) identity="analysis";
            else if (group=="bodies" && id==0 && value["isFixed"].toBool() && meta["format"]=="CMD")
                identity="implicit_ground";
            else if (labels.size()==1) identity=labels.constFirst();
            if (group=="plantOutputs" && identity.startsWith("REQUEST/") && slotsByOutput.contains(id))
                identity+="/"+QString::number(slotsByOutput.value(id));
            if (id<0 || keys.contains(id) || identity.isEmpty() || used.contains(identity))
                return QStringLiteral("无法唯一确认%1“%2”的来源，请单独导入核对").arg(familyName(group),value["name"].toString());
            used.insert(identity); keys[id]=identity;
        }
    }
    return {};
}

// 转换只发生在将要写入的副本。原生标识不向用户显示，也不能用源文件中的数值直接覆盖。
struct Links {
    QMap<QString,QMap<int,int>> ids;
    QString problem;
    int find(const QString& group,int id)
    {
        if (id==-1) return id;
        const auto it=ids.constFind(group);
        if (it==ids.cend() || !it->contains(id)) {
            if (problem.isEmpty()) problem=QStringLiteral("找不到%1的目标，请检查对象引用").arg(familyName(group));
            return -1;
        }
        return it->value(id);
    }
    QJsonValue translated(const QJsonValue& item,int depth=0)
    {
        if (!problem.isEmpty()) return item;
        if (depth>40) {problem="记录嵌套过深，请单独导入核对";return item;}
        if (item.isArray()) {
            QJsonArray result;
            for (const auto& v:item.toArray()) result.append(translated(v,depth+1));
            return result;
        }
        if (!item.isObject()) return item;
        static const QMap<QString,QString> refs{
            {"bodyId","bodies"},{"bodyIId","bodies"},{"bodyJId","bodies"},{"baseBodyId","bodies"},
            {"actionBodyId","bodies"},{"targetBodyId","bodies"},{"markerIId","markers"},{"markerJId","markers"},
            {"axisMarkerId","markers"},{"frameMarkerId","markers"},{"tableId","splineTables"},{"jointId","joints"},
            {"firstJointId","joints"},{"secondJointId","joints"},{"targetJointId","joints"}};
        const auto src=item.toObject();
        QJsonObject dest;
        for (auto it=src.constBegin();it!=src.constEnd();++it) {
            const auto& name=it.key();
            auto group=refs.value(name);
            if (name=="sourceId") group=src["sourceType"].toString();
            if (name=="targetId") group=src["targetType"].toString();
            if (!group.isEmpty()) dest[name]=find(group,it.value().toInt(-2));
            else if (name=="jointBindings") {
                QJsonObject bound;
                const auto saved=it.value().toObject();
                for (auto b=saved.constBegin();b!=saved.constEnd();++b) {
                    bool ok=false;const int joint=b.key().toInt(&ok);
                    if (!ok) problem="模态节点与关节的绑定无效";
                    bound[QString::number(find("joints",joint))]=b.value();
                }
                dest[name]=bound;
            } else if (name.endsWith("Id") && name!="requestId" && name!="mnfNodeId") {
                problem=QStringLiteral("存在尚未核对的引用关系，请另建模型检查");
            } else dest[name]=translated(it.value(),depth+1);
        }
        return dest;
    }
    void apply(QJsonObject& meta)
    {
        auto base=meta["baseline"].toObject();
        // 记录重排时，保留同一对象的自动显示名。源文件明确指定的名称始终按原文处理。
        QSet<QString> automatic,custom;
        for (const auto& raw:meta["bindings"].toArray()) {
            const auto binding=raw.toObject();
            bool numeric=false;
            binding["source"].toString().toLongLong(&numeric);
            for (const auto& target:binding["targets"].toArray()) {
                if (binding["useSourceName"].toBool()) custom.insert(target.toString());
                else if (numeric) automatic.insert(target.toString());
            }
        }
        automatic.subtract(custom);
        for (const auto& group:base.keys()) {
            QJsonArray replaced;
            for (const auto& item:base[group].toArray()) {
                auto row=translated(item).toObject();
                const int oldId=row["id"].toInt(-2),id=find(group,oldId);
                if (id!=oldId && id>=0 && automatic.contains(keyOf(group,oldId))) {
                    auto name=row["name"].toString();
                    const auto suffix=" "+QString::number(qint64(oldId)+1);
                    if (name.endsWith(suffix))
                        row["name"]=name.left(name.size()-suffix.size())+" "+QString::number(qint64(id)+1);
                }
                row["id"]=id;
                replaced.append(row);
            }
            base[group]=replaced;
        }
        meta["baseline"]=base;
        for (const auto key:{"sourceRequests","shapes","cableRoutes"})
            if (meta.contains(key)) meta[key]=translated(meta.value(key));
        if (meta.contains("hingeFrames")) {
            QJsonArray frames;
            for (const auto& v:meta["hingeFrames"].toArray()) {
                auto row=v.toObject();
                row["joint"]=find("joints",row["joint"].toInt(-2));
                for (auto end:{"i","j"}) row[end]=find("bodies",row[end].toInt(-2));
                frames.append(row);
            }
            meta["hingeFrames"]=frames;
        }
        QJsonArray bindings;
        for (const auto& item:meta["bindings"].toArray()) {
            auto binding=item.toObject();
            QJsonArray targets;
            for (const auto& entry:binding["targets"].toArray()) {
                const auto ref=entry.toString(),group=ref.section('/',0,0);
                if (!ids.contains(group)) {targets.append(ref);continue;}
                bool ok=false;
                const int original=ref.section('/',1).toInt(&ok);
                if (!ok) problem="源对象引用不完整，请重新导入";
                targets.append(keyOf(group,find(group,original)));
            }
            binding["targets"]=targets;
            bindings.append(binding);
        }
        meta["bindings"]=bindings;
    }
};

// 如果用户保留了已从源端删除的对象，在本地继续按原身份跟踪。
// 源端下次恢复该对象时只产生一条冲突，不得再次创建并重复施力。
QString alignObjects(const QJsonObject& previous,QJsonObject& incoming,const QJsonObject& local,
                     IdentityMap& prior,IdentityMap& held)
{
    IdentityMap remote;
    if (const auto problem=sourceIdentities(previous,prior);!problem.isEmpty()) return problem;
    if (const auto problem=sourceIdentities(incoming,remote);!problem.isEmpty()) return problem;
    QMap<QString,QMap<QString,int>> known;
    QMap<QString,QSet<int>> occupied;
    for (const auto& group:local.keys()) {
        auto& taken=occupied[idSpace(group)];
        for (const auto& row:local[group].toArray()) {
            const int id=row.toObject()["id"].toInt(-1);
            if (id>=0) taken.insert(id);
        }
    }
    for (auto g=prior.constBegin();g!=prior.constEnd();++g) {
        auto& keys=known[g.key()];
        auto& taken=occupied[idSpace(g.key())];
        for (auto it=g->constBegin();it!=g->constEnd();++it) {
            keys[it.value()]=it.key(); taken.insert(it.key());
        }
    }
    for (const auto& obj:previous["retainedObjects"].toArray()) {
        const auto entry=obj.toObject();
        const auto group=entry["group"].toString(),key=entry["key"].toString();
        const int id=entry["id"].toInt(-1);
        if (id<0 || key.isEmpty() || group.isEmpty() || known[group].contains(key) ||
            prior[group].contains(id) || held[group].contains(id))
            return QStringLiteral("保留对象的来源不明确，请另建模型核对");
        held[group][id]=key;
        known[group][key]=id;
        occupied[idSpace(group)].insert(id);
    }
    Links map;
    QMap<QString,qint64> counters;
    for (auto g=remote.constBegin();g!=remote.constEnd();++g) {
        const auto group=g.key(),space=idSpace(group);
        auto& taken=occupied[space];
        const auto& keys=known[group];
        auto& counter=counters[space];
        for (auto it=g->constBegin();it!=g->constEnd();++it) {
            int id=keys.value(it.value(),-1);
            if (id<0) {
                if (!taken.contains(it.key())) id=it.key();
                else {
                    while (counter<std::numeric_limits<int>::max() && taken.contains(int(counter))) ++counter;
                    if (counter>=std::numeric_limits<int>::max()) return QStringLiteral("当前模型没有可用的对象位置");
                    id=int(counter++);
                }
                taken.insert(id);
            }
            map.ids[group][it.key()]=id;
        }
    }
    map.apply(incoming);
    return map.problem;
}

void retain(QJsonArray& kept,const QString& group,int id,const QString& key)
{
    kept.append(QJsonObject{{"group",group},{"id",id},{"key",key}});
}
QString rowTitle(const QString& group,const QJsonObject& row)
{
    const auto name=row["name"].toString();
    return name.isEmpty()?familyName(group):name;
}
QString mergeGroups(Revision& result,const Choice& choices,const QJsonObject& previous,QJsonObject& next,
                    QJsonObject& merged)
{
    IdentityMap prior,held;
    if (const auto why=alignObjects(previous,next,merged,prior,held);!why.isEmpty()) return why;
    const auto before=previous["baseline"].toObject();
    const auto updated=next["baseline"].toObject();
    QJsonArray retained;
    auto groups=before.keys()+updated.keys()+held.keys();
    groups.removeDuplicates();
    for (const auto& group:groups) {
        const auto initial=before[group].toArray(),remote=updated[group].toArray();
        const auto local=merged.value(group).toArray();
        const auto oldMap=byId(initial),newMap=byId(remote),localMap=byId(local);
        if (initial.size()!=oldMap.size() || remote.size()!=newMap.size() || local.size()!=localMap.size() ||
            (merged.contains(group) && !merged.value(group).isArray()))
            return QStringLiteral("%1缺少唯一身份，请单独导入检查").arg(familyName(group));
        QJsonArray combined;
        for (const auto& entry:local) {
            auto row=entry.toObject();
            const int id=row["id"].toInt(-1);
            const auto key=keyOf(group,id);
            if (!oldMap.contains(id)) {
                if (newMap.contains(id)) {
                    if (!held[group].contains(id)) return QStringLiteral("本地新增对象与导入目标冲突，请单独核对");
                    const auto restored=remote.at(newMap[id]).toObject();
                    if (decide(result,choices,key+"/restore",QStringLiteral("恢复  ")+rowTitle(group,row),
                               QJsonValue::Undefined,row,restored)) row=restored;
                } else if (held[group].contains(id)) retain(retained,group,id,held[group][id]);
                combined.append(row);
                continue;
            }
            const auto base=initial.at(oldMap[id]).toObject();
            const auto title=rowTitle(group,base);
            if (!newMap.contains(id)) {
                if (decide(result,choices,key+"/remove",QStringLiteral("删除  ")+rowTitle(group,row),base,row,QJsonValue::Undefined))
                    continue;
                retain(retained,group,id,prior[group][id]);
                combined.append(row);
                continue;
            }
            const auto incomingRow=remote.at(newMap[id]).toObject();
            if (!matches(base,incomingRow)) {
                auto attrs=base.keys()+incomingRow.keys();
                attrs.removeDuplicates();
                for (const auto& attr:attrs) {
                    const auto field=attr=="magnitude"?
                        (group=="scalarTorques"?QStringLiteral("力矩 (N·mm)"):QStringLiteral("力 (N)")):propertyName(attr);
                    const auto label=QStringLiteral("修改  ")+title+QStringLiteral(" · ")+field;
                    if (decide(result,choices,key+"/"+attr,label,base.value(attr),row.value(attr),incomingRow.value(attr)))
                        row.insert(attr,incomingRow.value(attr));
                }
            }
            combined.append(row);
        }
        for (const auto& item:remote) {
            const auto row=item.toObject();
            const int id=row["id"].toInt(-1);
            if (localMap.contains(id)) continue;
            if (oldMap.contains(id)) {
                const auto base=initial.at(oldMap[id]).toObject();
                if (!decide(result,choices,keyOf(group,id)+"/restore",QStringLiteral("恢复  ")+rowTitle(group,row),
                            base,QJsonValue::Undefined,row)) continue;
            } else result.changes<<QStringLiteral("新增  ")+rowTitle(group,row);
            combined.append(row);
        }
        if (!combined.isEmpty() || merged.contains(group)) merged[group]=combined;
    }
    if (!retained.isEmpty()) next["retainedObjects"]=retained;
    else next.remove("retainedObjects");
    return {};
}

QMap<QString,QJsonObject> parametersByName(const QJsonObject& meta)
{
    QMap<QString,QJsonObject> result;
    for (const auto& item:meta.value("designValues").toArray()) {
        const auto p=item.toObject();
        result.insert(normalized(p["name"].toString()),p);
    }
    return result;
}
} // namespace

Revision reviseModel(const Document& current,const Preview& incoming,const Choice& choices)
{
    Revision result;
    auto error=[&](const QString& reason) {
        result.errors << reason;
        return result;
    };
    if (!incoming.canImport()) {
        result.errors=incoming.errors;
        for (const auto& r:incoming.records)
            if (r.level==Level::Blocked && result.errors.size()<8)
                result.errors << r.title()+"  "+r.notes.join("，");
        if (result.errors.isEmpty()) result.errors << QStringLiteral("请先处理预检中的问题");
        return result;
    }
    const auto previous=current.root.value("modelMigration").toObject();
    auto next=incoming.document.root.value("modelMigration").toObject();
    const auto before=previous.value("baseline").toObject();
    if (before.isEmpty() || previous["version"]!=next["version"] || previous["format"]!=next["format"] ||
        previous["model"]!=next["model"] || previous["units"]!=next["units"])
        return error(QStringLiteral("模型、单位制或版本不一致，可导入新模型单独核对"));
    if (!incoming.designEdit) {
        // 同一来源再次导入时，设计参数本身也可能在两边同时改过。
        ValueMap keep;
        auto oldValues=parametersByName(previous),newValues=parametersByName(next);
        for (auto it=oldValues.begin();it!=oldValues.end();++it) {
            const auto old=it.value();
            if (old["derived"].toBool() || matches(old["initial"],old["value"])) continue;
            if (!newValues.contains(it.key()) || newValues[it.key()]["derived"].toBool())
                return error(QStringLiteral("已编辑的参数被删除或已改为公式，需在新模型核对"));
            const auto changed=newValues[it.key()];
            if (!decide(result,choices,"parameter/"+it.key(),QStringLiteral("设计参数  ")+shortName(old["name"].toString()),
                        old["initial"],old["value"],changed["value"]))
                keep[it.key()]=old["value"].toDouble();
        }
        if (!keep.isEmpty()) {
            auto revised=recalculateDesign(incoming.document,keep);
            if (!revised.canImport()) return error(QStringLiteral("原有参数与新模型的取值范围或关系不兼容"));
            next=revised.document.root["modelMigration"].toObject();
        }
    }
    auto merged=current.root.value("motionData").toObject();
    const auto reason=mergeGroups(result,choices,previous,next,merged);
    if (!reason.isEmpty()) return error(reason);
    if (!result.conflicts.isEmpty()) return result;
    result.newGeometry=!matches(previous.value("shapes"),next.value("shapes"));
    if (result.newGeometry) result.changes << QStringLiteral("三维部件外形");
    result.document=current;
    result.document.root["formatVersion"]=std::max(current.root["formatVersion"].toInt(1),
                                                      incoming.document.root["formatVersion"].toInt(1));
    result.document.root["motionData"]=merged;
    result.document.root["modelMigration"]=next;
    if (result.newGeometry) {
        result.document.bodyPartBindings.clear();
        result.document.ownsTopologyCad=false;
        result.document.root.remove("geometryExchange");
    }
    if (previous.value("modalFiles")!=next.value("modalFiles")) {
        // 新的模态文件先在独立临时目录核对，不在当前工程的资产目录中写入。
        result.document.projectAssetDirectory.reset();
        result.document.projectAssetNames.clear();
        QString message;
        if (!MotionOcc::NativeMnfAssets::restore(result.document,message)) return error(message);
        result.changes<<QStringLiteral("更新  模态附件");
    }
    QStringList errors;
    if (!MotionOcc::validateNativeMotionDocument(result.document,errors)) result.errors << errors;
    return result;
}

} // namespace MxMotionExt::Migration
