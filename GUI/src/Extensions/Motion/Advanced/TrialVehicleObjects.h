#pragma once
#include "NativeMeasurementReplay.h"
#include <algorithm>
#include <limits>

namespace MxMotionExt::Trial::VehicleObjects {
using MotionOcc::NativeMotionDocument;

inline QJsonObject section(const NativeMotionDocument& doc) {
    return doc.root.value("pluginExtensions").toObject().value("vehicle").toObject();
}
inline QJsonArray rows(const NativeMotionDocument& doc) {
    return section(doc).value("entities").toArray();
}
inline QJsonObject find(const QJsonArray& list,int id) {
    for(const auto& v:list)if(v.toObject().value("id").toInt(-1)==id)return v.toObject();
    return {};
}
inline bool appliedTire(const QJsonObject& row) {
    return row.value("kind")==1 && row.value("enabled").toBool(true)
        && row.value("params").toObject().value("attachToBody").toBool();
}
// 全部车辆对象共用一套编号。损坏的编号不能交给会自动分配编号的导入器。
inline QString check(const QJsonObject& data) {
    if(data.contains("entities") && !data.value("entities").isArray())return "车辆对象列表格式无效。";
    QSet<int> ids;
    for(const auto& v:data.value("entities").toArray()){
        const int id=v.toObject().value("id").toInt(-1);
        if(id<=0 || id==std::numeric_limits<int>::max())return "车辆对象编号无效，请检查工程。";
        if(ids.contains(id))return QString("车辆对象编号 #%1 重复，请检查工程。").arg(id);
        ids.insert(id);
    }
    return {};
}
inline int nextId(const QJsonObject& data) {
    int next=std::max(1,data.value("nextId").toInt());
    for(const auto& v:data.value("entities").toArray())
        next=std::max(next,v.toObject().value("id").toInt()+1);
    return next;
}
inline void store(NativeMotionDocument& doc,QJsonObject data,const QJsonArray& list) {
    data["entities"]=list;
    data["requiresBodyLoads"]=std::any_of(list.begin(),list.end(),[](const QJsonValue& v){
        return appliedTire(v.toObject());
    });
    auto ext=doc.root.value("pluginExtensions").toObject();
    ext["vehicle"]=data;
    doc.root["pluginExtensions"]=ext;
}
inline QStringList users(const NativeMotionDocument& doc,const QJsonObject& target) {
    const int id=target.value("id").toInt();
    QStringList used;
    if(target.value("kind")==2){
        for(const auto& v:rows(doc)){
            const auto tire=v.toObject();
            if(tire["kind"]==1 && tire["params"].toObject().value("roadId")==id)
                used<<tire["name"].toString("轮胎")+" #"+QString::number(tire["id"].toInt());
        }
    }else{
        // 停用或只参加单轮试验时不产生整机信号。仅在副本中恢复信号描述，查找原有表达式和传感器。
        auto probe=doc;
        if(!appliedTire(target)){
            auto list=rows(doc);
            auto item=target,params=target.value("params").toObject();
            params["attachToBody"]=true;
            item["params"]=params;
            item["enabled"]=true;
            for(int i=0;i<list.size();++i)if(list.at(i).toObject()["id"]==id)list[i]=item;
            store(probe,section(doc),list);
        }
        used=MotionOcc::expressionDependents(probe,"tires",id);
        for(const auto& v:doc.collection("scenarios")){
            const auto scenario=v.toObject();
            for(const auto& curve:scenario["curveRequests"].toArray()){
                const auto ref=curve.toObject();
                if(ref["sourceType"]=="tires" && ref["sourceId"]==id){
                    used<<scenario["name"].toString("工况")+" #"+QString::number(scenario["id"].toInt())+" 的曲线";
                    break;
                }
            }
        }
    }
    return used;
}
inline void clearDisplay(NativeMotionDocument& doc,int id) {
    auto states=doc.root.value("motionVehicleDisplay").toObject();
    states.remove(QString::number(id));
    if(states.isEmpty())doc.root.remove("motionVehicleDisplay");
    else doc.root["motionVehicleDisplay"]=states;
}
// 只合并正在编辑的对象，其他对象（包括未识别的扩展字段）保持原样。
inline QString merge(NativeMotionDocument& doc,const QJsonObject& edited,int kind,int id) {
    auto before=section(doc);
    auto list=rows(doc);
    const auto incoming=edited.value("entities").toArray();
    const auto issue=check(edited);
    if(!issue.isEmpty())return issue;
    const auto next=nextId(before);
    if(id<0){
        // 空列表重新导入时，插件会从 1 起号。保留删除前的编号水位，防止历史通道串到新轮胎。
        auto item=find(incoming,list.isEmpty()?1:next);
        if(incoming.size()!=list.size()+1 || item.value("kind")!=kind || next==std::numeric_limits<int>::max())
            return "新建对象的编号或类型无效，请重新打开属性。";
        item["id"]=next;
        list.append(item);
        clearDisplay(doc,next);
    }else{
        const auto old=find(list,id),item=find(incoming,id);
        if(old.value("kind")!=kind || item.value("kind")!=kind || list.size()!=incoming.size())
            return "所选对象已更改，请重新选择。";
        if((kind==2 && old.value("enabled").toBool(true) && !item.value("enabled").toBool(true)) ||
           (appliedTire(old) && !appliedTire(item))){
            const auto refs=users(doc,old);
            if(!refs.isEmpty())return "请先修改以下引用。\n"+refs.join("、");
        }
        auto updated=item;
        if(old.contains("name"))updated["name"]=old.value("name");
        for(int i=0;i<list.size();++i)if(list.at(i).toObject()["id"]==id)list[i]=updated;
    }
    before["nextId"]=id<0?next+1:next;
    if(edited.contains("schemaVersion"))before["schemaVersion"]=edited.value("schemaVersion");
    store(doc,before,list);
    return {};
}
inline QString remove(NativeMotionDocument& doc,int kind,int id) {
    auto data=section(doc);
    const auto issue=check(data);
    if(!issue.isEmpty())return issue;
    auto list=rows(doc);
    for(int i=0;i<list.size();++i){
        const auto item=list.at(i).toObject();
        if(item["id"]!=id || item["kind"]!=kind || (kind!=1 && kind!=2))continue;
        const auto refs=users(doc,item);
        if(!refs.isEmpty())return "请先修改以下引用。\n"+refs.join("、");
        data["nextId"]=nextId(data);
        list.removeAt(i);
        clearDisplay(doc,id);
        store(doc,data,list);
        return {};
    }
    return "所选对象已更改，请重新选择。";
}
}
